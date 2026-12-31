#include "UI/CWDialogueController.h"

#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWGameplayTypes.h"
#include "Core/CWHUD.h"
#include "Interaction/CWDialogueInteractionService.h"
#include "Dialogue/CWDialogueSession.h"
#include "Dialogue/CWDialogueTypes.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Interaction/CWInteractableActor.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldState.h"
#include "UI/CWDialogueWidget.h"
#include "UI/CWUIKitMap.h"
#include "UI/CWUITheme.h"

namespace
{
	bool IsStrongSentencePunctuation(TCHAR Ch)
	{
		return Ch == TEXT('。') || Ch == TEXT('！') || Ch == TEXT('？') || Ch == TEXT('…')
			|| Ch == TEXT('.') || Ch == TEXT('!') || Ch == TEXT('?');
	}

	bool IsSoftPausePunctuation(TCHAR Ch)
	{
		return Ch == TEXT('，') || Ch == TEXT('、') || Ch == TEXT('；') || Ch == TEXT('：')
			|| Ch == TEXT('—') || Ch == TEXT(',') || Ch == TEXT(';') || Ch == TEXT(':');
	}

	static TAutoConsoleVariable<float> CVarCWUITypewriterSpeed(
		TEXT("cw.UI.TypewriterSpeed"),
		1.0f,
		TEXT("Dialogue typewriter speed multiplier (0 = instant complete)."),
		ECVF_Default);

	float GetTypewriterSpeedMultiplier()
	{
		return FMath::Max(0.0f, CVarCWUITypewriterSpeed.GetValueOnGameThread());
	}

