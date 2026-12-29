// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/CWHUD.h"
#include "Core/HUD/CWHUDCompassRenderer.h"
#include "Core/HUD/CWHUDDialogueOverlay.h"
#include "Core/HUD/CWHUDQuestLogOverlay.h"
#include "Core/HUD/CWHUDInventoryOverlay.h"
#include "Core/HUD/CWHUDCharacterSheetOverlay.h"
#include "Core/HUD/CWHUDLootingOverlay.h"
#include "Core/HUD/CWHUDPauseOverlay.h"
#include "UI/CWInventoryWidget.h"
#include "UI/CWCharacterSheetWidget.h"
#include "UI/CWCausalTelemetryWidget.h"
#include "UI/CWUIKitSubsystem.h"
#include "UI/CWUIManagerSubsystem.h"
#include "UI/CWHUDRootWidget.h"
#include "UI/CWTradeWidget.h"
#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"
#include "Character/CWCharacter.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWTargetingComponent.h"
#include "Core/CWLog.h"
#include "Core/CWProjectSettings.h"
#include "Inventory/CWItemActor.h"
#include "Character/CWNPCCharacter.h"
#include "AI/CWAIController.h"
#include "Interaction/CWInteractionComponent.h"
#include "Core/CWGameModeBase.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "GameplayTagContainer.h"
#include "UI/CWUITheme.h"

namespace
{
	void ApplyJournalPointerMode(ACWHUD* HUD)
	{
		APlayerController* PC = HUD ? HUD->GetOwningPlayerController() : nullptr;
		if (!PC)
		{
			return;
		}

		PC->bShowMouseCursor = true;
		PC->bEnableClickEvents = true;
		PC->bEnableMouseOverEvents = true;

		FInputModeGameAndUI InputMode;
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(InputMode);
	}

	void RestoreGameplayInputAfterJournal(ACWHUD* HUD)
	{
		if (!HUD)
		{
			return;
		}

		HUD->LastUIClosedTime = FPlatformTime::Seconds();
		if (APlayerController* PC = HUD->GetOwningPlayerController())
		{
			if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()))
			{
				PlayerChar->NotifyUIClosed();
			}
			PC->bShowMouseCursor = false;
			FInputModeGameOnly InputMode;
			PC->SetInputMode(InputMode);
		}
	}
}

ACWHUD::ACWHUD()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;

	// 顶部 8 方位罗盘几何尺寸设定
	CompassWidth = 420.0f;
	CompassHeight = 32.0f;
	CompassTopOffset = 22.0f;
	CompassHalfFOV = 45.0f;
	bIsDialogueActive = false;
	CurrentDialogueNPC = nullptr;
	HoveredOptionIndex = -1;
	bCloseButtonHovered = false;
}

void ACWHUD::CloseAllModalStates()
{
	if (bIsDialogueActive || CurrentDialogueNPC || CurrentDialogueInteractable)
	{
		CloseDialogue();
	}
	if (bIsPauseMenuActive)
	{
		if (APlayerController* PC = GetOwningPlayerController())
		{
			PC->SetPause(false);
		}
	}
	bIsDialogueActive = false;
	bIsInventoryActive = false;
	bIsCharacterSheetActive = false;
	bIsQuestLogActive = false;
	bIsMapActive = false;
	bIsLootingActive = false;
	bIsTradeActive = false;
	bIsPickpocketActive = false;
	bIsPauseMenuActive = false;
	bDeathScreenMode = false;
	bIsReadingDocument = false;
	CurrentDialogueNPC = nullptr;
	CurrentDialogueInteractable = nullptr;
	CurrentLootingNPC = nullptr;
	CurrentTradeNPC = nullptr;
	CurrentLootingInteractable = nullptr;
	CurrentPickpocketNPC = nullptr;
	SceneDialogueActionIDs.Empty();
	SceneDialogueActionLabels.Empty();
	SceneDialogueActionTags.Empty();

	if (ActiveInventoryWidget && ActiveInventoryWidget->IsInViewport())
	{
		ActiveInventoryWidget->OnModalClosed();
		ActiveInventoryWidget->RemoveFromParent();
	}
	if (ActiveCharacterSheetWidget && ActiveCharacterSheetWidget->IsInViewport())
	{
		ActiveCharacterSheetWidget->OnModalClosed();
		ActiveCharacterSheetWidget->RemoveFromParent();
	}
}

