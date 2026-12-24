// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/CWProjectSettings.h"
#include "Core/CWLog.h"
#include "Character/CWCharacterAnimSetDataAsset.h"
#include "UI/CWUIKitRegistryDataAsset.h"
#include "UI/CWHUDRootWidget.h"
#include "UI/CWDialogueWidget.h"
#include "UI/CWOverheadBarkWidget.h"
#include "UI/CWInventoryScreenWidget.h"
#include "UI/CWDocumentReaderWidget.h"
#include "UI/CWQuestLogWidget.h"
#include "UI/CWMapWidget.h"
#include "UI/CWPauseMenuWidget.h"
#include "UI/CWLootingWidget.h"
#include "UI/CWCharacterSheetPanelWidget.h"
#include "UI/CWCausalTelemetryWidget.h"
#include "Character/CWInputConfigDataAsset.h"
#include "Interaction/CWInteractableVisualDataAsset.h"
#include "Inventory/CWItemVisualDataAsset.h"
#include "Character/CWGestureLibraryDataAsset.h"
#include "AI/CWCognitiveActionCatalogDataAsset.h"
#include "Character/CWActionPresentationDataAsset.h"
#include "Character/CWNPCVisualProfileDataAsset.h"
#include "Character/CWNPCCharacter.h"
#include "Combat/CWWeaponDataAsset.h"
#include "Core/Scene/CWSceneDefinitionDataAsset.h"
#include "Camera/CameraShakeBase.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "UObject/SoftObjectPtr.h"

UCWProjectSettings::UCWProjectSettings()
{
	// 所有资产槽位默认留空：真实路径只写在 Config/DefaultGame.ini 或编辑器面板中，
	// 保证 C++ 侧零硬编码资产路径（架构门禁 [4] 硬编码资产路径门）。
	CategoryName = TEXT("Game");
	SectionName = TEXT("TheCovertWeb");
}

const UCWProjectSettings* UCWProjectSettings::Get()
{
	return GetDefault<UCWProjectSettings>();
}

UCWProjectSettings* UCWProjectSettings::GetMutable()
{
	return GetMutableDefault<UCWProjectSettings>();
}

FName UCWProjectSettings::GetCategoryName() const
{
	// 固定归入 Project Settings -> Game，避免 config=Game 默认落到 "Project" 根级
	return FName(TEXT("Game"));
}

FName UCWProjectSettings::GetSectionName() const
{
	return FName(TEXT("TheCovertWeb"));
}

TSubclassOf<APawn> UCWProjectSettings::ResolveDefaultPawnClass(TSubclassOf<APawn> Fallback) const
{
	if (DefaultPawnClass.IsNull())
	{
		return Fallback;
	}

	if (UClass* LoadedClass = DefaultPawnClass.LoadSynchronous())
	{
		if (LoadedClass->IsChildOf(APawn::StaticClass()))
		{
			return LoadedClass;
		}
		UE_LOG(LogCW, Warning,
			TEXT("[CWProjectSettings] DefaultPawnClass=%s 不是 APawn 子类，回退原生类。"),
			*DefaultPawnClass.ToString());
		return Fallback;
	}

	UE_LOG(LogCW, Warning,
		TEXT("[CWProjectSettings] DefaultPawnClass=%s 加载失败（资产可能已移动/删除），回退原生类。"),
		*DefaultPawnClass.ToString());
	return Fallback;
}

TSubclassOf<AHUD> UCWProjectSettings::ResolveDefaultHUDClass(TSubclassOf<AHUD> Fallback) const
{
	if (DefaultHUDClass.IsNull())
	{
		return Fallback;
	}

	if (UClass* LoadedClass = DefaultHUDClass.LoadSynchronous())
	{
		if (LoadedClass->IsChildOf(AHUD::StaticClass()))
		{
			return LoadedClass;
		}
		UE_LOG(LogCW, Warning,
			TEXT("[CWProjectSettings] DefaultHUDClass=%s 不是 AHUD 子类，回退原生类。"),
			*DefaultHUDClass.ToString());
		return Fallback;
	}

	UE_LOG(LogCW, Warning,
		TEXT("[CWProjectSettings] DefaultHUDClass=%s 加载失败（资产可能已移动/删除），回退原生类。"),
		*DefaultHUDClass.ToString());
	return Fallback;
}