	struct FChoiceTheme
	{
		bool bShowAccent = false;
		FLinearColor AccentColor = CWUITheme::GoldTitle;
		FLinearColor ButtonBgTint = FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);
		FLinearColor HotkeyBgTint = FLinearColor(0.10f, 0.13f, 0.19f, 1.0f);
		FLinearColor HotkeyTextColor = CWUITheme::GoldTitle;
		FLinearColor BodyTextColor = FLinearColor(0.95f, 0.96f, 0.98f, 1.0f);
		FString TagLabel;
		FLinearColor TagBgColor = CWUITheme::ObsidianPanelBg;
		FLinearColor TagTextColor = FLinearColor(0.65f, 0.72f, 0.80f, 1.0f);
	};

	int32 EvaluateDialogueSkillScore(const UCWSpecialStatsComponent* Stats, FName StatOrSkillName)
	{
		if (!Stats || StatOrSkillName.IsNone())
		{
			return -1;
		}
		const FString S = StatOrSkillName.ToString();
		if (S.Equals(TEXT("Strength"), ESearchCase::IgnoreCase)) return Stats->Strength * 10;
		if (S.Equals(TEXT("Perception"), ESearchCase::IgnoreCase)) return Stats->Perception * 10;
		if (S.Equals(TEXT("Endurance"), ESearchCase::IgnoreCase)) return Stats->Endurance * 10;
		if (S.Equals(TEXT("Charisma"), ESearchCase::IgnoreCase)) return Stats->Charisma * 10;
		if (S.Equals(TEXT("Intelligence"), ESearchCase::IgnoreCase)) return Stats->Intelligence * 10;
		if (S.Equals(TEXT("Agility"), ESearchCase::IgnoreCase)) return Stats->Agility * 10;
		if (S.Equals(TEXT("Luck"), ESearchCase::IgnoreCase)) return Stats->Luck * 10;
		return Stats->GetDerivedSkill(StatOrSkillName);
	}

	FChoiceTheme ResolveChoiceTheme(
		const FCWDialogueChoice& Choice,
		bool bSceneMode,
		const FString& SceneCustomTag,
		bool bVisitedTopic,
		int32 Tier,
		int32 PlayerCoins,
		const UCWSpecialStatsComponent* PlayerStats,
		ACWHUD* HUD)
	{
		FChoiceTheme Theme;
		const bool bCanAfford = (Choice.EffectiveCoinCost <= 0) || (PlayerCoins >= Choice.EffectiveCoinCost);

		if (bSceneMode)
		{
			if (!SceneCustomTag.IsEmpty())
			{
				Theme.TagLabel = SceneCustomTag;
				const FString TagOpenContainer = UCWContentRegistrySubsystem::ResolveMetadataString(
					HUD, FName(TEXT("HUD.Dialogue.Tag.OpenContainer")), TEXT("Container"));
				const FString TagBurn = UCWContentRegistrySubsystem::ResolveMetadataString(
					HUD, FName(TEXT("HUD.Dialogue.Tag.Burn")), TEXT("DestroyEvidence"));
				if (SceneCustomTag == TagOpenContainer)
				{
					Theme.bShowAccent = true;
					Theme.AccentColor = FLinearColor(1.0f, 0.84f, 0.28f, 1.0f);
					Theme.ButtonBgTint = FLinearColor(1.08f, 1.02f, 0.88f, 1.0f);
					Theme.TagBgColor = FLinearColor(0.24f, 0.19f, 0.06f, 0.95f);
					Theme.TagTextColor = FLinearColor(1.0f, 0.88f, 0.36f, 1.0f);
				}
				else if (SceneCustomTag == TagBurn)
				{
					Theme.bShowAccent = true;
					Theme.AccentColor = FLinearColor(0.96f, 0.38f, 0.22f, 1.0f);
					Theme.ButtonBgTint = FLinearColor(1.12f, 0.88f, 0.84f, 1.0f);
					Theme.TagBgColor = FLinearColor(0.28f, 0.08f, 0.05f, 0.95f);
					Theme.TagTextColor = FLinearColor(1.0f, 0.54f, 0.34f, 1.0f);
				}
				else
				{
					Theme.bShowAccent = true;
					Theme.AccentColor = FLinearColor(0.32f, 0.88f, 0.96f, 1.0f);
					Theme.ButtonBgTint = FLinearColor(0.90f, 1.02f, 1.08f, 1.0f);
					Theme.TagBgColor = FLinearColor(0.06f, 0.19f, 0.24f, 0.95f);
					Theme.TagTextColor = FLinearColor(0.45f, 0.94f, 1.0f, 1.0f);
				}
			}
			return Theme;
		}

		if (Choice.ChoiceID == UCWDialogueSession::SubmenuEvidenceActionsID)
		{
			Theme.bShowAccent = true;
			Theme.AccentColor = FLinearColor(0.92f, 0.72f, 0.30f, 1.0f);
			Theme.ButtonBgTint = FLinearColor(1.06f, 1.01f, 0.90f, 1.0f);
			Theme.HotkeyBgTint = FLinearColor(0.22f, 0.17f, 0.06f, 1.0f);
			Theme.HotkeyTextColor = FLinearColor(1.0f, 0.84f, 0.38f, 1.0f);
			Theme.BodyTextColor = FLinearColor(0.98f, 0.93f, 0.80f, 1.0f);
			Theme.TagLabel = TEXT("更多行动");
			Theme.TagBgColor = FLinearColor(0.24f, 0.18f, 0.06f, 0.95f);
			Theme.TagTextColor = FLinearColor(1.0f, 0.84f, 0.38f, 1.0f);
			return Theme;
		}

		if (Choice.bIsSubmenuNavigation && Choice.ChoiceID.ToString().StartsWith(TEXT("Topic_")))
		{
			Theme.bShowAccent = true;
			Theme.AccentColor = FLinearColor(0.36f, 0.78f, 0.96f, 1.0f);
			Theme.ButtonBgTint = FLinearColor(0.92f, 0.98f, 1.08f, 1.0f);
			Theme.HotkeyBgTint = FLinearColor(0.08f, 0.18f, 0.26f, 1.0f);
			Theme.HotkeyTextColor = FLinearColor(0.56f, 0.88f, 1.0f, 1.0f);
			Theme.BodyTextColor = FLinearColor(0.94f, 0.97f, 1.0f, 1.0f);
			Theme.TagLabel = TEXT("话题");
			Theme.TagBgColor = FLinearColor(0.08f, 0.18f, 0.28f, 0.95f);
			Theme.TagTextColor = FLinearColor(0.56f, 0.88f, 1.0f, 1.0f);
			return Theme;
		}

		if (Choice.ChoiceID == UCWDialogueSession::SubmenuBackID)
		{
			Theme.ButtonBgTint = FLinearColor(0.86f, 0.90f, 0.96f, 0.92f);
			Theme.HotkeyBgTint = FLinearColor(0.08f, 0.11f, 0.16f, 0.92f);
			Theme.HotkeyTextColor = FLinearColor(0.70f, 0.78f, 0.88f, 1.0f);
			Theme.BodyTextColor = FLinearColor(0.78f, 0.84f, 0.92f, 1.0f);
			Theme.TagLabel = TEXT("返回");
			Theme.TagBgColor = FLinearColor(0.10f, 0.13f, 0.18f, 0.92f);
			Theme.TagTextColor = FLinearColor(0.72f, 0.80f, 0.90f, 1.0f);
			return Theme;
		}

		if (Choice.bIsExit)
		{
			Theme.ButtonBgTint = FLinearColor(0.84f, 0.86f, 0.90f, 0.88f);
			Theme.HotkeyBgTint = FLinearColor(0.08f, 0.10f, 0.14f, 0.90f);
			Theme.HotkeyTextColor = FLinearColor(0.65f, 0.70f, 0.78f, 1.0f);
			Theme.BodyTextColor = FLinearColor(0.72f, 0.76f, 0.84f, 1.0f);
			return Theme;
		}

		const FString ChoiceStr = Choice.ChoiceID.ToString();
		const bool bHasSkillCheck = !Choice.RequiredStatName.IsNone()
			&& (Choice.SkillCheckDC > 0 || Choice.RequiredMinStatValue > 0);
		const FString SkillCN = CWDialogueLocalization::ResolveSkillDisplayName(Choice.RequiredStatName);
		const int32 CheckTargetVal = (Choice.SkillCheckDC > 0)
			? Choice.SkillCheckDC
			: Choice.RequiredMinStatValue;

		if (bHasSkillCheck || Choice.Channel == ECWInteractionChannel::Channel2_AttributeCheck)
		{
			Theme.bShowAccent = true;
			Theme.AccentColor = FLinearColor(0.95f, 0.72f, 0.26f, 1.0f);
			Theme.ButtonBgTint = bCanAfford
				? FLinearColor(1.10f, 1.02f, 0.86f, 1.0f)
				: FLinearColor(0.96f, 0.82f, 0.82f, 0.92f);
			Theme.HotkeyBgTint = FLinearColor(0.24f, 0.18f, 0.06f, 1.0f);
			Theme.HotkeyTextColor = FLinearColor(1.0f, 0.84f, 0.36f, 1.0f);
			Theme.BodyTextColor = bCanAfford
				? FLinearColor(0.99f, 0.95f, 0.84f, 1.0f)
				: FLinearColor(0.72f, 0.66f, 0.66f, 0.92f);
			if (!bCanAfford)
			{
				Theme.TagLabel = FString::Printf(TEXT("银币不足 (%d)"), Choice.EffectiveCoinCost);
				Theme.TagBgColor = FLinearColor(0.30f, 0.08f, 0.08f, 0.95f);
				Theme.TagTextColor = FLinearColor(1.0f, 0.48f, 0.44f, 1.0f);
			}
			else if (!SkillCN.IsEmpty() && CheckTargetVal > 0)
			{
				const int32 CurScore = EvaluateDialogueSkillScore(PlayerStats, Choice.RequiredStatName);
				if (CurScore >= 0)
				{
					const bool bWillPass = (CurScore >= CheckTargetVal);
					Theme.TagLabel = FString::Printf(TEXT("%s %d/%d"), *SkillCN, CurScore, CheckTargetVal);
					Theme.TagBgColor = bWillPass
						? FLinearColor(0.08f, 0.24f, 0.14f, 0.95f)
						: FLinearColor(0.30f, 0.14f, 0.06f, 0.95f);
					Theme.TagTextColor = bWillPass
						? FLinearColor(0.46f, 0.96f, 0.62f, 1.0f)
						: FLinearColor(1.0f, 0.64f, 0.34f, 1.0f);
				}
				else
				{
					Theme.TagLabel = FString::Printf(TEXT("%s %d"), *SkillCN, CheckTargetVal);
					Theme.TagBgColor = FLinearColor(0.26f, 0.18f, 0.05f, 0.95f);
					Theme.TagTextColor = FLinearColor(1.0f, 0.82f, 0.34f, 1.0f);
				}
			}
			else
			{
				Theme.TagLabel = TEXT("直接行动");
				Theme.TagBgColor = FLinearColor(0.24f, 0.17f, 0.06f, 0.95f);
				Theme.TagTextColor = FLinearColor(0.96f, 0.78f, 0.32f, 1.0f);
			}
		}
		else if (ChoiceStr.StartsWith(TEXT("Hook_")))
		{
			Theme.bShowAccent = true;
			Theme.AccentColor = FLinearColor(0.24f, 0.90f, 0.78f, 1.0f);
			Theme.ButtonBgTint = FLinearColor(0.88f, 1.06f, 1.04f, 1.0f);
			Theme.HotkeyBgTint = FLinearColor(0.06f, 0.22f, 0.20f, 1.0f);
			Theme.HotkeyTextColor = FLinearColor(0.42f, 0.98f, 0.88f, 1.0f);
			Theme.BodyTextColor = FLinearColor(0.98f, 0.95f, 0.80f, 1.0f);
			Theme.TagLabel = TEXT("关键推进");
			Theme.TagBgColor = FLinearColor(0.05f, 0.22f, 0.20f, 0.95f);
			Theme.TagTextColor = FLinearColor(0.42f, 0.96f, 0.86f, 1.0f);
		}
		else if (ChoiceStr.StartsWith(TEXT("Dyn_DealTerms_")) || Choice.EffectiveCoinCost > 0)
		{
			Theme.bShowAccent = true;
			Theme.AccentColor = bCanAfford
				? FLinearColor(0.96f, 0.82f, 0.32f, 1.0f)
				: FLinearColor(0.90f, 0.34f, 0.30f, 1.0f);
			Theme.ButtonBgTint = bCanAfford
				? FLinearColor(1.08f, 1.04f, 0.88f, 1.0f)
				: FLinearColor(0.96f, 0.84f, 0.84f, 0.90f);
			Theme.HotkeyBgTint = FLinearColor(0.24f, 0.20f, 0.06f, 1.0f);
			Theme.BodyTextColor = bCanAfford
				? FLinearColor(0.98f, 0.94f, 0.80f, 1.0f)
				: FLinearColor(0.70f, 0.64f, 0.64f, 0.90f);
			Theme.TagLabel = (Choice.EffectiveCoinCost > 0)
				? (bCanAfford
					? FString::Printf(TEXT("交易 %d 银币"), Choice.EffectiveCoinCost)
					: FString::Printf(TEXT("银币不足 (%d)"), Choice.EffectiveCoinCost))
				: (Choice.ChoiceText.ToString().Contains(TEXT("接受回馈")) ? TEXT("接受回馈") : TEXT("达成交易"));
			Theme.TagBgColor = bCanAfford
				? FLinearColor(0.24f, 0.20f, 0.06f, 0.95f)
				: FLinearColor(0.30f, 0.08f, 0.08f, 0.95f);
			Theme.TagTextColor = bCanAfford
				? FLinearColor(1.0f, 0.88f, 0.38f, 1.0f)
				: FLinearColor(1.0f, 0.48f, 0.44f, 1.0f);
		}
		else if (ChoiceStr.StartsWith(TEXT("Dyn_Present_")))
		{
			Theme.bShowAccent = true;
			Theme.AccentColor = FLinearColor(0.32f, 0.86f, 0.56f, 1.0f);
			Theme.ButtonBgTint = FLinearColor(0.90f, 1.06f, 0.94f, 1.0f);
			Theme.HotkeyBgTint = FLinearColor(0.06f, 0.22f, 0.12f, 1.0f);
			Theme.HotkeyTextColor = FLinearColor(0.48f, 0.96f, 0.68f, 1.0f);
			Theme.TagLabel = TEXT("出示物证");
			Theme.TagBgColor = FLinearColor(0.06f, 0.22f, 0.12f, 0.95f);
			Theme.TagTextColor = FLinearColor(0.46f, 0.94f, 0.66f, 1.0f);
		}
		else if (ChoiceStr.StartsWith(TEXT("MicroRec_")))
		{
			Theme.bShowAccent = true;
			Theme.AccentColor = FLinearColor(0.96f, 0.56f, 0.24f, 1.0f);
			Theme.ButtonBgTint = FLinearColor(1.08f, 0.95f, 0.86f, 1.0f);
			Theme.HotkeyBgTint = FLinearColor(0.26f, 0.14f, 0.05f, 1.0f);
			Theme.HotkeyTextColor = FLinearColor(1.0f, 0.72f, 0.38f, 1.0f);
			Theme.TagLabel = TEXT("挽回");
			Theme.TagBgColor = FLinearColor(0.26f, 0.14f, 0.05f, 0.95f);
			Theme.TagTextColor = FLinearColor(1.0f, 0.74f, 0.40f, 1.0f);
		}
		else if (ChoiceStr.StartsWith(TEXT("MicroCommit_")))
		{
			Theme.bShowAccent = true;
			if (Choice.bConsumesPlayerItem)
			{
				Theme.AccentColor = FLinearColor(0.98f, 0.56f, 0.24f, 1.0f);
				Theme.ButtonBgTint = FLinearColor(1.06f, 0.94f, 0.86f, 1.0f);
				Theme.HotkeyBgTint = FLinearColor(0.28f, 0.13f, 0.05f, 1.0f);
				Theme.HotkeyTextColor = FLinearColor(1.0f, 0.72f, 0.36f, 1.0f);
				Theme.BodyTextColor = FLinearColor(0.99f, 0.95f, 0.86f, 1.0f);
				Theme.TagLabel = TEXT("交付·消耗");
				Theme.TagBgColor = FLinearColor(0.28f, 0.13f, 0.05f, 0.95f);
				Theme.TagTextColor = FLinearColor(1.0f, 0.68f, 0.36f, 1.0f);
			}
			else
			{
				Theme.AccentColor = FLinearColor(0.26f, 0.90f, 0.74f, 1.0f);
				Theme.ButtonBgTint = FLinearColor(0.90f, 1.05f, 1.00f, 1.0f);
				Theme.HotkeyBgTint = FLinearColor(0.06f, 0.22f, 0.18f, 1.0f);
				Theme.HotkeyTextColor = FLinearColor(0.46f, 0.98f, 0.84f, 1.0f);
				Theme.BodyTextColor = FLinearColor(0.98f, 0.96f, 0.86f, 1.0f);
				Theme.TagLabel = TEXT("拍板");
				Theme.TagBgColor = FLinearColor(0.06f, 0.22f, 0.18f, 0.95f);
				Theme.TagTextColor = FLinearColor(0.46f, 0.98f, 0.84f, 1.0f);
			}
		}
		else if (ChoiceStr.StartsWith(TEXT("MicroAsk_")))
		{
			Theme.bShowAccent = !bVisitedTopic;
			Theme.AccentColor = FLinearColor(0.42f, 0.74f, 0.96f, 1.0f);
			Theme.ButtonBgTint = bVisitedTopic
				? FLinearColor(0.84f, 0.86f, 0.90f, 0.88f)
				: FLinearColor(0.92f, 0.98f, 1.08f, 1.0f);
			Theme.BodyTextColor = bVisitedTopic
				? FLinearColor(0.56f, 0.62f, 0.72f, 0.95f)
				: FLinearColor(0.92f, 0.96f, 1.0f, 1.0f);
			Theme.TagLabel = bVisitedTopic ? TEXT("已问") : TEXT("打听");
			Theme.TagBgColor = bVisitedTopic
				? FLinearColor(0.10f, 0.12f, 0.16f, 0.90f)
				: FLinearColor(0.08f, 0.16f, 0.28f, 0.95f);
			Theme.TagTextColor = bVisitedTopic
				? FLinearColor(0.56f, 0.64f, 0.76f, 1.0f)
				: FLinearColor(0.56f, 0.82f, 1.0f, 1.0f);
		}
		else if (ChoiceStr.StartsWith(TEXT("Anchor_")))
		{
			Theme.bShowAccent = true;
			Theme.AccentColor = FLinearColor(0.38f, 0.68f, 0.96f, 1.0f);
			Theme.ButtonBgTint = FLinearColor(0.92f, 0.98f, 1.10f, 1.0f);
			Theme.HotkeyBgTint = FLinearColor(0.08f, 0.15f, 0.26f, 1.0f);
			Theme.HotkeyTextColor = FLinearColor(0.56f, 0.80f, 1.0f, 1.0f);
			Theme.BodyTextColor = FLinearColor(0.92f, 0.96f, 1.0f, 1.0f);
			Theme.TagLabel = TEXT("关键线索");
			Theme.TagBgColor = FLinearColor(0.08f, 0.16f, 0.28f, 0.95f);
			Theme.TagTextColor = FLinearColor(0.56f, 0.82f, 1.0f, 1.0f);
		}
		else if (ChoiceStr.StartsWith(TEXT("Dyn_Action_")))
		{
			Theme.bShowAccent = true;
			Theme.AccentColor = FLinearColor(0.92f, 0.70f, 0.30f, 1.0f);
			Theme.TagLabel = TEXT("直接行动");
			Theme.TagBgColor = FLinearColor(0.22f, 0.16f, 0.06f, 0.95f);
			Theme.TagTextColor = FLinearColor(0.96f, 0.78f, 0.36f, 1.0f);
		}
		else if (bVisitedTopic || Tier >= 2)
		{
			Theme.ButtonBgTint = FLinearColor(0.86f, 0.88f, 0.92f, 0.90f);
			Theme.HotkeyBgTint = FLinearColor(0.08f, 0.10f, 0.14f, 0.92f);
			Theme.HotkeyTextColor = FLinearColor(0.62f, 0.68f, 0.78f, 1.0f);
			Theme.BodyTextColor = bVisitedTopic
				? FLinearColor(0.58f, 0.64f, 0.74f, 0.95f)
				: FLinearColor(0.76f, 0.81f, 0.88f, 1.0f);
			if (bVisitedTopic)
			{
				Theme.TagLabel = TEXT("曾经谈过");
				Theme.TagBgColor = FLinearColor(0.10f, 0.12f, 0.16f, 0.90f);
				Theme.TagTextColor = FLinearColor(0.56f, 0.64f, 0.76f, 1.0f);
			}
		}

		return Theme;
	}

	FString FillTemplate(const FString& Template, const FString& Arg)
	{
		FString Out = Template;
		Out.ReplaceInline(TEXT("%d"), *Arg);
		Out.ReplaceInline(TEXT("%s"), *Arg);
		return Out;
	}
}

