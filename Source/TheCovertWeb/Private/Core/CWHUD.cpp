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

void ACWHUD::DrawShadowedText(const FString& Text, const FLinearColor& Color, float X, float Y,
	float Scale, float ShadowOffset)
{
	if (Text.IsEmpty())
	{
		return;
	}
	// 1px 暗色投影：亮沙地/浅色背景下保证文字对比度，绘制顺序为先影后字。
	AHUD::DrawText(Text, CWUITheme::TextShadow, X + ShadowOffset, Y + ShadowOffset, nullptr, Scale);
	AHUD::DrawText(Text, Color, X, Y, nullptr, Scale);
}

void ACWHUD::DrawTextCentered(const FString& Text, const FLinearColor& Color,
	float RectX, float RectY, float RectW, float RectH, float Scale, bool bShadow)
{
	float TextW = 0.0f;
	float TextH = 0.0f;
	AHUD::GetTextSize(Text, TextW, TextH, nullptr, Scale);
	const float TextX = RectX + (RectW - TextW) * 0.5f;
	const float TextY = RectY + (RectH - TextH) * 0.5f;
	if (bShadow)
	{
		DrawShadowedText(Text, Color, TextX, TextY, Scale);
	}
	else
	{
		AHUD::DrawText(Text, Color, TextX, TextY, nullptr, Scale);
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
	if (CurrentDialogueNPC)
	{
		if (ACWAIController* CWAI = CurrentDialogueNPC->GetCWAIController())
		{
			CWAI->NotifyDialogueEnded();
		}
	}
	CurrentDialogueNPC = nullptr;
	HoveredOptionIndex = -1;
	bCloseButtonHovered = false;
}

void ACWHUD::CloseAllModalStates()
{
	bIsDialogueActive = false;
	bIsInventoryActive = false;
	bIsCharacterSheetActive = false;
	bIsQuestLogActive = false;
	bIsMapActive = false;
	bIsLootingActive = false;
	bIsPickpocketActive = false;
	bIsPauseMenuActive = false;
	bIsReadingDocument = false;
	CurrentDialogueNPC = nullptr;
	CurrentDialogueInteractable = nullptr;
	CurrentLootingNPC = nullptr;
	CurrentLootingInteractable = nullptr;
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

bool ACWHUD::DrawUIKitTexture(FName AssetId, float X, float Y, float W, float H,
	const FLinearColor& Tint, float Rotation)
{
	UTexture2D* Texture = UIKitTexture(AssetId);
	if (!Texture || W <= 0.0f || H <= 0.0f)
	{
		return false;
	}
	// 像素对齐：整图像素对齐绘制，避免半像素采样造成的边缘模糊
	DrawTexture(Texture, FMath::RoundToFloat(X), FMath::RoundToFloat(Y),
		FMath::Max(1.0f, FMath::RoundToFloat(W)), FMath::Max(1.0f, FMath::RoundToFloat(H)),
		0.0f, 0.0f, 1.0f, 1.0f, Tint, BLEND_Translucent, 1.0f, false, Rotation);
	return true;
}

bool ACWHUD::DrawUIKitBrush(FName AssetId, float X, float Y, float W, float H,
	const FLinearColor& Tint, float MaxCornerPx)
{
	UTexture2D* Texture = UIKitTexture(AssetId);
	if (!Texture || W <= 0.0f || H <= 0.0f)
	{
		return false;
	}

	const float TexW = static_cast<float>(FMath::Max(1, Texture->GetSizeX()));
	const float TexH = static_cast<float>(FMath::Max(1, Texture->GetSizeY()));

	FVector4 Margins;
	UCWUIKitSubsystem* Kit = UCWUIKitSubsystem::Get(this);
	if (!Kit || !Kit->GetNineSlice(AssetId, Margins))
	{
		// 无九宫格配置：整图拉伸
		DrawTexture(Texture, X, Y, W, H, 0.0f, 0.0f, 1.0f, 1.0f, Tint, BLEND_Translucent);
		return true;
	}

	// 九宫格几何：**角块统一缩放**（受限于较短边方向），边条只沿自身长度拉伸。
	const float ScaleX = W / TexW;
	const float ScaleY = H / TexH;
	float CornerScale = FMath::Min(ScaleX, ScaleY);
	CornerScale = FMath::Clamp(CornerScale, 0.02f, 1.0f);

	// 视觉像素上限：让宽屏大窗与窄高菜单保持一致的边框视觉厚度
	const float MaxMarginSrc = FMath::Max(FMath::Max(Margins.X, Margins.Z), FMath::Max(Margins.Y, Margins.W));
	if (MaxCornerPx > 0.0f && MaxMarginSrc > 0.0f)
	{
		CornerScale = FMath::Min(CornerScale, MaxCornerPx / MaxMarginSrc);
	}

	// 保护：四边边距合计不得超过 90%，否则小控件会退化成"只有四个角"
	if (Margins.X + Margins.Z > 0.0f)
	{
		CornerScale = FMath::Min(CornerScale, (0.9f * W) / (Margins.X + Margins.Z));
	}
	if (Margins.Y + Margins.W > 0.0f)
	{
		CornerScale = FMath::Min(CornerScale, (0.9f * H) / (Margins.Y + Margins.W));
	}

	const float UvL = Margins.X / TexW;
	const float UvT = Margins.Y / TexH;
	const float UvR = Margins.Z / TexW;
	const float UvB = Margins.W / TexH;

	const float L = Margins.X * CornerScale;
	const float R = Margins.Z * CornerScale;
	const float T = Margins.Y * CornerScale;
	const float B = Margins.W * CornerScale;

	const float DY[4] = { Y, Y + T, Y + H - B, Y + H };
	const float DH[3] = { T, H - T - B, B };
	const float DX[4] = { X, X + L, X + W - R, X + W };
	const float DW[3] = { L, W - L - R, R };
	const float U0[4] = { 0.0f, UvL, 1.0f - UvR, 1.0f };
	const float V0[4] = { 0.0f, UvT, 1.0f - UvB, 1.0f };

	for (int32 Row = 0; Row < 3; ++Row)
	{
		for (int32 Col = 0; Col < 3; ++Col)
		{
			const float TileW = DW[Col];
			const float TileH = DH[Row];
			if (TileW <= 0.0f || TileH <= 0.0f)
			{
				continue;
			}
			const float UU = U0[Col];
			const float VV = V0[Row];
			const float UL = U0[Col + 1] - U0[Col];
			const float VL = V0[Row + 1] - V0[Row];
			DrawTexture(Texture, DX[Col], DY[Row], TileW, TileH, UU, VV, UL, VL, Tint, BLEND_Translucent);
		}
	}
	return true;
}

bool ACWHUD::DrawUIKitIcon(FName AssetId, float X, float Y, float W, float H,
	const FLinearColor& Tint)
{
	UTexture2D* Texture = UIKitTexture(AssetId);
	if (!Texture || W <= 0.0f || H <= 0.0f)
	{
		return false;
	}
	const float TexW = static_cast<float>(FMath::Max(1, Texture->GetSizeX()));
	const float TexH = static_cast<float>(FMath::Max(1, Texture->GetSizeY()));
	const float SrcAspect = TexW / TexH;
	const float DstAspect = W / H;

	// 等比内接居中，避免纹章/头像被拉伸
	float DrawW = W;
	float DrawH = H;
	if (SrcAspect > DstAspect)
	{
		DrawH = W / SrcAspect;
	}
	else
	{
		DrawW = H * SrcAspect;
	}
	const float OffsetX = X + (W - DrawW) * 0.5f;
	const float OffsetY = Y + (H - DrawH) * 0.5f;

	// 像素对齐：避免半像素采样导致图标边缘发虚/闪烁（UI 图标为静态元素，可安全取整）
	DrawTexture(Texture, FMath::RoundToFloat(OffsetX), FMath::RoundToFloat(OffsetY),
		FMath::Max(1.0f, FMath::RoundToFloat(DrawW)), FMath::Max(1.0f, FMath::RoundToFloat(DrawH)),
		0.0f, 0.0f, 1.0f, 1.0f, Tint, BLEND_Translucent);
	return true;
}

bool ACWHUD::DrawUIKitIconSize(FName AssetId, float X, float Y, float Size,
	const FLinearColor& Tint)
{
	return DrawUIKitIcon(AssetId, X, Y, Size, Size, Tint);
}

bool ACWHUD::DrawUIKitBar(FName TrackId, FName FillId, float X, float Y, float W, float H,
	float Percent, const FLinearColor& FillTint)
{
	if (!HasUIKitTexture(TrackId) || !HasUIKitTexture(FillId))
	{
		return false;
	}

	// 1. 深色内腔底色（配合高清透明镂空 TrackFrame）
	const float InsetX = FMath::Clamp(H * 0.28f, 3.0f, 6.0f);
	const float InsetY = FMath::Clamp(H * 0.22f, 2.0f, 4.0f);
	const float InnerW = FMath::Max(2.0f, W - InsetX * 2.0f);
	const float InnerH = FMath::Max(2.0f, H - InsetY * 2.0f);
	DrawRect(FLinearColor(0.025f, 0.032f, 0.048f, 0.94f), X + InsetX, Y + InsetY, InnerW, InnerH);

	// 2. 新版透明渐变 FillSegment 在镂空 TrackFrame 下方按实际百分比绘制。
	const float ClampedPct = FMath::Clamp(Percent, 0.0f, 1.0f);
	if (ClampedPct > 0.0f)
	{
		const float FillW = FMath::Max(1.0f, InnerW * ClampedPct);
		if (!DrawUIKitBrush(FillId, X + InsetX, Y + InsetY, FillW, InnerH, FillTint,
				FMath::Min(10.0f, InnerH * 0.5f)))
		{
			DrawRect(FillTint, X + InsetX, Y + InsetY, FillW, InnerH);
		}
	}

	// 3. 顶层叠加镂空金框底槽，确保四边与端帽始终清晰锐利
	DrawUIKitBrush(TrackId, X, Y, W, H, FLinearColor::White, FMath::Min(14.0f, H * 0.9f));
	return true;
}

void ACWHUD::DrawUIKitTagPill(const FString& Label, const FLinearColor& TextColor,
	float RightX, float CenterY, float Height, float Scale, float MinWidth)
{
	if (Label.IsEmpty())
	{
		return;
	}
	float TextW = 0.0f;
	float TextH = 0.0f;
	GetTextSize(Label, TextW, TextH, nullptr, Scale);
	const float PillW = FMath::Max(MinWidth, TextW + 20.0f * Scale);
	const float PillX = RightX - PillW;
	const float PillY = CenterY - Height * 0.5f;
	const float MaxCornerPx = FMath::Min(10.0f, Height * 0.45f);

	if (!DrawUIKitBrush(TEXT("UI_Pill_Tag"), PillX, PillY, PillW, Height, FLinearColor::White, MaxCornerPx))
	{
		DrawRect(CWUITheme::ObsidianPanelBg, PillX, PillY, PillW, Height);
		DrawLine(PillX, PillY, PillX + PillW, PillY, CWUITheme::AntiqueBrass, 1.0f);
		DrawLine(PillX, PillY + Height, PillX + PillW, PillY + Height, CWUITheme::AntiqueBrass, 1.0f);
	}

	DrawTextCentered(Label, TextColor, PillX, PillY, PillW, Height, Scale, true);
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

void ACWHUD::AddFloatingDamage(float InDamage, bool bInCrit, const FVector& InWorldLoc)
{
	UCWHUDCompassRenderer::AddFloatingDamage(this, InDamage, bInCrit, InWorldLoc);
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
	if (!SpeakerActor || Message.IsEmpty())
	{
		return;
	}

	const float ClampedDuration = FMath::Clamp(Duration, 1.2f, 8.0f);
	for (FCWOverheadBark& Existing : ActiveOverheadBarks)
	{
		if (Existing.SpeakerActor.Get() == SpeakerActor)
		{
			Existing.SpeakerName = SpeakerName;
			Existing.Message = Message;
			Existing.AccentColor = AccentColor;
			Existing.RemainingTime = ClampedDuration;
			Existing.TotalDuration = ClampedDuration;
			return;
		}
	}

	static constexpr int32 MaxOverheadBarks = 6;
	if (ActiveOverheadBarks.Num() >= MaxOverheadBarks)
	{
		ActiveOverheadBarks.RemoveAt(0);
	}

	FCWOverheadBark Entry;
	Entry.SpeakerActor = SpeakerActor;
	Entry.SpeakerName = SpeakerName;
	Entry.Message = Message;
	Entry.AccentColor = AccentColor;
	Entry.RemainingTime = ClampedDuration;
	Entry.TotalDuration = ClampedDuration;
	ActiveOverheadBarks.Add(MoveTemp(Entry));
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
	// 任务图谱为只读模态：打开前先收起其它模态，避免输入与暂停状态互相污染
	CloseAllModalStates();
	bIsQuestLogActive = true;
	ApplyJournalPointerMode(this);
}

void ACWHUD::CloseQuestLog()
{
	bIsQuestLogActive = false;
	RestoreGameplayInputAfterJournal(this);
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
	// 商路地图与任务图谱同级：打开前先收起其它模态，避免输入与暂停状态互相污染
	CloseAllModalStates();
	bIsMapActive = true;
	ApplyJournalPointerMode(this);
}

void ACWHUD::CloseMap()
{
	bIsMapActive = false;
	RestoreGameplayInputAfterJournal(this);
}

void ACWHUD::OpenCharacterSheet()
{
	UCWHUDCharacterSheetOverlay::OpenCharacterSheet(this);
}

void ACWHUD::CloseCharacterSheet()
{
	UCWHUDCharacterSheetOverlay::CloseCharacterSheet(this);
}

void ACWHUD::OpenDocumentReader(const FText& InTitle, const FText& InBody)
{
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
	bIsCausalTelemetryVisible = bVisible;
	APlayerController* PC = GetOwningPlayerController();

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
