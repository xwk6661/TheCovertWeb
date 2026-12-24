// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Inventory/CWItemActor.h"
#include "Inventory/CWItemVisualDataAsset.h"
#include "Core/CWVisualStylingTypes.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/Material.h"
#include "TimerManager.h"
#include "Core/CWLog.h"
#include "Core/CWProjectSettings.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Core/CWAssetStreamingSubsystem.h"

ACWItemActor::ACWItemActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	RootComponent = MeshComponent;

	// 白盒原型网格由 ApplyStyle()/BeginPlay 从 UCWProjectSettings（Data|Whitebox）注入，
	// 构造期不再同步加载任何网格资产。

	MeshComponent->SetWorldScale3D(FVector(0.35f, 0.35f, 0.35f));
	MeshComponent->SetCollisionObjectType(ECC_WorldDynamic);
	MeshComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	MeshComponent->SetCollisionResponseToAllChannels(ECR_Block);
	MeshComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	MeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	MeshComponent->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
	MeshComponent->SetNotifyRigidBodyCollision(true);
	MeshComponent->SetSimulatePhysics(false);

	SubMeshComponent1 = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SubMeshComponent1"));
	SubMeshComponent1->SetupAttachment(RootComponent);
	SubMeshComponent1->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	SubMeshComponent2 = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SubMeshComponent2"));
	SubMeshComponent2->SetupAttachment(RootComponent);
	SubMeshComponent2->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	SubMeshComponent3 = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SubMeshComponent3"));
	SubMeshComponent3->SetupAttachment(RootComponent);
	SubMeshComponent3->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	bIsAsleep = true;
	bSimulatingPhysics = false;
	DisplayName = FText::GetEmpty();
}

void ACWItemActor::BeginPlay()
{
	Super::BeginPlay();

	// 容灾检查：若静态网格体缺失则由配置层白盒网格兜底
	if (MeshComponent && !MeshComponent->GetStaticMesh())
	{
		if (const UCWProjectSettings* Cfg = UCWProjectSettings::Get())
		{
			if (UStaticMesh* FallbackMesh = Cfg->ResolveWhiteboxMesh(ECWWhiteboxShape::Cube))
			{
				MeshComponent->SetStaticMesh(FallbackMesh);
			}
		}
	}

	// 确保碰撞通道处于就绪状态
	if (MeshComponent)
	{
		MeshComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		MeshComponent->SetCollisionObjectType(ECC_WorldDynamic);
		MeshComponent->SetCollisionResponseToAllChannels(ECR_Block);
		// 休眠状态下对 Pawn 设为 Overlap，避免阻挡绊脚
		MeshComponent->SetCollisionResponseToChannel(ECC_Pawn, bIsAsleep ? ECR_Overlap : ECR_Block);
		MeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		MeshComponent->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
		MeshComponent->OnComponentHit.AddDynamic(this, &ACWItemActor::OnComponentHit);
	}

	// 显示名称兜底
	if (DisplayName.IsEmpty())
	{
		FString CleanName = ItemUniqueId.ToString();
		CleanName.RemoveFromStart(TEXT("Item_"));
		CleanName.RemoveFromStart(TEXT("item_"));
		DisplayName = FText::FromString(CleanName);
	}

	ApplyStyle();

	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		Spatial->RegisterItem(this);
	}

	if (bSimulatingPhysics)
	{
		WakePhysicalItem();
	}
	else
	{
		SetActorTickEnabled(false);
		bIsAsleep = false;
		PutPhysicalItemToSleep();
	}
}

void ACWItemActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GetWorld() && GetWorldTimerManager().IsTimerActive(SleepTimerHandle))
	{
		GetWorldTimerManager().ClearTimer(SleepTimerHandle);
	}
	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		Spatial->UnregisterItem(this);
	}
	Super::EndPlay(EndPlayReason);
}

static UMaterialInstanceDynamic* CreateItemMaterial(UObject* Outer, const FLinearColor& Color, float Roughness = 0.5f, float Metallic = 0.0f)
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