void ACWHUD::RegisterPOI(FName Name, const FVector& Location, FLinearColor Color)
{
	// 若已存在同名地标，更新其坐标与着色
	for (FCWCompassPOI& POI : TrackedPOIs)
	{
		if (POI.Name == Name)
		{
			POI.WorldLocation = Location;
			POI.MarkerColor = Color;
			return;
		}
	}

	// 否则注册新地标
	FCWCompassPOI NewPOI;
	NewPOI.Name = Name;
	NewPOI.WorldLocation = Location;
	NewPOI.MarkerColor = Color;
	TrackedPOIs.Add(NewPOI);
}

bool ACWHUD::CalculateCompassPosition(
	float CenterX,
	float BarWidth,
	float HalfFOV,
	float CameraYaw,
	float TargetYaw,
	float& OutScreenX)
{
	// 计算摄像机朝向角与地标偏航角之间的标准化差值 [-180, 180]
	float DeltaYaw = FRotator::NormalizeAxis(TargetYaw - CameraYaw);
	if (FMath::Abs(DeltaYaw) > HalfFOV)
	{
		return false; // 超出罗盘半视场角，不渲染
	}

	// 映射到 [-1.0, 1.0] 空间并转换为屏幕像素坐标
	const float NormalizedOffset = DeltaYaw / HalfFOV;
	OutScreenX = CenterX + (NormalizedOffset * (BarWidth * 0.5f));
	return true;
}

// ======================================================================================
// 2D 素材接入（CWUIKit）
// --------------------------------------------------------------------------------------
// 素材由 Scripts/slice_blackriver_ui.py 切图、Scripts/import_blackriver_ui.py 导入，
// 落点 /Game/UI/BlackRiver/<Folder>/<ID>。此处统一走 UCWUIKitSubsystem 解析，
// 并保持"取不到就返回 false"的契约，让各 Overlay 无损回退到原有程序绘制。
// ======================================================================================

UTexture2D* ACWHUD::UIKitTexture(FName AssetId)
{
	UCWUIKitSubsystem* Kit = UCWUIKitSubsystem::Get(this);
	return Kit ? Kit->Resolve(AssetId) : nullptr;
}

bool ACWHUD::HasUIKitTexture(FName AssetId)
{
	return UIKitTexture(AssetId) != nullptr;
}

int32 ACWHUD::GetUIKitLoadedCount() const
{
	UCWUIKitSubsystem* Kit = UCWUIKitSubsystem::Get(this);
	return Kit ? Kit->GetLoadedCount() : 0;
}

void ACWHUD::BeginPlay()
{
	Super::BeginPlay();

	// 无头/暂停/模态场景下 DrawHUD 可能不派发，UMG 常驻层在 BeginPlay 先建立，
	// 保证 cw.UI.ProbeUMG 等诊断命令随时可读。
	if (UCWUIManagerSubsystem* UIManager = UCWUIManagerSubsystem::Get(this))
	{
		UIManager->EnsureHUDWidget(this);
	}
}

/**
 * @brief 每帧 HUD 驱动入口（Phase 3 收口后仅驱动 UMG 视图刷新，不再使用 Canvas 立即模式绘制）
 *
 * 关键可靠性设计：
 * - 不再依赖 Canvas 非空（移除旧版 if (!Canvas) return），确保无 Canvas 渲染帧下 UMG 状态仍能同步；
 * - 先更新各模态的 UMG 接管标志位，再统一调用 UIManager->RefreshHUD 完成数据到控件的增量刷新。
 */
void ACWHUD::DrawHUD()
{
	Super::DrawHUD();

	UCWUIManagerSubsystem* UIManager = UCWUIManagerSubsystem::Get(this);
	UCWHUDRootWidget* UMGRoot = UIManager ? UIManager->EnsureHUDWidget(this) : nullptr;
	const bool bUMGActive = UIManager && UIManager->IsUMGEnabled() && UMGRoot != nullptr;

	// 同步各模态当前是否由 UMG 视图层接管
	bDialogueUMGActive = bUMGActive && bIsDialogueActive && UIManager->IsDialogueUMGEnabled();
	bLootingUMGActive = bUMGActive && bIsLootingActive && UIManager->IsLootingUMGEnabled();
	bPickpocketUMGActive = bUMGActive && bIsPickpocketActive && UIManager->IsLootingUMGEnabled();
	bPauseUMGActive = bUMGActive && bIsPauseMenuActive && UIManager->IsPauseUMGEnabled();
	bInventoryUMGActive = bUMGActive && bIsInventoryActive && UIManager->IsInventoryUMGEnabled();
	bDocumentUMGActive = bUMGActive && bIsReadingDocument && UIManager->IsInventoryUMGEnabled();
	bCharacterSheetUMGActive =
		bUMGActive && bIsCharacterSheetActive && UIManager->IsCharacterSheetUMGEnabled();

	if (bUMGActive)
	{
		UIManager->RefreshHUD(this, IsAnyModalOpen());
	}
}

void ACWHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	SetCausalTelemetryVisible(false);
	if (ActiveInventoryWidget)
	{
		ActiveInventoryWidget->RemoveFromParent();
		ActiveInventoryWidget = nullptr;
	}
	if (ActiveCharacterSheetWidget)
	{
		ActiveCharacterSheetWidget->RemoveFromParent();
		ActiveCharacterSheetWidget = nullptr;
	}
	if (UCWUIManagerSubsystem* UIManager = UCWUIManagerSubsystem::Get(this))
	{
		UIManager->ReleaseHUDWidget();
	}
	Super::EndPlay(EndPlayReason);
}

void ACWHUD::HandleMouseClick()
{
	// Phase 3 收口：全部模态交互点击已由 UCWHUDRootWidget 的 UMG 按钮直接接管，保留空实现以兼容旧输入绑定。
}

void ACWHUD::RecordCombatTarget(AActor* TargetActor, float Duration)
{
	if (ACWNPCCharacter* NPC = Cast<ACWNPCCharacter>(TargetActor))
	{
		LastCombatTarget = NPC;
		LastCombatTargetTimer = FMath::Max(0.5f, Duration);
	}
}

void ACWHUD::TickCombatTarget(float DeltaSeconds)
{
	if (LastCombatTargetTimer > 0.0f)
	{
		LastCombatTargetTimer -= DeltaSeconds;
		if (LastCombatTargetTimer <= 0.0f || !LastCombatTarget.IsValid())
		{
			LastCombatTarget = nullptr;
			LastCombatTargetTimer = 0.0f;
		}
	}
}

void ACWHUD::AddFloatingDamage(float InDamage, bool bInCrit, const FVector& InWorldLoc)
{
	UCWHUDCompassRenderer::AddFloatingDamage(this, InDamage, bInCrit, InWorldLoc);
}

void ACWHUD::AddCombatCallout(const FString& Label, FLinearColor Color, const FVector& InWorldLoc, bool bEmphasize)
{
	UCWHUDCompassRenderer::AddCombatCallout(this, Label, Color, InWorldLoc, bEmphasize);
}

void ACWHUD::ShowNotification(const FString& Message, FLinearColor Color, float Duration)
{
	UCWHUDCompassRenderer::ShowNotification(this, Message, Color, Duration);
}

void ACWHUD::ShowOverheadBark(
	AActor* SpeakerActor,
	const FString& SpeakerName,
	const FString& Message,
	FLinearColor AccentColor,
	float Duration)
{
	// 按当前版本设计停用 NPC 头顶气泡（bark），避免误触发、遮挡交互提示与复读出戏
	(void)SpeakerActor;
	(void)SpeakerName;
	(void)Message;
	(void)AccentColor;
	(void)Duration;
	ActiveOverheadBarks.Reset();
}

void ACWHUD::OpenDialogue(ACWNPCCharacter* InNPC)
{
	UCWHUDDialogueOverlay::OpenDialogue(this, InNPC);
}

void ACWHUD::OpenInteractableDialogue(ACWInteractableActor* InInteractable)
{
	UCWHUDDialogueOverlay::OpenInteractableDialogue(this, InInteractable);
}

void ACWHUD::CloseDialogue()
{
	UCWHUDDialogueOverlay::CloseDialogue(this);
}

void ACWHUD::ScrollDialogueOptions(int32 Delta)
{
	UCWHUDDialogueOverlay::ScrollDialogueOptions(this, Delta);
}

void ACWHUD::ExecuteChannelOption(int32 OptionIndex)
{
	UCWHUDDialogueOverlay::ExecuteChannelOption(this, OptionIndex);
}

void ACWHUD::OpenPickpocketing(ACWNPCCharacter* InNPC)
{
	UCWHUDLootingOverlay::OpenPickpocketing(this, InNPC);
}

void ACWHUD::ClosePickpocketing()
{
	UCWHUDLootingOverlay::ClosePickpocketing(this);
}

void ACWHUD::StealItem(int32 ItemIndex)
{
	UCWHUDLootingOverlay::StealItem(this, ItemIndex);
}

void ACWHUD::PlantItem(int32 PlayerInvIndex)
{
	UCWHUDLootingOverlay::PlantItem(this, PlayerInvIndex);
}

void ACWHUD::ToggleInventory()
{
	UCWHUDInventoryOverlay::ToggleInventory(this);
}