UDataAsset* UCWProjectSettings::ResolveDataAsset(const TSoftObjectPtr<UDataAsset>& Slot, const TCHAR* SlotName) const
{
	if (Slot.IsNull())
	{
		return nullptr;
	}

	if (UDataAsset* Asset = Slot.LoadSynchronous())
	{
		return Asset;
	}

	UE_LOG(LogCW, Warning,
		TEXT("[CWProjectSettings] 数据资产槽位 %s=%s 加载失败，调用方将走白盒/旧路径兜底。"),
		SlotName ? SlotName : TEXT("<unnamed>"),
		*Slot.ToString());
	return nullptr;
}

const UCWCharacterAnimSetDataAsset* UCWProjectSettings::ResolveCharacterAnimSet() const
{
	if (CharacterAnimSet.IsNull())
	{
		return nullptr;
	}

	if (const UCWCharacterAnimSetDataAsset* Loaded = CharacterAnimSet.LoadSynchronous())
	{
		return Loaded;
	}

	UE_LOG(LogCW, Warning,
		TEXT("[CWProjectSettings] CharacterAnimSet=%s 加载失败，角色将保持构造函数默认动作配置。"),
		*CharacterAnimSet.ToString());
	return nullptr;
}

UStaticMesh* UCWProjectSettings::ResolveWhiteboxMesh(ECWWhiteboxShape Shape) const
{
	const TSoftObjectPtr<UStaticMesh>* Slot = nullptr;
	switch (Shape)
	{
	case ECWWhiteboxShape::Cube:     Slot = &WhiteboxCubeMesh;     break;
	case ECWWhiteboxShape::Cylinder: Slot = &WhiteboxCylinderMesh; break;
	case ECWWhiteboxShape::Plane:    Slot = &WhiteboxPlaneMesh;    break;
	case ECWWhiteboxShape::Sphere:   Slot = &WhiteboxSphereMesh;   break;
	default: break;
	}

	if (!Slot || Slot->IsNull())
	{
		return nullptr;
	}

	if (UStaticMesh* Mesh = Slot->LoadSynchronous())
	{
		return Mesh;
	}

	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] 白盒网格 %s 加载失败，调用方将跳过赋值。"), *Slot->ToString());
	return nullptr;
}

UMaterialInterface* UCWProjectSettings::ResolveWhiteboxBaseMaterial() const
{
	if (WhiteboxBaseMaterial.IsNull())
	{
		return nullptr;
	}
	if (UMaterialInterface* Mat = WhiteboxBaseMaterial.LoadSynchronous())
	{
		return Mat;
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] 白盒基材 %s 加载失败，回退引擎默认材质。"),
		*WhiteboxBaseMaterial.ToString());
	return nullptr;
}

const UCWUIKitRegistryDataAsset* UCWProjectSettings::ResolveUIKitRegistry() const
{
	if (UIKitRegistry.IsNull())
	{
		return nullptr;
	}
	if (const UCWUIKitRegistryDataAsset* Loaded = UIKitRegistry.LoadSynchronous())
	{
		return Loaded;
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] UIKitRegistry=%s 加载失败，UI 语义映射退回内置兜底。"),
		*UIKitRegistry.ToString());
	return nullptr;
}

FString UCWProjectSettings::GetUIKitRootPackagePath() const
{
	FString Root = UIKitRootPackagePath;
	Root.TrimEndInline();
	while (Root.EndsWith(TEXT("/")))
	{
		Root.LeftChopInline(1);
	}
	// 未配置时返回空串：素材解析会自然失败并回退到 Canvas 程序绘制（无损降级），
	// 避免在 C++ 里再写一份资产包路径默认值。
	return Root;
}