void ACWItemActor::ApplyStyle()
{
	if (!MeshComponent)
	{
		return;
	}
	bHasAppliedStyle = true;

	// 外观规格由 L2 数据层提供（DA_ItemVisuals -> DT_ItemVisuals，按物品 ID 子串匹配视觉档案）。
	// 覆盖原 `if (ItemIdStr.Contains("Candlestick"/"Dagger"/"Axe"/...))` 硬分支与 16 个部件的硬编码数值。
	const UCWProjectSettings* Settings = UCWProjectSettings::Get();
	const UCWItemVisualDataAsset* Registry = Settings ? Settings->ResolveItemVisual() : nullptr;
	const FString ItemIdStr = ItemUniqueId.ToString();

	const FCWItemVisualRow* Row = Registry ? Registry->FindProfileForItemId(ItemIdStr) : nullptr;
	if (!Row && Registry)
	{
		Row = Registry->FindDefaultProfile();
	}

	if (Row && Row->Parts.Num() > 0)
	{
		for (const FCWVisualPartSpec& Part : Row->Parts)
		{
			UStaticMeshComponent* Comp = nullptr;
			if (Part.PartSlot == TEXT("Body"))       { Comp = MeshComponent; }
			else if (Part.PartSlot == TEXT("Sub1"))  { Comp = SubMeshComponent1; }
			else if (Part.PartSlot == TEXT("Sub2"))  { Comp = SubMeshComponent2; }
			else if (Part.PartSlot == TEXT("Sub3"))  { Comp = SubMeshComponent3; }
			if (!Comp)
			{
				continue;
			}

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
						if (UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(this))
						{
							TWeakObjectPtr<UStaticMeshComponent> WeakComp(Comp);
							const FSoftObjectPath MeshPath = Part.MeshOverride.ToSoftObjectPath();
							Streaming->RequestSingleAssetAsync(
								FName(TEXT("ItemVisuals")),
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

			if (Part.bApplyVisibility)
			{
				Comp->SetVisibility(Part.bVisible);
			}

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

			if (Part.bApplyMaterial)
			{
				const FLinearColor MatColor = (Part.bHasStolenColor && bIsStolen) ? Part.StolenColor : Part.Color;
				Comp->SetMaterial(0, CreateItemMaterial(this, MatColor, Part.Roughness, Part.Metallic));
			}
		}
		return;
	}

	// 无损降级：未配置数据资产 / 档案为空时，复刻原"通用物品外观"分支（立方体 + 赃物红/普通蓝）
	UE_LOG(LogCW, Warning,
		TEXT("[VisualStyling] 道具 %s 未命中外观档案（DA_ItemVisuals / DT_ItemVisuals），改用通用占位外观。"),
		*ItemIdStr);
	if (UStaticMesh* CubeMesh = Settings ? Settings->ResolveWhiteboxMesh(ECWWhiteboxShape::Cube) : nullptr)
	{
		MeshComponent->SetStaticMesh(CubeMesh);
	}
	MeshComponent->SetWorldScale3D(FVector(0.35f, 0.35f, 0.35f));
	const FLinearColor FallbackColor = bIsStolen ? FLinearColor(0.95f, 0.15f, 0.15f) : FLinearColor(0.2f, 0.75f, 1.0f);
	MeshComponent->SetMaterial(0, CreateItemMaterial(this, FallbackColor, 0.5f, 0.1f));
	if (SubMeshComponent1) { SubMeshComponent1->SetVisibility(false); }
	if (SubMeshComponent2) { SubMeshComponent2->SetVisibility(false); }
	if (SubMeshComponent3) { SubMeshComponent3->SetVisibility(false); }
}

void ACWItemActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 物理模拟激活状态下，检测速度是否已低于静止阈值 (15 cm/s)
	if (bSimulatingPhysics && !bIsAsleep)
	{
		const float CurrentSpeed = MeshComponent ? MeshComponent->GetComponentVelocity().Size() : 0.0f;
		if (CurrentSpeed < 15.0f)
		{
			RestAccumulatedTime += DeltaSeconds;
			// 连续静止超过 0.6 秒，触发休眠，关闭物理模拟
			if (RestAccumulatedTime >= SleepDelaySeconds)
			{
				PutPhysicalItemToSleep();
			}
		}
		else
		{
			RestAccumulatedTime = 0.0f;
			if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
			{
				Spatial->UpdateItemLocation(this);
			}
		}
	}
}

void ACWItemActor::OnComponentHit(
	UPrimitiveComponent* HitComp,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComp,
	FVector NormalImpulse,
	const FHitResult& Hit)
{
	// 撞击发生时若速度较低，启动 0.6 秒着陆休眠定时器
	if (bSimulatingPhysics && !bIsAsleep)
	{
		const float Speed = MeshComponent ? MeshComponent->GetComponentVelocity().Size() : 0.0f;
		if (Speed < 30.0f)
		{
			if (GetWorld() && !GetWorldTimerManager().IsTimerActive(SleepTimerHandle))
			{
				GetWorldTimerManager().SetTimer(SleepTimerHandle, this, &ACWItemActor::PutPhysicalItemToSleep, SleepDelaySeconds, false);
			}
		}
		else if (GetWorld() && GetWorldTimerManager().IsTimerActive(SleepTimerHandle))
		{
			GetWorldTimerManager().ClearTimer(SleepTimerHandle);
		}
	}
}

void ACWItemActor::DropFrom(const FVector& SpawnLocation, const FVector& InitialVelocity)
{
	SetActorLocation(SpawnLocation, false, nullptr, ETeleportType::TeleportPhysics);
	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		Spatial->UpdateItemLocation(this);
	}
	WakePhysicalItem();

	if (MeshComponent)
	{
		MeshComponent->SetPhysicsLinearVelocity(InitialVelocity);
		MeshComponent->SetPhysicsAngularVelocityInDegrees(FVector(
			FMath::RandRange(-60.f, 60.f),
			FMath::RandRange(-60.f, 60.f),
			FMath::RandRange(-60.f, 60.f)));
	}
}