void UCWDialogueController::Initialize(UCWDialogueWidget* InView)
{
	if (View)
	{
		View->OnDialogueAction.RemoveDynamic(this, &UCWDialogueController::HandleViewAction);
	}

	View = InView;
	if (View)
	{
		View->OnDialogueAction.AddUniqueDynamic(this, &UCWDialogueController::HandleViewAction);
	}
}

void UCWDialogueController::Refresh(ACWHUD* InHUD, bool bOpen, float InUIScale)
{
	BoundHUD = InHUD;
	bLastOpen = bOpen;
	LastUIScale = InUIScale;
	ViewModel = FCWDialogueViewModel();
	if (!BoundHUD)
	{
		return;
	}

	const float DeltaSeconds = (BoundHUD->GetWorld()
		&& BoundHUD->GetWorld()->GetDeltaSeconds() > 0.0f)
		? BoundHUD->GetWorld()->GetDeltaSeconds()
		: 0.016f;
	BuildPresentationModel(BoundHUD, bOpen, InUIScale, DeltaSeconds, ViewModel);
	if (View)
	{
		View->ApplyViewModel(ViewModel);
	}
}

void UCWDialogueController::BuildPresentationModel(
	ACWHUD* HUD,
	bool bOpen,
	float UIScale,
	float DeltaSeconds,
	FCWDialogueViewModel& OutModel)
{
	OutModel.bVisible = bOpen;
	OutModel.UIScale = FMath::Clamp(UIScale, 0.5f, 2.5f);
	if (!HUD || !bOpen)
	{
		return;
	}

	const float SafeScale = OutModel.UIScale;
	ACWNPCCharacter* NPC = HUD->CurrentDialogueNPC;
	ACWInteractableActor* SceneTarget = HUD->CurrentDialogueInteractable;
	const bool bSceneMode = SceneTarget != nullptr;
	UCWDialogueSession* Session = NPC ? NPC->DialogueSession : nullptr;
	OutModel.bSceneMode = bSceneMode;

	FString BadgeChar = TEXT("民");
	FString DisplayTitle;
	FString SubtitleStr;
	FName CrestId = NAME_None;
	FName PortraitId = NAME_None;

	if (bSceneMode)
	{
		UWorld* World = HUD->GetWorld();
		ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
		const int32 RemItems = SceneTarget->GetRemainingContainerItemCount(GM ? GM->WorldState : nullptr);
		DisplayTitle = SceneTarget->DisplayName.IsEmpty()
			? SceneTarget->InteractableID.ToString()
			: SceneTarget->DisplayName.ToString();
		CrestId = CWUIKitMap::CrestForInteractable();

		if (SceneTarget->InteractableType == ECWInteractableType::Corpse)
		{
			BadgeChar = UCWContentRegistrySubsystem::ResolveMetadataString(
				HUD, FName(TEXT("HUD.Dialogue.Badge.Corpse")), TEXT("C"));
			SubtitleStr = RemItems > 0
				? FillTemplate(UCWContentRegistrySubsystem::ResolveMetadataString(
					HUD, FName(TEXT("HUD.Dialogue.Corpse.Remain")),
					TEXT("On-site inspection · %d item(s) to search")), FString::FromInt(RemItems))
				: UCWContentRegistrySubsystem::ResolveMetadataString(
					HUD, FName(TEXT("HUD.Dialogue.Corpse.Empty")), TEXT("On-site inspection · empty"));
		}
		else if (SceneTarget->InteractableType == ECWInteractableType::Fireplace)
		{
			BadgeChar = UCWContentRegistrySubsystem::ResolveMetadataString(
				HUD, FName(TEXT("HUD.Dialogue.Badge.Fireplace")), TEXT("F"));
			SubtitleStr = UCWContentRegistrySubsystem::ResolveMetadataString(
				HUD, FName(TEXT("HUD.Dialogue.FireplaceSubtitle")), TEXT("Facility · Evidence may be burned"));
		}
		else if (SceneTarget->IsDeskOrTableInteractable())
		{
			BadgeChar = UCWContentRegistrySubsystem::ResolveMetadataString(
				HUD, FName(TEXT("HUD.Dialogue.Badge.Desk")), TEXT("案"));
			if (!SceneTarget->IsContainerLikeType())
			{
				SubtitleStr = UCWContentRegistrySubsystem::ResolveMetadataString(
					HUD, FName(TEXT("HUD.Dialogue.Desk.NoContainer")), TEXT("桌案勘验  ·  可供查探"));
			}
			else
			{
				SubtitleStr = RemItems > 0
					? FillTemplate(UCWContentRegistrySubsystem::ResolveMetadataString(
						HUD, FName(TEXT("HUD.Dialogue.Desk.Remain")),
						TEXT("桌案查探  ·  可查收 %d 件物件")), FString::FromInt(RemItems))
					: UCWContentRegistrySubsystem::ResolveMetadataString(
						HUD, FName(TEXT("HUD.Dialogue.Desk.Empty")), TEXT("桌案查探  ·  已无遗留物件"));
			}
		}
		else
		{
			BadgeChar = UCWContentRegistrySubsystem::ResolveMetadataString(
				HUD, FName(TEXT("HUD.Dialogue.Badge.Container")), TEXT("B"));
			SubtitleStr = RemItems > 0
				? FillTemplate(UCWContentRegistrySubsystem::ResolveMetadataString(
					HUD, FName(TEXT("HUD.Dialogue.Container.Remain")),
					TEXT("Container search · %d item(s) inside")), FString::FromInt(RemItems))
				: UCWContentRegistrySubsystem::ResolveMetadataString(
					HUD, FName(TEXT("HUD.Dialogue.Container.Empty")), TEXT("Container search · empty"));
		}
	}
	else if (NPC)
	{
		FString FactionName = TEXT("平民");
		const FName FactionID = NPC->SpecialStats ? NPC->SpecialStats->RoleName : NAME_None;
		if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(HUD))
		{
			if (const FCWContentFactionSpec* FactionSpec = Registry->FindFactionSpec(FactionID))
			{
				if (!FactionSpec->DisplayName.IsEmpty())
				{
					FactionName = FactionSpec->DisplayName;
				}
			}
		}

		if (NPC->RoleTags.Contains(FName(TEXT("Role.Authority"))) || FactionID == FName(TEXT("Faction.Guard")))
		{
			BadgeChar = TEXT("执");
		}
		else if (NPC->RoleTags.Contains(FName(TEXT("Role.Clergy"))) || FactionID == FName(TEXT("Faction.Clergy")))
		{
			BadgeChar = TEXT("教");
		}
		else if (NPC->RoleTags.Contains(FName(TEXT("Role.Merchant"))) || FactionID == FName(TEXT("Faction.Merchant")))
		{
			BadgeChar = TEXT("商");
		}
		else if (NPC->RoleTags.Contains(FName(TEXT("Role.Outlaw"))) || FactionID == FName(TEXT("Faction.Outlaw")))
		{
			BadgeChar = TEXT("帮");
		}

		DisplayTitle = NPC->DisplayName.IsEmpty() ? NPC->NPCID.ToString() : NPC->DisplayName.ToString();
		FString EmotionStr = TEXT("神色平静");
		if (Session && Session->bHasActiveTopicResponse)
		{
			switch (Session->ActiveTopicEmotion)
			{
			case ECWEmotion::Rage: EmotionStr = TEXT("怒火中烧"); break;
			case ECWEmotion::Alert: EmotionStr = TEXT("严加戒备"); break;
			case ECWEmotion::Suspicious: EmotionStr = TEXT("心存疑虑"); break;
			case ECWEmotion::Panic: EmotionStr = TEXT("惊慌动摇"); break;
			case ECWEmotion::Greed: EmotionStr = TEXT("贪婪试探"); break;
			case ECWEmotion::Fearful: EmotionStr = TEXT("神情惶恐"); break;
			case ECWEmotion::Cooperative: EmotionStr = TEXT("愿意配合"); break;
			case ECWEmotion::Defensive: EmotionStr = TEXT("戒备推诿"); break;
			case ECWEmotion::Hostile: EmotionStr = TEXT("满怀敌意"); break;
			default: EmotionStr = TEXT("神色平静"); break;
			}
		}
		const bool bInSubmenu = (Session != nullptr) && Session->IsInSubmenu();
		OutModel.bInSubmenu = bInSubmenu;
		const FString TopMenuStr = Session ? Session->GetCurrentMenuID().ToString() : FString();
		const TCHAR* SubmenuLabel = TopMenuStr.StartsWith(TEXT("Recovery_"))
			? TEXT("挽回退路")
			: (TopMenuStr.StartsWith(TEXT("Topic_")) ? TEXT("话题详谈") : TEXT("物证与行动"));
		SubtitleStr = bInSubmenu
			? FString::Printf(TEXT("%s  ·  %s  ·  %s"), *FactionName, *EmotionStr, SubmenuLabel)
			: FString::Printf(TEXT("%s  ·  %s"), *FactionName, *EmotionStr);

		CrestId = CWUIKitMap::CrestForFaction(FactionID);
		if (CrestId == FName(TEXT("UI_Fac_Neutral")))
		{
			CrestId = CWUIKitMap::CrestForBadgeChar(BadgeChar);
		}
		PortraitId = CWUIKitMap::PortraitForNPC(NPC->NPCID);
	}
	else
	{
		DisplayTitle = TEXT("对话");
		SubtitleStr = TEXT("对方正打量着你");
	}

	OutModel.TitleText = FText::FromString(DisplayTitle);
	OutModel.SubtitleText = FText::FromString(SubtitleStr);
	OutModel.HeaderBadgeText = FText::FromString(BadgeChar);
	OutModel.PortraitAssetId = PortraitId;
	OutModel.CrestAssetId = CrestId;
	OutModel.bShowPortrait = !bSceneMode && NPC != nullptr && !PortraitId.IsNone();
	OutModel.bShowCrest = !CrestId.IsNone();
	OutModel.bShowFallbackBadge = true;
	OutModel.EmotionAssetId = (!bSceneMode && Session)
		? CWUIKitMap::EmotionIcon(Session->ActiveTopicEmotion)
		: NAME_None;
	OutModel.bShowEmotion = !bSceneMode && Session != nullptr;

	const TArray<FCWDialogueHistoryEntry>& ActiveHistory =
		(!bSceneMode && Session) ? Session->ConversationHistory : HUD->GetFallbackDialogueHistory();
	OutModel.HistoryCount = ActiveHistory.Num();
	OutModel.HistoryToggleText = FText::FromString(FString::Printf(TEXT("记录 (%d)"), ActiveHistory.Num()));
	OutModel.HistoryToggleColor = HUD->IsDialogueHistoryVisible() ? CWUITheme::GoldTitle : CWUITheme::TextPrimary;

	FLinearColor AccentBarCol = CWUITheme::GoldBorder;
	FLinearColor BodyCol = FLinearColor(0.95f, 0.96f, 0.98f);
	FString NarrativeCue;
	FString FullBody;
	if (bSceneMode)
	{
		NarrativeCue = HUD->SceneDialogueCueText;
		FullBody = HUD->SceneDialogueBodyText;
		AccentBarCol = (SceneTarget->InteractableType == ECWInteractableType::Fireplace)
			? FLinearColor(1.0f, 0.48f, 0.18f)
			: FLinearColor(0.92f, 0.76f, 0.30f);
	}
	else if (Session && !Session->bIsEnded)
	{
		FullBody = Session->GetCurrentDialogueFullText();
		const ECWEmotion CurEmotion = Session->ActiveTopicEmotion;
		if (CurEmotion == ECWEmotion::Panic || CurEmotion == ECWEmotion::Fearful)
		{
			AccentBarCol = FLinearColor(1.0f, 0.82f, 0.25f);
			BodyCol = FLinearColor(1.0f, 0.94f, 0.72f);
		}
		else if (CurEmotion == ECWEmotion::Rage || CurEmotion == ECWEmotion::Hostile)
		{
			AccentBarCol = FLinearColor(0.95f, 0.30f, 0.30f);
			BodyCol = FLinearColor(1.0f, 0.72f, 0.72f);
		}
		else if (CurEmotion == ECWEmotion::Cooperative)
		{
			AccentBarCol = FLinearColor(0.35f, 0.92f, 0.52f);
			BodyCol = FLinearColor(0.82f, 1.0f, 0.86f);
		}
	}
	else
	{
		FullBody = TEXT("对方正打量着你，等待你开口。");
	}

	const float TypewriterSpeedMul = GetTypewriterSpeedMultiplier();
	if (FullBody != HUD->GetDialogueTypewriterFullText())
	{
		HUD->SetDialogueTypewriterFullText(FullBody);
		HUD->SetDialogueTypewriterVisibleCount((TypewriterSpeedMul <= 0.01f) ? FullBody.Len() : 0);
		HUD->SetDialogueTypewriterLastTickTime(FPlatformTime::Seconds());
		HUD->SetDialogueTypewriterCharBudget(0.0f);
		HUD->SetDialogueTypewriterPauseTimer(0.0f);
		HUD->SetDialogueTypewriterComplete(FullBody.IsEmpty() || (TypewriterSpeedMul <= 0.01f));
	}
	else if (!HUD->IsDialogueTypewriterComplete())
	{
		if (TypewriterSpeedMul <= 0.01f)
		{
			HUD->SkipDialogueTypewriter();
		}
		else
		{
			const float SafeDt = FMath::Clamp(DeltaSeconds, 0.0f, 0.1f);
			if (HUD->GetDialogueTypewriterPauseTimer() > 0.0f)
			{
				HUD->SetDialogueTypewriterPauseTimer(FMath::Max(0.0f, HUD->GetDialogueTypewriterPauseTimer() - SafeDt));
			}
			else
			{
				const TCHAR NextCh = FullBody.IsValidIndex(HUD->GetDialogueTypewriterVisibleCount())
					? FullBody[HUD->GetDialogueTypewriterVisibleCount()]
					: TEXT(' ');
				const float BaseRate = (NextCh <= 0x007F) ? 58.0f : 34.0f;
				HUD->SetDialogueTypewriterCharBudget(HUD->GetDialogueTypewriterCharBudget() + SafeDt * BaseRate * TypewriterSpeedMul);
				const float PauseScale = 1.0f / FMath::Max(0.75f, TypewriterSpeedMul);

				while (HUD->GetDialogueTypewriterCharBudget() >= 1.0f &&
					HUD->GetDialogueTypewriterVisibleCount() < FullBody.Len())
				{
					const TCHAR RevealedCh = FullBody[HUD->GetDialogueTypewriterVisibleCount()];
					HUD->SetDialogueTypewriterVisibleCount(HUD->GetDialogueTypewriterVisibleCount() + 1);
					HUD->SetDialogueTypewriterCharBudget(HUD->GetDialogueTypewriterCharBudget() - 1.0f);

					const TCHAR PeekNext = FullBody.IsValidIndex(HUD->GetDialogueTypewriterVisibleCount())
						? FullBody[HUD->GetDialogueTypewriterVisibleCount()]
						: 0;
					if (RevealedCh == TEXT('\n'))
					{
						HUD->SetDialogueTypewriterPauseTimer(0.20f * PauseScale);
						break;
					}
					if (IsStrongSentencePunctuation(RevealedCh)
						&& !IsStrongSentencePunctuation(PeekNext))
					{
						HUD->SetDialogueTypewriterPauseTimer(0.16f * PauseScale);
						break;
					}
					if (IsSoftPausePunctuation(RevealedCh))
					{
						HUD->SetDialogueTypewriterPauseTimer(0.08f * PauseScale);
						break;
					}
				}

				if (HUD->GetDialogueTypewriterVisibleCount() >= FullBody.Len())
				{
					HUD->SetDialogueTypewriterComplete(true);
				}
			}
		}
	}

	const FString RenderedBody = HUD->IsDialogueTypewriterComplete()
		? FullBody
		: FullBody.Left(HUD->GetDialogueTypewriterVisibleCount());
	OutModel.bTypewriterComplete = HUD->IsDialogueTypewriterComplete();
	OutModel.AccentBarColor = AccentBarCol;
	OutModel.BodyTextColor = BodyCol;
	OutModel.CueText = FText::FromString(NarrativeCue);
	OutModel.bShowCue = !NarrativeCue.IsEmpty();
	OutModel.BodyText = FText::FromString(RenderedBody);
	OutModel.bShowSkipHint = !HUD->IsDialogueHistoryVisible() && !HUD->IsDialogueTypewriterComplete();
	OutModel.bHistoryOpen = HUD->IsDialogueHistoryVisible();

	TArray<FCWDialogueChoice> Choices;
	TArray<FString> CustomTags;
	TArray<int32> ChoiceTiers;
	TArray<bool> VisitedFlags;
	if (bSceneMode)
	{
		UCWDialogueInteractionService::RefreshSceneDialogueOptions(HUD);
		for (int32 i = 0; i < HUD->SceneDialogueActionLabels.Num(); ++i)
		{
			FCWDialogueChoice SceneChoice;
			SceneChoice.ChoiceID = HUD->SceneDialogueActionIDs.IsValidIndex(i)
				? HUD->SceneDialogueActionIDs[i]
				: NAME_None;
			SceneChoice.ChoiceText = FText::FromString(HUD->SceneDialogueActionLabels[i]);
			Choices.Add(SceneChoice);
			CustomTags.Add(HUD->SceneDialogueActionTags.IsValidIndex(i)
				? HUD->SceneDialogueActionTags[i]
				: FString());
			ChoiceTiers.Add(0);
			VisitedFlags.Add(false);
		}
	}
	else if (Session && !Session->bIsEnded)
	{
		TArray<int32> UnusedIndices;
		UCWDialogueInteractionService::GetOrderedExecutableChoices(
			Session, Choices, UnusedIndices, ChoiceTiers, VisitedFlags);
	}

	if (Choices.Num() == 0)
	{
		FCWDialogueChoice ExitChoice;
		ExitChoice.ChoiceText = FText::FromString(TEXT("转身离开"));
		ExitChoice.bIsExit = true;
		Choices.Add(ExitChoice);
		CustomTags.Add(FString());
		ChoiceTiers.Add(5);
		VisitedFlags.Add(false);
	}

	const int32 TotalChoices = Choices.Num();
	const int32 WidgetSlotCap = (View && View->GetChoiceSlotCount() > 0)
		? View->GetChoiceSlotCount()
		: UCWDialogueWidget::MaxChoiceSlots;
	const int32 MaxVisible = FMath::Clamp(HUD->MaxVisibleDialogueChoices, 1, WidgetSlotCap);
	const int32 MaxScrollOffset = FMath::Max(0, TotalChoices - MaxVisible);
	HUD->DialogueScrollOffset = FMath::Clamp(HUD->DialogueScrollOffset, 0, MaxScrollOffset);
	const bool bNeedScrollBar = TotalChoices > MaxVisible;
	const int32 VisibleCount = FMath::Min(TotalChoices - HUD->DialogueScrollOffset, MaxVisible);

	int32 PlayerCoins = 0;
	const UCWSpecialStatsComponent* PlayerStats = nullptr;
	if (UWorld* World = HUD->GetWorld())
	{
		if (const ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			if (GM->WorldState)
			{
				PlayerCoins = GM->WorldState->GetItemCount(
					FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")));
			}
		}
		if (const APlayerController* PC = World->GetFirstPlayerController())
		{
			if (const APawn* PlayerPawn = PC->GetPawn())
			{
				PlayerStats = PlayerPawn->FindComponentByClass<UCWSpecialStatsComponent>();
			}
		}
	}

	const bool bChoicesReady = !HUD->IsDialogueHistoryVisible() && HUD->IsDialogueTypewriterComplete();
	OutModel.bShowChoices = bChoicesReady;
	OutModel.ChoiceCount = TotalChoices;
	OutModel.VisibleChoiceCount = bChoicesReady ? VisibleCount : 0;
	OutModel.Choices.SetNum(MaxVisible);
	for (int32 SlotIndex = 0; SlotIndex < OutModel.Choices.Num(); ++SlotIndex)
	{
		FCWDialogueChoiceViewModel& ChoiceModel = OutModel.Choices[SlotIndex];
		ChoiceModel.SlotIndex = SlotIndex;
		ChoiceModel.UIScale = SafeScale;
		const int32 ChoiceIndex = HUD->DialogueScrollOffset + SlotIndex;
		ChoiceModel.bVisible = bChoicesReady
			&& SlotIndex < VisibleCount
			&& Choices.IsValidIndex(ChoiceIndex);
		if (!ChoiceModel.bVisible)
		{
			continue;
		}

		const FCWDialogueChoice& Choice = Choices[ChoiceIndex];
		const bool bVisitedTopic = VisitedFlags.IsValidIndex(ChoiceIndex) && VisitedFlags[ChoiceIndex];
		const int32 Tier = ChoiceTiers.IsValidIndex(ChoiceIndex) ? ChoiceTiers[ChoiceIndex] : 1;
		const FString SceneTag = (bSceneMode && CustomTags.IsValidIndex(ChoiceIndex))
			? CustomTags[ChoiceIndex]
			: FString();
		FString DisabledReason;
		const bool bEnabled = bSceneMode || !Session || Session->CanChooseOption(Choice, DisabledReason);
		FChoiceTheme Theme = ResolveChoiceTheme(
			Choice, bSceneMode, SceneTag, bVisitedTopic, Tier, PlayerCoins, PlayerStats, HUD);
		if (!bEnabled)
		{
			Theme.ButtonBgTint = FLinearColor(0.76f, 0.72f, 0.72f, 0.78f);
			Theme.BodyTextColor = FLinearColor(0.56f, 0.54f, 0.54f, 0.90f);
			Theme.HotkeyTextColor = FLinearColor(0.50f, 0.50f, 0.52f, 0.90f);
			if (Theme.TagLabel.IsEmpty() && !DisabledReason.IsEmpty())
			{
				Theme.TagLabel = DisabledReason;
				Theme.TagBgColor = FLinearColor(0.28f, 0.09f, 0.09f, 0.92f);
				Theme.TagTextColor = FLinearColor(0.96f, 0.52f, 0.48f, 1.0f);
			}
		}

		ChoiceModel.bEnabled = bEnabled;
		ChoiceModel.bIsVisited = bVisitedTopic;
		ChoiceModel.bIsSubmenuNavigation = Choice.bIsSubmenuNavigation;
		ChoiceModel.ChoiceText = Choice.ChoiceText;
		ChoiceModel.BodyTextColor = Theme.BodyTextColor;
		ChoiceModel.ButtonTint = Theme.ButtonBgTint;
		ChoiceModel.bShowAccent = Theme.bShowAccent;
		ChoiceModel.AccentColor = Theme.AccentColor;
		ChoiceModel.HotkeyBackgroundTint = Theme.HotkeyBgTint;
		ChoiceModel.HotkeyTextColor = Theme.HotkeyTextColor;
		ChoiceModel.TagText = FText::FromString(Theme.TagLabel);
		ChoiceModel.TagBackgroundColor = Theme.TagBgColor;
		ChoiceModel.TagTextColor = Theme.TagTextColor;
	}

	OutModel.bShowScrollControls = bNeedScrollBar && bChoicesReady;
	OutModel.bCanScrollUp = HUD->DialogueScrollOffset > 0;
	OutModel.bCanScrollDown = HUD->DialogueScrollOffset < MaxScrollOffset;
	if (OutModel.bShowScrollControls)
	{
		OutModel.ScrollHintText = FText::FromString(FString::Printf(
			TEXT("滚轮 / ▲▼ 查看更多 (%d/%d)"),
			HUD->DialogueScrollOffset + 1,
			MaxScrollOffset + 1));
	}

	OutModel.bShowHistoryPanel = HUD->IsDialogueHistoryVisible();
	OutModel.HistoryRows.SetNum(6);
	if (HUD->IsDialogueHistoryVisible())
	{
		const int32 MaxHistShow = OutModel.HistoryRows.Num();
		const int32 MaxHistOffset = FMath::Max(0, ActiveHistory.Num() - MaxHistShow);
		HUD->SetDialogueHistoryScrollOffset(FMath::Clamp(
			HUD->GetDialogueHistoryScrollOffset(), 0, MaxHistOffset));
		OutModel.bCanHistoryScrollUp = HUD->GetDialogueHistoryScrollOffset() > 0;
		OutModel.bCanHistoryScrollDown = HUD->GetDialogueHistoryScrollOffset() < MaxHistOffset;
		OutModel.bShowHistoryEmpty = ActiveHistory.Num() == 0;
		OutModel.HistoryEmptyText = FText::FromString(TEXT("尚无对话记录。"));
		for (int32 RowIndex = 0; RowIndex < OutModel.HistoryRows.Num(); ++RowIndex)
		{
			FCWDialogueHistoryRowViewModel& Row = OutModel.HistoryRows[RowIndex];
			const int32 EntryIndex = HUD->GetDialogueHistoryScrollOffset() + RowIndex;
			Row.UIScale = SafeScale;
			if (!ActiveHistory.IsValidIndex(EntryIndex))
			{
				continue;
			}
			const FCWDialogueHistoryEntry& Entry = ActiveHistory[EntryIndex];
			Row.bVisible = true;
			Row.Text = FText::FromString(FString::Printf(
				TEXT("[%s] %s"), *Entry.SpeakerName, *Entry.LineText));
			Row.SpeakerText = FText::FromString(FString::Printf(
				TEXT("[%s]"), *Entry.SpeakerName));
			Row.LineText = FText::FromString(Entry.LineText);
			Row.TextColor = Entry.bIsPlayerLine
				? FLinearColor(0.96f, 0.93f, 0.84f)
				: FLinearColor(0.88f, 0.91f, 0.96f);
			Row.SpeakerColor = Entry.bIsPlayerLine
				? FLinearColor(0.98f, 0.84f, 0.38f)
				: FLinearColor(0.55f, 0.85f, 0.98f);
		}
	}

	OutModel.Speaker = DisplayTitle;
	OutModel.Subtitle = SubtitleStr;
	OutModel.BodyPreview = FullBody.Left(120);
}