void ACWHUD::OpenInventory()
{
	if (APlayerController* PC = GetOwningPlayerController())
	{
		if (const ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()); PlayerChar && PlayerChar->IsDead())
		{
			return;
		}
	}
	UCWHUDInventoryOverlay::OpenInventory(this);
}

void ACWHUD::DropInventoryItem(int32 ItemIndex)
{
	UCWHUDInventoryOverlay::DropInventoryItem(this, ItemIndex);
}

void ACWHUD::UseInventoryItem(int32 ItemIndex)
{
	UCWHUDInventoryOverlay::UseInventoryItem(this, ItemIndex);
}

void ACWHUD::CloseInventory()
{
	UCWHUDInventoryOverlay::CloseInventory(this);
}

void ACWHUD::ToggleCharacterSheet()
{
	UCWHUDCharacterSheetOverlay::ToggleCharacterSheet(this);
}

void ACWHUD::ToggleQuestLog()
{
	if (bIsQuestLogActive)
	{
		CloseQuestLog();
	}
	else
	{
		OpenQuestLog();
	}
}

void ACWHUD::OpenQuestLog()
{
	if (bIsDialogueActive)
	{
		return;
	}
	if (APlayerController* PC = GetOwningPlayerController())
	{
		if (const ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()); PlayerChar && PlayerChar->IsDead())
		{
			return;
		}
	}
	// 任务图谱为只读模态：打开前先收起其它模态，避免输入与暂停状态互相污染
	CloseAllModalStates();
	bIsQuestLogActive = true;
	ApplyJournalPointerMode(this);
}

void ACWHUD::CloseQuestLog()
{
	bIsQuestLogActive = false;
	if (!IsAnyModalOpen())
	{
		RestoreGameplayInputAfterJournal(this);
	}
}

void ACWHUD::ToggleMap()
{
	if (bIsMapActive)
	{
		CloseMap();
	}
	else
	{
		OpenMap();
	}
}

void ACWHUD::OpenMap()
{
	if (bIsDialogueActive)
	{
		return;
	}
	if (APlayerController* PC = GetOwningPlayerController())
	{
		if (const ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()); PlayerChar && PlayerChar->IsDead())
		{
			return;
		}
	}
	// 商路地图与任务图谱同级：打开前先收起其它模态，避免输入与暂停状态互相污染
	CloseAllModalStates();
	bIsMapActive = true;
	ApplyJournalPointerMode(this);
}

void ACWHUD::CloseMap()
{
	bIsMapActive = false;
	if (!IsAnyModalOpen())
	{
		RestoreGameplayInputAfterJournal(this);
	}
}

void ACWHUD::OpenCharacterSheet()
{
	if (APlayerController* PC = GetOwningPlayerController())
	{
		if (const ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()); PlayerChar && PlayerChar->IsDead())
		{
			return;
		}
	}
	UCWHUDCharacterSheetOverlay::OpenCharacterSheet(this);
}

void ACWHUD::CloseCharacterSheet()
{
	UCWHUDCharacterSheetOverlay::CloseCharacterSheet(this);
}

void ACWHUD::OpenDocumentReader(const FText& InTitle, const FText& InBody)
{
	if (APlayerController* PC = GetOwningPlayerController())
	{
		if (const ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()); PlayerChar && PlayerChar->IsDead())
		{
			return;
		}
	}
	UCWHUDInventoryOverlay::OpenDocumentReader(this, InTitle, InBody);
}

void ACWHUD::CloseDocumentReader()
{
	UCWHUDInventoryOverlay::CloseDocumentReader(this);
}

void ACWHUD::OpenLooting(ACWNPCCharacter* InNPC)
{
	UCWHUDLootingOverlay::OpenLooting(this, InNPC);
}

void ACWHUD::OpenInteractableLooting(ACWInteractableActor* InInteractable)
{
	UCWHUDLootingOverlay::OpenInteractableLooting(this, InInteractable);
}

void ACWHUD::CloseLooting()
{
	UCWHUDLootingOverlay::CloseLooting(this);
}