void ACWItemActor::PutPhysicalItemToSleep()
{
	if (bIsAsleep)
	{
		return;
	}

	bIsAsleep = true;
	bSimulatingPhysics = false;
	RestAccumulatedTime = 0.0f;
	SetActorTickEnabled(false);
	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		Spatial->UpdateItemLocation(this);
	}

	if (GetWorld() && GetWorldTimerManager().IsTimerActive(SleepTimerHandle))
	{
		GetWorldTimerManager().ClearTimer(SleepTimerHandle);
	}

	if (MeshComponent)
	{
		// 切入 Chaos 刚体休眠，彻底清零物理模拟 CPU 开销
		MeshComponent->PutRigidBodyToSleep();
		MeshComponent->SetSimulatePhysics(false);
		MeshComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	}

	UE_LOG(LogCW, Verbose, TEXT("[CWItemActor] 道具 %s 成功转入物理休眠 (0.6s 静止判定达成)."), *GetName());
}

void ACWItemActor::WakePhysicalItem()
{
	bIsAsleep = false;
	bSimulatingPhysics = true;
	RestAccumulatedTime = 0.0f;
	SetActorTickEnabled(true);

	if (GetWorld() && GetWorldTimerManager().IsTimerActive(SleepTimerHandle))
	{
		GetWorldTimerManager().ClearTimer(SleepTimerHandle);
	}

	if (MeshComponent)
	{
		// 重新唤醒刚体物理模拟并阻挡 Pawn
		MeshComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		MeshComponent->SetSimulatePhysics(true);
		MeshComponent->WakeRigidBody();
	}

	UE_LOG(LogCW, Verbose, TEXT("[CWItemActor] 道具 %s 被唤醒进入 Chaos 刚体碰撞模拟."), *GetName());
}
