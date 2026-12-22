// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Interaction/CWInteractableVisualLibrary.h"
#include "Interaction/CWInteractableActor.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/Material.h"
#include "UObject/ConstructorHelpers.h"
#include "Character/CWCharacter.h"
#include "Character/CWNPCCharacter.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Core/CWGameModeBase.h"
#include "EngineUtils.h"
#include "Core/CWHUD.h"
#include "Core/CWLog.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Core/CWProjectSettings.h"
#include "Core/CWAssetStreamingSubsystem.h"
#include "Interaction/CWInteractableVisualDataAsset.h"


// 场景交互实体各类型（宝箱/告示/大门/壁炉/尸体/木门/铁栅）的材质与几何外观拼装

static UMaterialInstanceDynamic* CreateInteractableMaterial(UObject* Outer, const FLinearColor& Color, float Roughness = 0.6f, float Metallic = 0.0f)
{
	// 基材统一由 UCWProjectSettings::WhiteboxBaseMaterial 下发（ini 配 /Engine/BasicShapes/BasicShapeMaterial），
	// 取不到时回退引擎默认表面材质；C++ 不再出现任何 /Game/、/Engine/ 资产路径。
	const UCWProjectSettings* Settings = UCWProjectSettings::Get();
	UMaterialInterface* BaseMat = Settings ? Settings->ResolveWhiteboxBaseMaterial() : nullptr;
	if (!BaseMat)
	{
		BaseMat = UMaterial::GetDefaultMaterial(MD_Surface);
	}
	if (!BaseMat)
	{
		return nullptr;
	}

	UMaterialInstanceDynamic* DynMat = UMaterialInstanceDynamic::Create(BaseMat, Outer);
	if (DynMat)
	{
		DynMat->SetVectorParameterValue(FName(TEXT("Color")), Color);
		DynMat->SetVectorParameterValue(FName(TEXT("BaseColor")), Color);
		DynMat->SetScalarParameterValue(FName(TEXT("Roughness")), Roughness);
		DynMat->SetScalarParameterValue(FName(TEXT("Metallic")), Metallic);
	}
	return DynMat;
}