FString UCWProjectSettings::GetUIKitPackageRootForFolder(FName Folder) const
{
	if (!Folder.IsNone() && !UIKitCommonPackagePath.IsEmpty() && UIKitCommonFolders.Contains(Folder))
	{
		FString CommonRoot = UIKitCommonPackagePath;
		CommonRoot.TrimEndInline();
		while (CommonRoot.EndsWith(TEXT("/")))
		{
			CommonRoot.LeftChopInline(1);
		}
		if (!CommonRoot.IsEmpty())
		{
			return CommonRoot;
		}
	}
	return GetUIKitRootPackagePath();
}

const UCWInteractableVisualDataAsset* UCWProjectSettings::ResolveInteractableVisual() const
{
	if (InteractableVisualRegistry.IsNull())
	{
		return nullptr;
	}
	if (const UCWInteractableVisualDataAsset* Loaded = InteractableVisualRegistry.LoadSynchronous())
	{
		return Loaded;
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] InteractableVisualRegistry=%s 加载失败，交互物将使用通用占位外观。"),
		*InteractableVisualRegistry.ToString());
	return nullptr;
}

const UCWItemVisualDataAsset* UCWProjectSettings::ResolveItemVisual() const
{
	if (ItemVisualRegistry.IsNull())
	{
		return nullptr;
	}
	if (const UCWItemVisualDataAsset* Loaded = ItemVisualRegistry.LoadSynchronous())
	{
		return Loaded;
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] ItemVisualRegistry=%s 加载失败，道具将使用通用占位外观。"),
		*ItemVisualRegistry.ToString());
	return nullptr;
}

const UCWGestureLibraryDataAsset* UCWProjectSettings::ResolveGestureLibrary() const
{
	if (GestureLibrary.IsNull())
	{
		return nullptr;
	}
	if (const UCWGestureLibraryDataAsset* Loaded = GestureLibrary.LoadSynchronous())
	{
		return Loaded;
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] GestureLibrary=%s 加载失败，手势播放将直接返回失败。"),
		*GestureLibrary.ToString());
	return nullptr;
}

const UCWNPCVisualProfileDataAsset* UCWProjectSettings::ResolveNPCVisualProfile() const
{
	if (NPCVisualProfile.IsNull())
	{
		return nullptr;
	}
	if (const UCWNPCVisualProfileDataAsset* Loaded = NPCVisualProfile.LoadSynchronous())
	{
		return Loaded;
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] NPCVisualProfile=%s 加载失败，NPC 将保留构造期白盒占位。"),
		*NPCVisualProfile.ToString());
	return nullptr;
}

TSubclassOf<UCWHUDRootWidget> UCWProjectSettings::ResolveHUDRootWidgetClass(TSubclassOf<UCWHUDRootWidget> Fallback) const
{
	if (HUDRootWidgetClass.IsNull())
	{
		return Fallback;
	}
	if (UClass* Loaded = HUDRootWidgetClass.LoadSynchronous())
	{
		if (Loaded->IsChildOf(UCWHUDRootWidget::StaticClass()))
		{
			return Loaded;
		}
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] HUDRootWidgetClass=%s 加载失败或非 UCWHUDRootWidget 子类，回退原生 C++ 类。"),
		*HUDRootWidgetClass.ToString());
	return Fallback;
}

TSubclassOf<UCWDialogueWidget> UCWProjectSettings::ResolveDialogueWidgetClass() const
{
	if (DialogueWidgetClass.IsNull())
	{
		return nullptr;
	}
	if (UClass* Loaded = DialogueWidgetClass.LoadSynchronous())
	{
		if (Loaded->IsChildOf(UCWDialogueWidget::StaticClass()))
		{
			return Loaded;
		}
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] DialogueWidgetClass=%s 加载失败或非 UCWDialogueWidget 子类，回退程序化对话树。"),
		*DialogueWidgetClass.ToString());
	return nullptr;
}

TSubclassOf<UCWOverheadBarkWidget> UCWProjectSettings::ResolveOverheadBarkWidgetClass() const
{
	if (OverheadBarkWidgetClass.IsNull())
	{
		return nullptr;
	}
	if (UClass* Loaded = OverheadBarkWidgetClass.LoadSynchronous())
	{
		if (Loaded->IsChildOf(UCWOverheadBarkWidget::StaticClass()))
		{
			return Loaded;
		}
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] OverheadBarkWidgetClass=%s 加载失败或非 UCWOverheadBarkWidget 子类，回退程序化 Bark 池。"),
		*OverheadBarkWidgetClass.ToString());
	return nullptr;
}