bool ACWHUD::OpenTrade(ACWNPCCharacter* InMerchantNPC)
{
	if (!InMerchantNPC)
	{
		return false;
	}
	if (APlayerController* PC = GetOwningPlayerController())
	{
		if (const ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()); PlayerChar && PlayerChar->IsDead())
		{
			return false;
		}
	}
	const UCWProjectSettings* Settings = UCWProjectSettings::Get();
	if (!Settings || !Settings->ResolveTradeWidgetClass())
	{
		ShowNotification(TEXT("交易面板蓝图尚未生成，请先运行 Scripts/ui/generate_trade_wbp.py 或改用对话中的单品购买项。"), FLinearColor(0.95f, 0.65f, 0.2f, 1.0f));
		return false;
	}
	if (UWorld* World = GetWorld())
	{
		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			if (GM->WorldSimulation)
			{
				FString RejectReason;
				if (!GM->WorldSimulation->CanMerchantTradeWithPlayer(InMerchantNPC->NPCID, RejectReason))
				{
					ShowNotification(RejectReason.IsEmpty() ? TEXT("当前无法与对方交易。") : RejectReason, FLinearColor(0.95f, 0.55f, 0.2f, 1.0f));
					return false;
				}
			}
		}
	}

	CloseAllModalStates();
	bIsTradeActive = true;
	CurrentTradeNPC = InMerchantNPC;

	if (APlayerController* PC = GetOwningPlayerController())
	{
		PC->bShowMouseCursor = true;
		PC->bEnableClickEvents = true;
		PC->bEnableMouseOverEvents = true;

		FInputModeGameAndUI InputMode;
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(InputMode);
	}
	return true;
}

void ACWHUD::CloseTrade()
{
	bIsTradeActive = false;
	CurrentTradeNPC = nullptr;
	LastUIClosedTime = FPlatformTime::Seconds();

	if (APlayerController* MyPC = GetOwningPlayerController())
	{
		if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(MyPC->GetPawn()))
		{
			PlayerChar->NotifyUIClosed();
		}
		MyPC->bShowMouseCursor = false;
		FInputModeGameOnly InputMode;
		MyPC->SetInputMode(InputMode);
	}
}

void ACWHUD::LootItem(int32 ItemIndex)
{
	UCWHUDLootingOverlay::LootItem(this, ItemIndex);
}

void ACWHUD::LootAllItems()
{
	UCWHUDLootingOverlay::LootAllItems(this);
}

void ACWHUD::OpenPauseMenu()
{
	UCWHUDPauseOverlay::OpenPauseMenu(this);
}

void ACWHUD::OpenDeathMenu()
{
	UCWHUDPauseOverlay::OpenDeathMenu(this);
}

void ACWHUD::ClosePauseMenu()
{
	UCWHUDPauseOverlay::ClosePauseMenu(this);
}

void ACWHUD::TogglePauseMenu()
{
	UCWHUDPauseOverlay::TogglePauseMenu(this);
}

void ACWHUD::OpenSaveGameBrowser()
{
	UCWHUDPauseOverlay::OpenSaveGameBrowser(this);
}

void ACWHUD::OpenLoadGameBrowser()
{
	UCWHUDPauseOverlay::OpenLoadGameBrowser(this);
}

void ACWHUD::BackToPauseMainMenu()
{
	UCWHUDPauseOverlay::BackToPauseMainMenu(this);
}

void ACWHUD::RefreshSaveSlotList()
{
	UCWHUDPauseOverlay::RefreshSaveSlotList(this);
}

void ACWHUD::ToggleCausalTelemetry()
{
	SetCausalTelemetryVisible(!bIsCausalTelemetryVisible);
}

void ACWHUD::SetCausalTelemetryVisible(bool bVisible)
{
	APlayerController* PC = GetOwningPlayerController();
	if (bVisible && !PC)
	{
		bIsCausalTelemetryVisible = false;
		return;
	}
	bIsCausalTelemetryVisible = bVisible;

	if (bIsCausalTelemetryVisible)
	{
		TSubclassOf<UCWCausalTelemetryWidget> WidgetCls = CausalTelemetryWidgetClass;
		if (!WidgetCls)
		{
			if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
			{
				WidgetCls = Settings->ResolveCausalTelemetryWidgetClass();
			}
		}
		if (!WidgetCls)
		{
			WidgetCls = UCWCausalTelemetryWidget::StaticClass();
		}

		if (!ActiveCausalTelemetryWidget && PC && WidgetCls)
		{
			ActiveCausalTelemetryWidget = CreateWidget<UCWCausalTelemetryWidget>(PC, WidgetCls);
		}
		if (ActiveCausalTelemetryWidget)
		{
			if (!ActiveCausalTelemetryWidget->IsInViewport())
			{
				ActiveCausalTelemetryWidget->AddToViewport(50);
			}
			ActiveCausalTelemetryWidget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			ActiveCausalTelemetryWidget->ActivateTelemetryOverlay();
		}
	}
	else if (ActiveCausalTelemetryWidget)
	{
		ActiveCausalTelemetryWidget->DeactivateTelemetryOverlay();
		if (ActiveCausalTelemetryWidget->IsInViewport())
		{
			ActiveCausalTelemetryWidget->RemoveFromParent();
		}
	}
}