void UCWInteractableVisualLibrary::ApplyVisualStyling(ACWInteractableActor* Target)
{
	if (!Target || !Target->MeshComponent)
	{
		return;
	}

	// 外观规格由 L2 数据层提供（DA_InteractableVisuals -> DT_InteractableVisuals，行名 = ECWInteractableType 枚举名）。
	// 覆盖原 7 路 switch 中 49 个部件的网格/位移/旋转/缩放/颜色/粗糙度/金属度硬编码。
	const UCWProjectSettings* Settings = UCWProjectSettings::Get();
	const UCWInteractableVisualDataAsset* Registry = Settings ? Settings->ResolveInteractableVisual() : nullptr;

	FName TypeName = NAME_None;
	if (UEnum* TypeEnum = StaticEnum<ECWInteractableType>())
	{
		TypeName = FName(*TypeEnum->GetNameStringByValue(static_cast<int64>(Target->InteractableType)));
	}
	const FCWInteractableVisualRow* Row = Registry ? Registry->FindRow(TypeName) : nullptr;

	if (!Row || Row->Parts.Num() == 0)
	{
		// 语义等价于改造前 switch 的 `default: break;`：
		//   - 已登记类型之外（如 ECWInteractableType::Generic）= 不施加任何外观，保持原样；
		//   - 只有"整张外观表都取不到"（资产被删/ini 未配）时才显式降级为通用占位体，且只告警一次。
		if (!Registry)
		{
			static bool bWarnedMissingRegistry = false;
			if (!bWarnedMissingRegistry)
			{
				bWarnedMissingRegistry = true;
				UE_LOG(LogCW, Warning,
					TEXT("[VisualStyling] 未配置 InteractableVisualRegistry（Project Settings -> Game -> TheCovertWeb），交互物统一降级为通用占位外观。"));
			}
			if (UStaticMesh* Cube = Settings ? Settings->ResolveWhiteboxMesh(ECWWhiteboxShape::Cube) : nullptr)
			{
				Target->MeshComponent->SetStaticMesh(Cube);
			}
			Target->MeshComponent->SetVisibility(true);
			Target->MeshComponent->SetRelativeLocation(FVector(0.f, 0.f, 25.f));
			Target->MeshComponent->SetRelativeRotation(FRotator::ZeroRotator);
			Target->MeshComponent->SetRelativeScale3D(FVector(0.7f, 1.0f, 0.5f));
			Target->MeshComponent->SetMaterial(0, CreateInteractableMaterial(Target, FLinearColor(0.35f, 0.35f, 0.37f), 0.75f, 0.0f));
		}
		return;
	}

	for (const FCWVisualPartSpec& Part : Row->Parts)
	{
		UStaticMeshComponent* Comp = nullptr;
		if (Part.PartSlot == TEXT("Body"))            { Comp = Target->MeshComponent; }
		else if (Part.PartSlot == TEXT("LidOrRoof"))  { Comp = Target->VisualLidOrRoofMesh; }
		else if (Part.PartSlot == TEXT("LeftPost"))   { Comp = Target->VisualLeftPostOrPillar; }
		else if (Part.PartSlot == TEXT("RightPost"))  { Comp = Target->VisualRightPostOrPillar; }
		else if (Part.PartSlot == TEXT("TrimOrLock")) { Comp = Target->VisualTrimOrLock; }
		else if (Part.PartSlot == TEXT("DetailPlacard")) { Comp = Target->VisualDetailPlacard; }
		else if (Part.PartSlot == TEXT("GateDoor"))   { Comp = Target->GateDoorMesh; }
		if (!Comp)
		{
			continue;
		}

		// 1) 网格：仅在该部件原代码确实写过 SetStaticMesh 时写入（bApplyMesh）；
		//    正式网格（MeshOverride）优先，其次白盒回退几何，都取不到则保持原网格不动
		if (Part.bApplyMesh)
		{
			if (!Part.MeshOverride.IsNull())
			{
				if (UStaticMesh* Override = Part.MeshOverride.Get())
				{
					Comp->SetStaticMesh(Override);
				}
				else
				{
					if (Settings)
					{
						if (UStaticMesh* FallbackMesh = Settings->ResolveWhiteboxMesh(Part.Shape))
						{
							Comp->SetStaticMesh(FallbackMesh);
						}
					}
					if (UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(Target))
					{
						TWeakObjectPtr<UStaticMeshComponent> WeakComp(Comp);
						const FSoftObjectPath MeshPath = Part.MeshOverride.ToSoftObjectPath();
						Streaming->RequestSingleAssetAsync(
							FName(TEXT("InteractableVisuals")),
							MeshPath,
							FStreamableDelegate::CreateLambda([WeakComp, MeshPath]()
							{
								if (UStaticMeshComponent* TargetComp = WeakComp.Get())
								{
									if (UStaticMesh* AsyncMesh = Cast<UStaticMesh>(MeshPath.ResolveObject()))
									{
										TargetComp->SetStaticMesh(AsyncMesh);
									}
								}
							}));
					}
				}
			}
			else if (Settings)
			{
				if (UStaticMesh* ShapeMesh = Settings->ResolveWhiteboxMesh(Part.Shape))
				{
					Comp->SetStaticMesh(ShapeMesh);
				}
			}
		}

		// 2) 可见性（仅在数据行显式声明时写入）
		if (Part.bApplyVisibility)
		{
			Comp->SetVisibility(Part.bVisible);
		}

		// 3) 位移 / 旋转 / 缩放（逐项判断：根组件上 SetRelativeLocation 等价于传送 Actor，绝不能无条件调用）
		if (Part.bApplyLocation)
		{
			Comp->SetRelativeLocation(Part.Location);
		}
		if (Part.bApplyRotation)
		{
			Comp->SetRelativeRotation(Part.Rotation);
		}
		if (Part.bApplyScale)
		{
			if (Part.bWorldScale)
			{
				Comp->SetWorldScale3D(Part.Scale);
			}
			else
			{
				Comp->SetRelativeScale3D(Part.Scale);
			}
		}

		// 4) 材质
		if (Part.bApplyMaterial)
		{
			Comp->SetMaterial(0, CreateInteractableMaterial(Target, Part.Color, Part.Roughness, Part.Metallic));
		}
	}
}