TSubclassOf<UCWInventoryScreenWidget> UCWProjectSettings::ResolveInventoryScreenWidgetClass() const
{
	if (InventoryScreenClass.IsNull())
	{
		return nullptr;
	}
	if (UClass* Loaded = InventoryScreenClass.LoadSynchronous())
	{
		if (Loaded->IsChildOf(UCWInventoryScreenWidget::StaticClass()))
		{
			return Loaded;
		}
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] InventoryScreenClass=%s 加载失败或非 UCWInventoryScreenWidget 子类，回退程序化背包树。"),
		*InventoryScreenClass.ToString());
	return nullptr;
}

TSubclassOf<UCWDocumentReaderWidget> UCWProjectSettings::ResolveDocumentReaderWidgetClass() const
{
	if (DocumentReaderClass.IsNull())
	{
		return nullptr;
	}
	if (UClass* Loaded = DocumentReaderClass.LoadSynchronous())
	{
		if (Loaded->IsChildOf(UCWDocumentReaderWidget::StaticClass()))
		{
			return Loaded;
		}
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] DocumentReaderClass=%s 加载失败或非 UCWDocumentReaderWidget 子类，回退程序化阅读器。"),
		*DocumentReaderClass.ToString());
	return nullptr;
}

TSubclassOf<UCWCausalTelemetryWidget> UCWProjectSettings::ResolveCausalTelemetryWidgetClass() const
{
	if (CausalTelemetryWidgetClass.IsNull())
	{
		return nullptr;
	}
	if (UClass* Loaded = CausalTelemetryWidgetClass.LoadSynchronous())
	{
		if (Loaded->IsChildOf(UCWCausalTelemetryWidget::StaticClass()))
		{
			return Loaded;
		}
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] CausalTelemetryWidgetClass=%s 加载失败或非 UCWCausalTelemetryWidget 子类，回退程序化诊断树。"),
		*CausalTelemetryWidgetClass.ToString());
	return nullptr;
}

TSubclassOf<UCWQuestLogWidget> UCWProjectSettings::ResolveQuestLogWidgetClass() const
{
	if (QuestLogWidgetClass.IsNull())
	{
		return nullptr;
	}
	if (UClass* Loaded = QuestLogWidgetClass.LoadSynchronous())
	{
		if (Loaded->IsChildOf(UCWQuestLogWidget::StaticClass()))
		{
			return Loaded;
		}
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] QuestLogWidgetClass=%s 加载失败或非 UCWQuestLogWidget 子类，回退程序化任务日志。"),
		*QuestLogWidgetClass.ToString());
	return nullptr;
}

TSubclassOf<UCWMapWidget> UCWProjectSettings::ResolveMapWidgetClass() const
{
	if (MapWidgetClass.IsNull())
	{
		return nullptr;
	}
	if (UClass* Loaded = MapWidgetClass.LoadSynchronous())
	{
		if (Loaded->IsChildOf(UCWMapWidget::StaticClass()))
		{
			return Loaded;
		}
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] MapWidgetClass=%s 加载失败或非 UCWMapWidget 子类，地图页不可用。"),
		*MapWidgetClass.ToString());
	return nullptr;
}

TSubclassOf<UCWPauseMenuWidget> UCWProjectSettings::ResolvePauseMenuWidgetClass() const
{
	if (PauseMenuWidgetClass.IsNull())
	{
		return nullptr;
	}
	if (UClass* Loaded = PauseMenuWidgetClass.LoadSynchronous())
	{
		if (Loaded->IsChildOf(UCWPauseMenuWidget::StaticClass()))
		{
			return Loaded;
		}
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] PauseMenuWidgetClass=%s 加载失败或非 UCWPauseMenuWidget 子类，回退程序化暂停菜单。"),
		*PauseMenuWidgetClass.ToString());
	return nullptr;
}