void UCWDialogueController::HandleViewAction(ECWDialogueAction Action, int32 Value)
{
	DispatchAction(Action, Value);
}

void UCWDialogueController::RequestAction(ECWDialogueAction Action, int32 Value)
{
	DispatchAction(Action, Value);
}

void UCWDialogueController::DispatchAction(ECWDialogueAction Action, int32 Value)
{
	if (!BoundHUD)
	{
		return;
	}

	bool bStillOpen = bLastOpen;
	switch (Action)
	{
	case ECWDialogueAction::Close:
		bStillOpen = false;
		BoundHUD->CloseDialogue();
		break;
	case ECWDialogueAction::ToggleHistory:
		BoundHUD->SetDialogueHistoryVisible(!BoundHUD->IsDialogueHistoryVisible());
		BoundHUD->SetDialogueHistoryScrollOffset(0);
		break;
	case ECWDialogueAction::SkipTypewriter:
		if (!BoundHUD->IsDialogueTypewriterComplete())
		{
			BoundHUD->SkipDialogueTypewriter();
		}
		break;
	case ECWDialogueAction::ScrollUp:
		BoundHUD->ScrollDialogueOptions(-1);
		break;
	case ECWDialogueAction::ScrollDown:
		BoundHUD->ScrollDialogueOptions(1);
		break;
	case ECWDialogueAction::HistoryUp:
		BoundHUD->SetDialogueHistoryScrollOffset(FMath::Max(0, BoundHUD->GetDialogueHistoryScrollOffset() - 1));
		break;
	case ECWDialogueAction::HistoryDown:
		BoundHUD->SetDialogueHistoryScrollOffset(BoundHUD->GetDialogueHistoryScrollOffset() + 1);
		break;
	case ECWDialogueAction::SelectChoice:
		if (!BoundHUD->IsDialogueTypewriterComplete())
		{
			break;
		}
		BoundHUD->ExecuteChannelOption(Value + 1);
		break;
	default:
		break;
	}

	Refresh(BoundHUD, bStillOpen, LastUIScale);
}