TSubclassOf<UCWLootingWidget> UCWProjectSettings::ResolveLootingWidgetClass() const
{
	if (LootingWidgetClass.IsNull())
	{
		return nullptr;
	}
	if (UClass* Loaded = LootingWidgetClass.LoadSynchronous())
	{
		if (Loaded->IsChildOf(UCWLootingWidget::StaticClass()))
		{
			return Loaded;
		}
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] LootingWidgetClass=%s 加载失败或非 UCWLootingWidget 子类，回退程序化搜刮面板。"),
		*LootingWidgetClass.ToString());
	return nullptr;
}

TSubclassOf<UCWCharacterSheetPanelWidget> UCWProjectSettings::ResolveCharacterSheetWidgetClass() const
{
	if (CharacterSheetWidgetClass.IsNull())
	{
		return nullptr;
	}
	if (UClass* Loaded = CharacterSheetWidgetClass.LoadSynchronous())
	{
		if (Loaded->IsChildOf(UCWCharacterSheetPanelWidget::StaticClass()))
		{
			return Loaded;
		}
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] CharacterSheetWidgetClass=%s 加载失败或非 UCWCharacterSheetPanelWidget 子类，回退程序化角色档案。"),
		*CharacterSheetWidgetClass.ToString());
	return nullptr;
}

const UCWInputConfigDataAsset* UCWProjectSettings::ResolveInputConfig() const
{
	if (InputConfig.IsNull())
	{
		return nullptr;
	}
	if (const UCWInputConfigDataAsset* Loaded = InputConfig.LoadSynchronous())
	{
		return Loaded;
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] InputConfig=%s 加载失败，回退旧版输入绑定。"),
		*InputConfig.ToString());
	return nullptr;
}

TSubclassOf<ACWNPCCharacter> UCWProjectSettings::ResolveDefaultNPCClass(TSubclassOf<ACWNPCCharacter> Fallback) const
{
	if (DefaultNPCClass.IsNull())
	{
		return Fallback;
	}
	if (UClass* Loaded = DefaultNPCClass.LoadSynchronous())
	{
		if (Loaded->IsChildOf(ACWNPCCharacter::StaticClass()))
		{
			return Loaded;
		}
		UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] DefaultNPCClass=%s 不是 ACWNPCCharacter 子类，回退默认类。"),
			*DefaultNPCClass.ToString());
		return Fallback;
	}
	UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] DefaultNPCClass=%s 加载失败，回退原生 ACWNPCCharacter。"),
		*DefaultNPCClass.ToString());
	return Fallback;
}

UCWWeaponDataAsset* UCWProjectSettings::ResolveSecondaryWeaponAsset() const
{
	if (SecondaryWeaponAsset.IsNull())
	{
		return nullptr;
	}
	return SecondaryWeaponAsset.LoadSynchronous();
}

TSubclassOf<UCameraShakeBase> UCWProjectSettings::ResolveHitCameraShake() const
{
	if (HitCameraShakeClass.IsNull())
	{
		return nullptr;
	}
	if (UClass* Loaded = HitCameraShakeClass.LoadSynchronous())
	{
		if (Loaded->IsChildOf(UCameraShakeBase::StaticClass()))
		{
			return Loaded;
		}
		UE_LOG(LogCW, Warning, TEXT("[CWProjectSettings] HitCameraShakeClass=%s 不是 UCameraShakeBase 子类，忽略。"),
			*HitCameraShakeClass.ToString());
	}
	return nullptr;
}

UCWSceneDefinitionDataAsset* UCWProjectSettings::ResolveMinimalSandboxDefinition() const
{
	if (MinimalSandboxDefinition.IsNull())
	{
		return nullptr;
	}
	return MinimalSandboxDefinition.LoadSynchronous();
}

const UCWCognitiveActionCatalogDataAsset* UCWProjectSettings::ResolveCognitiveActionCatalog() const
{
	if (CognitiveActionCatalog.IsNull())
	{
		return nullptr;
	}
	return CognitiveActionCatalog.LoadSynchronous();
}

const UCWActionPresentationDataAsset* UCWProjectSettings::ResolveActionPresentationLibrary() const
{
	if (ActionPresentationLibrary.IsNull())
	{
		return nullptr;
	}
	return ActionPresentationLibrary.LoadSynchronous();
}
