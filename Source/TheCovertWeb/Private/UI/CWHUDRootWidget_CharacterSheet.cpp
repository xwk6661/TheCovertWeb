// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWHUDRootWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Texture2D.h"
#include "UI/CWUITheme.h"
#include "UI/CWHUDCharacterSheetController.h"
#include "Core/CWProjectSettings.h"
#include "UI/CWCharacterSheetViewModel.h"
#include "UI/CWCharacterSheetPanelWidget.h"
#include "UI/CWHUDRootWidgetInternal.h"

using namespace CWHUDRootWidgetInternal;
void UCWHUDRootWidget::BuildCharacterSheet()
{
	UCWCharacterSheetPanelWidget* SheetWidget = nullptr;
	if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
	{
		if (const TSubclassOf<UCWCharacterSheetPanelWidget> SheetClass = Settings->ResolveCharacterSheetWidgetClass())
		{
			SheetWidget = CreateWidget<UCWCharacterSheetPanelWidget>(this, SheetClass);
		}
	}
	if (SheetWidget)
	{
		SheetWidget->OnCharacterSheetAction.AddUniqueDynamic(this, &UCWHUDRootWidget::HandleCharacterSheetPanelAction);
		SheetWidget->SetVisibility(ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* SheetSlot = ModalLayer ? ModalLayer->AddChildToCanvas(SheetWidget) : nullptr)
		{
			SheetSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
			SheetSlot->SetAlignment(FVector2D(0.0f, 0.0f));
			SheetSlot->SetOffsets(FMargin(0.0f));
			CustomCharacterSheetWidget = SheetWidget;
			return;
		}
	}

	auto AddFill = [this](UCanvasPanel* Parent, UWidget* Child)
	{
		if (!Parent || !Child)
		{
			return;
		}
		if (UCanvasPanelSlot* FillSlot = Parent->AddChildToCanvas(Child))
		{
			FillSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
			FillSlot->SetAlignment(FVector2D(0.0f, 0.0f));
			FillSlot->SetOffsets(FMargin(0.0f));
		}
	};

	auto CenterButtonText = [](UButton* Button, UTextBlock* Text)
	{
		if (!Button || !Text)
		{
			return;
		}
		Text->SetJustification(ETextJustify::Center);
		Button->SetContent(Text);
		if (UButtonSlot* ButtonSlot = Cast<UButtonSlot>(Text->Slot))
		{
			ButtonSlot->SetPadding(FMargin(0.0f));
			ButtonSlot->SetHorizontalAlignment(HAlign_Center);
			ButtonSlot->SetVerticalAlignment(VAlign_Center);
		}
	};

	CharacterSheetScrim = MakeImage(TEXT("CharacterSheetScrim"), CWUITheme::ScreenScrim);
	CharacterSheetScrim->SetVisibility(ESlateVisibility::Collapsed);
	AddFill(ModalLayer, CharacterSheetScrim);

	CharacterSheetPanel = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(),
		TEXT("CharacterSheetPanel"));
	CharacterSheetPanel->SetVisibility(ESlateVisibility::Collapsed);
	AddToPanel(ModalLayer, CharacterSheetPanel, FAnchors(0.5f, 0.5f, 0.5f, 0.5f),
		FVector2D(0.5f, 0.5f), FVector2D::ZeroVector, FVector2D(1040.0f, 610.0f));

	CharacterSheetPanelBg = MakeImage(TEXT("CharacterSheetPanelBg"), CWUITheme::FallbackPanelBg);
	AddFill(CharacterSheetPanel, CharacterSheetPanelBg);

	CharacterSheetHeaderBg = MakeImage(TEXT("CharacterSheetHeaderBg"), CWUITheme::FallbackCardBg);
	AddToPanel(CharacterSheetPanel, CharacterSheetHeaderBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(56.0f, 28.0f), FVector2D(928.0f, 48.0f));

	CharacterSheetActiveTabBg = MakeImage(TEXT("CharacterSheetActiveTabBg"),
		FLinearColor(0.56f, 0.42f, 0.14f, 0.96f));
	AddToPanel(CharacterSheetPanel, CharacterSheetActiveTabBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(150.0f, 28.0f));

	CharacterSheetActiveTabText = MakeText(TEXT("CharacterSheetActiveTabText"), 12, CWUITheme::TextPrimary);
	CharacterSheetActiveTabText->SetText(FText::FromString(TEXT("角色档案 [K]")));
	CharacterSheetActiveTabText->SetJustification(ETextJustify::Center);
	AddToPanel(CharacterSheetPanel, CharacterSheetActiveTabText, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(150.0f, 28.0f));

	CharacterSheetInventoryTabButton = MakeButton(TEXT("CharacterSheetInventoryTabButton"),
		TEXT("UI_Tab_NavInactive"), TEXT("UI_Tab_NavActive"),
		CWUITheme::FallbackCardBg, CWUITheme::FallbackCardHover, true);
	CharacterSheetInventoryTabButton->OnClicked.AddDynamic(this,
		&UCWHUDRootWidget::HandleCharacterSheetInventoryTabClicked);
	AddToPanel(CharacterSheetPanel, CharacterSheetInventoryTabButton, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(150.0f, 28.0f));
	CharacterSheetInventoryTabText = MakeText(TEXT("CharacterSheetInventoryTabText"), 12,
		CWUITheme::TextSecondary);
	CharacterSheetInventoryTabText->SetText(FText::FromString(TEXT("随身行囊 [I]")));
	CenterButtonText(CharacterSheetInventoryTabButton, CharacterSheetInventoryTabText);

	CharacterSheetCloseButton = MakeButton(TEXT("CharacterSheetCloseButton"),
		TEXT("UI_Btn_DangerNormal"), TEXT("UI_Btn_DangerHover"),
		CWUITheme::FallbackCardBg, FLinearColor(0.75f, 0.18f, 0.18f, 0.95f), true);
	CharacterSheetCloseButton->OnClicked.AddDynamic(this, &UCWHUDRootWidget::HandleCharacterSheetCloseClicked);
	AddToPanel(CharacterSheetPanel, CharacterSheetCloseButton, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(112.0f, 28.0f));
	CharacterSheetCloseButtonText = MakeText(TEXT("CharacterSheetCloseButtonText"), 11, CWUITheme::TextPrimary);
	CharacterSheetCloseButtonText->SetText(FText::FromString(TEXT("✕ 关闭 [Esc]")));
	CenterButtonText(CharacterSheetCloseButton, CharacterSheetCloseButtonText);

	CharacterSheetLevelText = MakeText(TEXT("CharacterSheetLevelText"), 12, CWUITheme::GoldTitle);
	CharacterSheetLevelText->SetJustification(ETextJustify::Center);
	AddToPanel(CharacterSheetPanel, CharacterSheetLevelText, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(400.0f, 20.0f));
	CharacterSheetXpTrack = MakeImage(TEXT("CharacterSheetXpTrack"), CWUITheme::FallbackSubBg);
	AddToPanel(CharacterSheetPanel, CharacterSheetXpTrack, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(300.0f, 3.0f));
	CharacterSheetXpFill = MakeImage(TEXT("CharacterSheetXpFill"), CWUITheme::AntiqueBrass);
	AddToPanel(CharacterSheetPanel, CharacterSheetXpFill, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(120.0f, 3.0f));

	CharacterSheetLeftPanelBg = MakeImage(TEXT("CharacterSheetLeftPanelBg"), CWUITheme::FallbackSubBg);
	AddToPanel(CharacterSheetPanel, CharacterSheetLeftPanelBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(272.0f, 420.0f));
	CharacterSheetCrestBg = MakeImage(TEXT("CharacterSheetCrestBg"), CWUITheme::FallbackCardBg);
	AddToPanel(CharacterSheetPanel, CharacterSheetCrestBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(244.0f, 114.0f));
	CharacterSheetPortrait = MakeImage(TEXT("CharacterSheetPortrait"), FLinearColor(0.18f, 0.24f, 0.34f, 0.95f));
	AddToPanel(CharacterSheetPanel, CharacterSheetPortrait, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(68.0f, 68.0f));
	CharacterSheetPortraitFrame = MakeImage(TEXT("CharacterSheetPortraitFrame"), CWUITheme::GoldTitle);
	AddToPanel(CharacterSheetPanel, CharacterSheetPortraitFrame, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(76.0f, 76.0f));
	CharacterSheetFactionIcon = MakeImage(TEXT("CharacterSheetFactionIcon"), FLinearColor::White);
	AddToPanel(CharacterSheetPanel, CharacterSheetFactionIcon, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(22.0f, 22.0f));
	CharacterSheetNameText = MakeText(TEXT("CharacterSheetNameText"), 15, CWUITheme::GoldTitle);
	CharacterSheetNameText->SetClipping(EWidgetClipping::ClipToBounds);
	CharacterSheetNameText->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
	AddToPanel(CharacterSheetPanel, CharacterSheetNameText, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(130.0f, 22.0f));
	CharacterSheetClassText = MakeText(TEXT("CharacterSheetClassText"), 10, CWUITheme::TextSecondary);
	AddToPanel(CharacterSheetPanel, CharacterSheetClassText, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(140.0f, 18.0f));
	CharacterSheetCoinsText = MakeText(TEXT("CharacterSheetCoinsText"), 10, CWUITheme::GoldTitle);
	AddToPanel(CharacterSheetPanel, CharacterSheetCoinsText, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(140.0f, 18.0f));

	CharacterSheetVitalIcons.Reserve(3);
	CharacterSheetVitalLabels.Reserve(3);
	CharacterSheetVitalValues.Reserve(3);
	CharacterSheetVitalTracks.Reserve(3);
	CharacterSheetVitalFills.Reserve(3);
	for (int32 VitalIndex = 0; VitalIndex < 3; ++VitalIndex)
	{
		UImage* Icon = MakeImage(*FString::Printf(TEXT("CharacterSheetVitalIcon_%d"), VitalIndex),
			CWUITheme::TextPrimary);
		AddToPanel(CharacterSheetPanel, Icon, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(15.0f, 15.0f));
		UTextBlock* Label = MakeText(*FString::Printf(TEXT("CharacterSheetVitalLabel_%d"), VitalIndex),
			10, CWUITheme::TextPrimary);
		AddToPanel(CharacterSheetPanel, Label, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(160.0f, 16.0f));
		UTextBlock* Value = MakeText(*FString::Printf(TEXT("CharacterSheetVitalValue_%d"), VitalIndex),
			10, CWUITheme::TextPrimary);
		Value->SetJustification(ETextJustify::Right);
		AddToPanel(CharacterSheetPanel, Value, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(120.0f, 16.0f));
		UImage* Track = MakeImage(*FString::Printf(TEXT("CharacterSheetVitalTrack_%d"), VitalIndex),
			CWUITheme::FallbackSubBg);
		AddToPanel(CharacterSheetPanel, Track, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(220.0f, 12.0f));
		UImage* Fill = MakeImage(*FString::Printf(TEXT("CharacterSheetVitalFill_%d"), VitalIndex),
			CWUITheme::VitalHP);
		AddToPanel(CharacterSheetPanel, Fill, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(220.0f, 12.0f));
		CharacterSheetVitalIcons.Add(Icon);
		CharacterSheetVitalLabels.Add(Label);
		CharacterSheetVitalValues.Add(Value);
		CharacterSheetVitalTracks.Add(Track);
		CharacterSheetVitalFills.Add(Fill);
	}

	CharacterSheetCombatTitle = MakeText(TEXT("CharacterSheetCombatTitle"), 11, CWUITheme::GoldTitle);
	CharacterSheetCombatTitle->SetText(FText::FromString(TEXT("◆ 战斗与防御衍生评估")));
	AddToPanel(CharacterSheetPanel, CharacterSheetCombatTitle, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(220.0f, 18.0f));
	CharacterSheetCombatLines.Reserve(3);
	for (int32 LineIndex = 0; LineIndex < 3; ++LineIndex)
	{
		UTextBlock* Line = MakeText(*FString::Printf(TEXT("CharacterSheetCombatLine_%d"), LineIndex),
			9, CWUITheme::TextPrimary);
		Line->SetClipping(EWidgetClipping::ClipToBounds);
		Line->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		AddToPanel(CharacterSheetPanel, Line, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(230.0f, 16.0f));
		CharacterSheetCombatLines.Add(Line);
	}

	CharacterSheetReputationBg = MakeImage(TEXT("CharacterSheetReputationBg"),
		FLinearColor(0.05f, 0.11f, 0.14f, 0.90f));
	AddToPanel(CharacterSheetPanel, CharacterSheetReputationBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(220.0f, 66.0f));
	CharacterSheetReputationTitle = MakeText(TEXT("CharacterSheetReputationTitle"), 10, CWUITheme::MutedTeal);
	CharacterSheetReputationTitle->SetClipping(EWidgetClipping::ClipToBounds);
	CharacterSheetReputationTitle->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
	AddToPanel(CharacterSheetPanel, CharacterSheetReputationTitle, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(210.0f, 18.0f));
	CharacterSheetReputationBody = MakeText(TEXT("CharacterSheetReputationBody"), 9, CWUITheme::TextPrimary);
	CharacterSheetReputationBody->SetAutoWrapText(true);
	CharacterSheetReputationBody->SetClipping(EWidgetClipping::ClipToBounds);
	AddToPanel(CharacterSheetPanel, CharacterSheetReputationBody, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(210.0f, 34.0f));

	CharacterSheetMiddlePanelBg = MakeImage(TEXT("CharacterSheetMiddlePanelBg"), CWUITheme::FallbackSubBg);
	AddToPanel(CharacterSheetPanel, CharacterSheetMiddlePanelBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(378.0f, 420.0f));
	CharacterSheetMiddleTitle = MakeText(TEXT("CharacterSheetMiddleTitle"), 13, CWUITheme::GoldTitle);
	CharacterSheetMiddleTitle->SetText(FText::FromString(TEXT("S.P.E.C.I.A.L. 天赋属性")));
	AddToPanel(CharacterSheetPanel, CharacterSheetMiddleTitle, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(220.0f, 20.0f));
	CharacterSheetStatPointBg = MakeImage(TEXT("CharacterSheetStatPointBg"),
		FLinearColor(0.56f, 0.42f, 0.14f, 0.90f));
	AddToPanel(CharacterSheetPanel, CharacterSheetStatPointBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(118.0f, 22.0f));
	CharacterSheetStatPointText = MakeText(TEXT("CharacterSheetStatPointText"), 9, CWUITheme::GoldTitle);
	CharacterSheetStatPointText->SetJustification(ETextJustify::Center);
	AddToPanel(CharacterSheetPanel, CharacterSheetStatPointText, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(118.0f, 22.0f));

	const TCHAR* StatCodes[] = { TEXT("S"), TEXT("P"), TEXT("E"), TEXT("C"), TEXT("I"), TEXT("A"), TEXT("L") };
	const FName StatKeys[] = {
		FName(TEXT("Strength")), FName(TEXT("Perception")), FName(TEXT("Endurance")),
		FName(TEXT("Charisma")), FName(TEXT("Intelligence")), FName(TEXT("Agility")), FName(TEXT("Luck"))
	};
	const TCHAR* StatNames[] = {
		TEXT("力量 Strength"), TEXT("感知 Perception"), TEXT("耐力 Endurance"),
		TEXT("魅力 Charisma"), TEXT("智力 Intelligence"), TEXT("敏捷 Agility"), TEXT("幸运 Luck")
	};

	CharacterStatRows.Reserve(7);
	for (int32 StatIndex = 0; StatIndex < 7; ++StatIndex)
	{
		FCharacterStatRowWidgets Row;
		Row.StatKey = StatKeys[StatIndex];
		Row.RowBg = MakeImage(*FString::Printf(TEXT("CharacterStatRowBg_%d"), StatIndex),
			CWUITheme::FallbackCardBg);
		AddToPanel(CharacterSheetPanel, Row.RowBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(350.0f, 58.0f));
		Row.Icon = MakeImage(*FString::Printf(TEXT("CharacterStatIcon_%d"), StatIndex),
			CWUITheme::TextPrimary);
		AddToPanel(CharacterSheetPanel, Row.Icon, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(34.0f, 34.0f));
		Row.Name = MakeText(*FString::Printf(TEXT("CharacterStatName_%d"), StatIndex),
			11, CWUITheme::TextPrimary);
		Row.Name->SetText(FText::FromString(StatNames[StatIndex]));
		AddToPanel(CharacterSheetPanel, Row.Name, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(150.0f, 18.0f));
		Row.Value = MakeText(*FString::Printf(TEXT("CharacterStatValue_%d"), StatIndex),
			11, CWUITheme::GoldTitle);
		Row.Value->SetJustification(ETextJustify::Right);
		AddToPanel(CharacterSheetPanel, Row.Value, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(100.0f, 18.0f));
		Row.Pips.Reserve(10);
		for (int32 PipIndex = 0; PipIndex < 10; ++PipIndex)
		{
			UImage* Pip = MakeImage(
				*FString::Printf(TEXT("CharacterStatPip_%d_%d"), StatIndex, PipIndex),
				CWUITheme::GoldTitle);
			AddToPanel(CharacterSheetPanel, Pip, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
				FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(19.0f, 8.0f));
			Row.Pips.Add(Pip);
		}
		Row.Effect = MakeText(*FString::Printf(TEXT("CharacterStatEffect_%d"), StatIndex),
			9, CWUITheme::TextSecondary);
		Row.Effect->SetClipping(EWidgetClipping::ClipToBounds);
		Row.Effect->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		AddToPanel(CharacterSheetPanel, Row.Effect, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(260.0f, 16.0f));
		Row.PlusButton = MakeButton(*FString::Printf(TEXT("CharacterStatPlus_%d"), StatIndex),
			TEXT("UI_Btn_ActionPositive"), TEXT("UI_Btn_PrimaryHover"),
			CWUITheme::FallbackCardBg, CWUITheme::GoldBorder, true);
		switch (StatIndex)
		{
		case 0: Row.PlusButton->OnClicked.AddDynamic(this, &UCWHUDRootWidget::HandleCharacterStatPlus0Clicked); break;
		case 1: Row.PlusButton->OnClicked.AddDynamic(this, &UCWHUDRootWidget::HandleCharacterStatPlus1Clicked); break;
		case 2: Row.PlusButton->OnClicked.AddDynamic(this, &UCWHUDRootWidget::HandleCharacterStatPlus2Clicked); break;
		case 3: Row.PlusButton->OnClicked.AddDynamic(this, &UCWHUDRootWidget::HandleCharacterStatPlus3Clicked); break;
		case 4: Row.PlusButton->OnClicked.AddDynamic(this, &UCWHUDRootWidget::HandleCharacterStatPlus4Clicked); break;
		case 5: Row.PlusButton->OnClicked.AddDynamic(this, &UCWHUDRootWidget::HandleCharacterStatPlus5Clicked); break;
		default: Row.PlusButton->OnClicked.AddDynamic(this, &UCWHUDRootWidget::HandleCharacterStatPlus6Clicked); break;
		}
		AddToPanel(CharacterSheetPanel, Row.PlusButton, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(44.0f, 22.0f));
		Row.PlusText = MakeText(*FString::Printf(TEXT("CharacterStatPlusText_%d"), StatIndex),
			12, CWUITheme::TextPrimary);
		Row.PlusText->SetText(FText::FromString(TEXT("+")));
		CenterButtonText(Row.PlusButton, Row.PlusText);
		CharacterStatRows.Add(Row);
	}

	CharacterSheetRightPanelBg = MakeImage(TEXT("CharacterSheetRightPanelBg"), CWUITheme::FallbackSubBg);
	AddToPanel(CharacterSheetPanel, CharacterSheetRightPanelBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(338.0f, 420.0f));
	CharacterSheetRightTitle = MakeText(TEXT("CharacterSheetRightTitle"), 13, CWUITheme::GoldTitle);
	CharacterSheetRightTitle->SetText(FText::FromString(TEXT("核心博弈与探索技能")));
	AddToPanel(CharacterSheetPanel, CharacterSheetRightTitle, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(220.0f, 20.0f));
	CharacterSheetSkillPointBg = MakeImage(TEXT("CharacterSheetSkillPointBg"),
		FLinearColor(0.12f, 0.34f, 0.42f, 0.92f));
	AddToPanel(CharacterSheetPanel, CharacterSheetSkillPointBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(88.0f, 22.0f));
	CharacterSheetSkillPointText = MakeText(TEXT("CharacterSheetSkillPointText"), 9, CWUITheme::VitalAP);
	CharacterSheetSkillPointText->SetJustification(ETextJustify::Center);
	AddToPanel(CharacterSheetPanel, CharacterSheetSkillPointText, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(88.0f, 22.0f));

	const FName SkillKeys[] = {
		FName(TEXT("Speech")), FName(TEXT("Barter")), FName(TEXT("Sneak")),
		FName(TEXT("Lockpick")), FName(TEXT("Sleight")), FName(TEXT("Melee")), FName(TEXT("Observation"))
	};
	const TCHAR* SkillTitles[] = {
		TEXT("口才 · Speech"), TEXT("议价 · Barter"), TEXT("潜行 · Sneak"),
		TEXT("开锁 · Lockpick"), TEXT("妙手 · Sleight"), TEXT("近战 · Melee"), TEXT("侦测 · Observation")
	};
	const TCHAR* SkillFormulas[] = {
		TEXT("魅力 [C]"), TEXT("魅力 [C] + 智力 [I]"), TEXT("敏捷 [A]"),
		TEXT("感知 [P] + 敏捷 [A]"), TEXT("敏捷 [A] + 幸运 [L]"), TEXT("力量 [S] + 敏捷 [A]"), TEXT("感知 [P] + 智力 [I]")
	};

	CharacterSkillRows.Reserve(7);
	for (int32 SkillIndex = 0; SkillIndex < 7; ++SkillIndex)
	{
		FCharacterSkillRowWidgets Row;
		Row.SkillKey = SkillKeys[SkillIndex];
		Row.RowBg = MakeImage(*FString::Printf(TEXT("CharacterSkillRowBg_%d"), SkillIndex),
			CWUITheme::FallbackCardBg);
		AddToPanel(CharacterSheetPanel, Row.RowBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(310.0f, 48.0f));
		Row.Icon = MakeImage(*FString::Printf(TEXT("CharacterSkillIcon_%d"), SkillIndex),
			CWUITheme::TextPrimary);
		AddToPanel(CharacterSheetPanel, Row.Icon, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(26.0f, 26.0f));
		Row.BarTrack = MakeImage(*FString::Printf(TEXT("CharacterSkillBarTrack_%d"), SkillIndex),
			CWUITheme::FallbackSubBg);
		AddToPanel(CharacterSheetPanel, Row.BarTrack, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(260.0f, 6.0f));
		Row.BarFill = MakeImage(*FString::Printf(TEXT("CharacterSkillBarFill_%d"), SkillIndex),
			CWUITheme::SkillFill);
		AddToPanel(CharacterSheetPanel, Row.BarFill, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(200.0f, 6.0f));
		Row.Title = MakeText(*FString::Printf(TEXT("CharacterSkillTitle_%d"), SkillIndex),
			10, CWUITheme::TextPrimary);
		Row.Title->SetText(FText::FromString(SkillTitles[SkillIndex]));
		AddToPanel(CharacterSheetPanel, Row.Title, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(170.0f, 16.0f));
		Row.Value = MakeText(*FString::Printf(TEXT("CharacterSkillValue_%d"), SkillIndex),
			10, CWUITheme::MutedTeal);
		Row.Value->SetJustification(ETextJustify::Right);
		AddToPanel(CharacterSheetPanel, Row.Value, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(90.0f, 16.0f));
		Row.Formula = MakeText(*FString::Printf(TEXT("CharacterSkillFormula_%d"), SkillIndex),
			9, CWUITheme::TextMuted);
		Row.Formula->SetText(FText::FromString(SkillFormulas[SkillIndex]));
		AddToPanel(CharacterSheetPanel, Row.Formula, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(180.0f, 14.0f));
		Row.PlusButton = MakeButton(*FString::Printf(TEXT("CharacterSkillPlus_%d"), SkillIndex),
			TEXT("UI_Btn_ActionPositive"), TEXT("UI_Btn_PrimaryHover"),
			CWUITheme::FallbackCardBg, CWUITheme::GoldBorder, true);
		switch (SkillIndex)
		{
		case 0: Row.PlusButton->OnClicked.AddDynamic(this, &UCWHUDRootWidget::HandleCharacterSkillPlus0Clicked); break;
		case 1: Row.PlusButton->OnClicked.AddDynamic(this, &UCWHUDRootWidget::HandleCharacterSkillPlus1Clicked); break;
		case 2: Row.PlusButton->OnClicked.AddDynamic(this, &UCWHUDRootWidget::HandleCharacterSkillPlus2Clicked); break;
		case 3: Row.PlusButton->OnClicked.AddDynamic(this, &UCWHUDRootWidget::HandleCharacterSkillPlus3Clicked); break;
		case 4: Row.PlusButton->OnClicked.AddDynamic(this, &UCWHUDRootWidget::HandleCharacterSkillPlus4Clicked); break;
		case 5: Row.PlusButton->OnClicked.AddDynamic(this, &UCWHUDRootWidget::HandleCharacterSkillPlus5Clicked); break;
		default: Row.PlusButton->OnClicked.AddDynamic(this, &UCWHUDRootWidget::HandleCharacterSkillPlus6Clicked); break;
		}
		AddToPanel(CharacterSheetPanel, Row.PlusButton, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(44.0f, 22.0f));
		Row.PlusText = MakeText(*FString::Printf(TEXT("CharacterSkillPlusText_%d"), SkillIndex),
			12, CWUITheme::TextPrimary);
		Row.PlusText->SetText(FText::FromString(TEXT("+")));
		CenterButtonText(Row.PlusButton, Row.PlusText);
		CharacterSkillRows.Add(Row);
	}

	CharacterSheetTraitBg = MakeImage(TEXT("CharacterSheetTraitBg"), CWUITheme::FallbackCardBg);
	AddToPanel(CharacterSheetPanel, CharacterSheetTraitBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(310.0f, 60.0f));
	CharacterSheetTraitTitle = MakeText(TEXT("CharacterSheetTraitTitle"), 10, CWUITheme::GoldTitle);
	CharacterSheetTraitTitle->SetText(FText::FromString(TEXT("◆ 已觉醒因果认知特质")));
	AddToPanel(CharacterSheetPanel, CharacterSheetTraitTitle, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(280.0f, 16.0f));
	CharacterSheetTraitLine = MakeText(TEXT("CharacterSheetTraitLine"), 9, CWUITheme::TextSecondary);
	CharacterSheetTraitLine->SetClipping(EWidgetClipping::ClipToBounds);
	CharacterSheetTraitLine->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
	AddToPanel(CharacterSheetPanel, CharacterSheetTraitLine, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(290.0f, 16.0f));

	CharacterSheetFooter = MakeText(TEXT("CharacterSheetFooter"), 9, CWUITheme::TextSecondary);
	CharacterSheetFooter->SetText(FText::FromString(
		TEXT("[K] 关闭档案  ·  [I] 切换至随身行囊  ·  点击 [+] 分配成长点数")));
	AddToPanel(CharacterSheetPanel, CharacterSheetFooter, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(800.0f, 18.0f));
}
void UCWHUDRootWidget::RefreshCharacterSheet(
	const FCWCharacterSheetViewModel& ViewModel,
	bool bShow, float ViewW, float ViewH, float S)
{
	if (CustomCharacterSheetWidget)
	{
		const bool bVisible = bShow && ViewModel.bHasData;
		bLastCharacterSheetVisible = bVisible;
		bLastCharacterSheetUMGActive = bVisible;
		if (bVisible)
		{
			LastCharacterSheetName = ViewModel.NameText.ToString();
			LastCharacterSheetLevel = ViewModel.Progression.Level;
			LastCharacterSheetStatCount = ViewModel.Attributes.Num();
			LastCharacterSheetSkillCount = ViewModel.Skills.Num();
			LastCharacterSheetUnassignedStatPoints = ViewModel.Progression.UnassignedStatPoints;
			LastCharacterSheetUnassignedSkillPoints = ViewModel.Progression.UnassignedSkillPoints;
			LastCharacterSheetBounty = ViewModel.Progression.BountyAmount;
		}
		else
		{
			LastCharacterSheetName.Empty();
			LastCharacterSheetLevel = 0;
			LastCharacterSheetStatCount = 0;
			LastCharacterSheetSkillCount = 0;
			LastCharacterSheetUnassignedStatPoints = 0;
			LastCharacterSheetUnassignedSkillPoints = 0;
			LastCharacterSheetBounty = 0;
		}
		CustomCharacterSheetWidget->ApplyViewModel(ViewModel, bShow);
		return;
	}

	if (!CharacterSheetPanel || !CharacterSheetScrim)
	{
		return;
	}

	bLastCharacterSheetVisible = bShow;
	bLastCharacterSheetUMGActive = bShow;
	CharacterSheetScrim->SetVisibility(bShow
		? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	CharacterSheetPanel->SetVisibility(bShow
		? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (!bShow)
	{
		LastCharacterSheetName.Empty();
		LastCharacterSheetLevel = 0;
		LastCharacterSheetStatCount = 0;
		LastCharacterSheetSkillCount = 0;
		LastCharacterSheetUnassignedStatPoints = 0;
		LastCharacterSheetUnassignedSkillPoints = 0;
		LastCharacterSheetBounty = 0;
		return;
	}

	const float ModalW = FMath::Min(CWUITheme::SharedModalBaseW * S, ViewW - 32.0f * S);
	const float ModalH = FMath::Min(CWUITheme::SharedModalBaseH * S, ViewH - 32.0f * S);
	SetSlotPosSize(CharacterSheetPanel, FVector2D::ZeroVector, FVector2D(ModalW, ModalH));

	const FCWModalChromeLayout L = FCWModalChromeLayout::Build(
		0.0f, 0.0f, ModalW, ModalH, 46.0f, 24.0f, 24.0f, 44.0f, S);
	SetSlotPosSize(CharacterSheetHeaderBg, FVector2D(L.BannerX, L.BannerY),
		FVector2D(L.BannerW, L.BannerH));

	const float TabH = 28.0f * S;
	const float TabW = 150.0f * S;
	const float TabY = L.BannerY + (L.BannerH - TabH) * 0.5f;
	SetSlotPosSize(CharacterSheetActiveTabBg, FVector2D(L.HeaderLeftX, TabY),
		FVector2D(TabW, TabH));
	SetSlotPosSize(CharacterSheetActiveTabText, FVector2D(L.HeaderLeftX, TabY),
		FVector2D(TabW, TabH));
	SetFontSize(CharacterSheetActiveTabText, 11.0f * S);

	const float InvTabX = L.HeaderLeftX + TabW + 10.0f * S;
	SetSlotPosSize(CharacterSheetInventoryTabButton, FVector2D(InvTabX, TabY),
		FVector2D(TabW, TabH));
	SetFontSize(CharacterSheetInventoryTabText, 11.0f * S);

	const float CloseW = 112.0f * S;
	const float CloseX = L.HeaderRightX - CloseW;
	SetSlotPosSize(CharacterSheetCloseButton, FVector2D(CloseX, TabY),
		FVector2D(CloseW, TabH));
	SetFontSize(CharacterSheetCloseButtonText, 10.0f * S);

	const FCWCharacterProgressionUIData& Progression = ViewModel.Progression;
	if (!ViewModel.bHasData)
	{
		CharacterSheetLevelText->SetVisibility(ESlateVisibility::Collapsed);
		CharacterSheetXpTrack->SetVisibility(ESlateVisibility::Collapsed);
		CharacterSheetXpFill->SetVisibility(ESlateVisibility::Collapsed);
		LastCharacterSheetName.Empty();
		LastCharacterSheetLevel = 0;
		LastCharacterSheetStatCount = 0;
		LastCharacterSheetSkillCount = 0;
		LastCharacterSheetUnassignedStatPoints = 0;
		LastCharacterSheetUnassignedSkillPoints = 0;
		LastCharacterSheetBounty = 0;
		return;
	}

	const float LevelLeft = InvTabX + TabW + 16.0f * S;
	const float LevelRight = CloseX - 16.0f * S;
	const bool bShowLevel = (LevelRight - LevelLeft) > 120.0f * S;
	CharacterSheetLevelText->SetVisibility(bShowLevel
		? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	CharacterSheetXpTrack->SetVisibility(bShowLevel
		? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	CharacterSheetXpFill->SetVisibility(bShowLevel
		? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (bShowLevel)
	{
		CharacterSheetLevelText->SetText(ViewModel.LevelText);
		SetFontSize(CharacterSheetLevelText, 10.0f * S);
		SetSlotPosSize(CharacterSheetLevelText, FVector2D(LevelLeft, TabY + 2.0f * S),
			FVector2D(LevelRight - LevelLeft, TabH - 6.0f * S));
		const float XpRatio = FMath::Clamp(
			static_cast<float>(Progression.CurrentXP) /
				static_cast<float>(FMath::Max(1, Progression.MaxXPForNextLevel)),
			0.0f, 1.0f);
		const float XpY = TabY + TabH - 4.0f * S;
		SetSlotPosSize(CharacterSheetXpTrack, FVector2D(LevelLeft, XpY),
			FVector2D(LevelRight - LevelLeft, 3.0f * S));
		SetSlotPosSize(CharacterSheetXpFill, FVector2D(LevelLeft, XpY),
			FVector2D((LevelRight - LevelLeft) * XpRatio, 3.0f * S));
	}

	const float BodyY = L.ContentY;
	const float ColH = L.ContentH;
	const float LeftX = L.ContentX;
	const float LeftW = FMath::Min(272.0f * S, L.ContentW * 0.28f);
	const float MidW = FMath::Min(378.0f * S, L.ContentW * 0.38f);
	const float ColGap = 12.0f * S;
	const float MidX = LeftX + LeftW + ColGap;
	const float RightX = MidX + MidW + ColGap;
	const float RightW = FMath::Max(180.0f * S, L.ContentX + L.ContentW - RightX);

	SetSlotPosSize(CharacterSheetLeftPanelBg, FVector2D(LeftX, BodyY), FVector2D(LeftW, ColH));
	const float CrestX = LeftX + 14.0f * S;
	const float CrestY = BodyY + 12.0f * S;
	const float CrestW = LeftW - 28.0f * S;
	const float CrestH = 114.0f * S;
	SetSlotPosSize(CharacterSheetCrestBg, FVector2D(CrestX, CrestY), FVector2D(CrestW, CrestH));

	const float AvatarSize = 68.0f * S;
	const float AvatarX = CrestX + 14.0f * S;
	const float AvatarY = CrestY + 26.0f * S;
	const bool bPortrait = ApplyTextureOrTint(CharacterSheetPortrait,
		ViewModel.PortraitAssetId, FLinearColor(0.18f, 0.24f, 0.34f, 0.95f));
	CharacterSheetPortrait->SetVisibility(bPortrait
		? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	SetSlotPosSize(CharacterSheetPortrait, FVector2D(AvatarX, AvatarY),
		FVector2D(AvatarSize, AvatarSize));
	const bool bPortraitFrame = ApplyTextureOrTint(CharacterSheetPortraitFrame,
		TEXT("CMP_PortraitFrame_256"), CWUITheme::GoldTitle);
	CharacterSheetPortraitFrame->SetVisibility(bPortraitFrame
		? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	SetSlotPosSize(CharacterSheetPortraitFrame, FVector2D(AvatarX - 4.0f * S, AvatarY - 4.0f * S),
		FVector2D(AvatarSize + 8.0f * S, AvatarSize + 8.0f * S));

	const float NameX = AvatarX + AvatarSize + 14.0f * S;
	const float NameW = FMath::Max(60.0f * S, CrestX + CrestW - NameX - 34.0f * S);
	CharacterSheetNameText->SetText(ViewModel.NameText);
	SetFontSize(CharacterSheetNameText, 12.0f * S);
	SetSlotPosSize(CharacterSheetNameText, FVector2D(NameX, AvatarY + 4.0f * S),
		FVector2D(NameW, 22.0f * S));
	SetSlotPosSize(CharacterSheetFactionIcon, FVector2D(CrestX + CrestW - 30.0f * S, AvatarY + 2.0f * S),
		FVector2D(22.0f * S, 22.0f * S));
	ApplyTextureOrTint(CharacterSheetFactionIcon, ViewModel.FactionAssetId, FLinearColor::White);
	CharacterSheetClassText->SetText(ViewModel.ClassText);
	SetFontSize(CharacterSheetClassText, 9.0f * S);
	SetSlotPosSize(CharacterSheetClassText, FVector2D(NameX, AvatarY + 30.0f * S),
		FVector2D(NameW, 18.0f * S));
	CharacterSheetCoinsText->SetText(ViewModel.CoinsText);
	SetFontSize(CharacterSheetCoinsText, 9.0f * S);
	SetSlotPosSize(CharacterSheetCoinsText, FVector2D(NameX, AvatarY + 50.0f * S),
		FVector2D(NameW, 18.0f * S));

	float LeftY = CrestY + CrestH + 16.0f * S;
	for (int32 VitalIndex = 0; VitalIndex < CharacterSheetVitalLabels.Num(); ++VitalIndex)
	{
		const FCWCharacterVitalUIData* Vital =
			ViewModel.Vitals.IsValidIndex(VitalIndex) ? &ViewModel.Vitals[VitalIndex] : nullptr;
		if (!Vital)
		{
			break;
		}
		ApplyTextureOrTint(CharacterSheetVitalIcons[VitalIndex],
			Vital->IconAssetId, CWUITheme::TextPrimary);
		SetSlotPosSize(CharacterSheetVitalIcons[VitalIndex],
			FVector2D(CrestX, LeftY - 2.0f * S), FVector2D(15.0f * S, 15.0f * S));
		CharacterSheetVitalLabels[VitalIndex]->SetText(Vital->Label);
		SetFontSize(CharacterSheetVitalLabels[VitalIndex], 9.0f * S);
		SetSlotPosSize(CharacterSheetVitalLabels[VitalIndex],
			FVector2D(CrestX + 20.0f * S, LeftY), FVector2D(CrestW - 20.0f * S, 16.0f * S));
		CharacterSheetVitalValues[VitalIndex]->SetText(Vital->ValueText);
		SetFontSize(CharacterSheetVitalValues[VitalIndex], 9.0f * S);
		SetSlotPosSize(CharacterSheetVitalValues[VitalIndex],
			FVector2D(CrestX, LeftY), FVector2D(CrestW, 16.0f * S));
		LeftY += 18.0f * S;

		const float VitalBarH = 12.0f * S;
		const float VitalInsetX = 4.0f * S;
		const float VitalInsetY = 2.0f * S;
		SetSlotPosSize(CharacterSheetVitalTracks[VitalIndex],
			FVector2D(CrestX, LeftY), FVector2D(CrestW, VitalBarH));
		const float InnerVitalW = FMath::Max(0.0f, CrestW - VitalInsetX * 2.0f);
		const float FillW = Vital->Ratio > 0.0f
			? FMath::Max(4.0f * S, InnerVitalW * Vital->Ratio) : 0.0f;
		SetSlotPosSize(CharacterSheetVitalFills[VitalIndex],
			FVector2D(CrestX + VitalInsetX, LeftY + VitalInsetY),
			FVector2D(FillW, FMath::Max(2.0f * S, VitalBarH - VitalInsetY * 2.0f)));
		SetImageTint(CharacterSheetVitalFills[VitalIndex], Vital->Color);
		LeftY += 20.0f * S;
	}

	LeftY += 6.0f * S;
	SetSlotPosSize(CharacterSheetCombatTitle, FVector2D(CrestX, LeftY),
		FVector2D(CrestW, 18.0f * S));
	SetFontSize(CharacterSheetCombatTitle, 9.0f * S);
	LeftY += 22.0f * S;
	for (int32 LineIndex = 0; LineIndex < CharacterSheetCombatLines.Num(); ++LineIndex)
	{
		const FCWCharacterCombatLineUIData* Line =
			ViewModel.CombatLines.IsValidIndex(LineIndex)
				? &ViewModel.CombatLines[LineIndex] : nullptr;
		if (!Line)
		{
			CharacterSheetCombatLines[LineIndex]->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		CharacterSheetCombatLines[LineIndex]->SetText(Line->Text);
		SetTextColor(CharacterSheetCombatLines[LineIndex], Line->Color);
		SetFontSize(CharacterSheetCombatLines[LineIndex], 8.0f * S);
		SetSlotPosSize(CharacterSheetCombatLines[LineIndex],
			FVector2D(CrestX + 4.0f * S, LeftY + LineIndex * 19.0f * S),
			FVector2D(CrestW - 4.0f * S, 16.0f * S));
	}
	LeftY += 78.0f * S;

	const float ReputationH = 66.0f * S;
	const float ReputationH2 = FMath::Min(ReputationH,
		FMath::Max(0.0f, BodyY + ColH - LeftY - 8.0f * S));
	const bool bShowReputation = ReputationH2 >= 36.0f * S;
	CharacterSheetReputationBg->SetVisibility(bShowReputation
		? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	CharacterSheetReputationTitle->SetVisibility(bShowReputation
		? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	CharacterSheetReputationBody->SetVisibility(bShowReputation
		? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (bShowReputation)
	{
		ApplyTextureOrTint(CharacterSheetReputationBg,
			ViewModel.ReputationBoxAssetId, ViewModel.ReputationBackgroundColor);
		SetSlotPosSize(CharacterSheetReputationBg, FVector2D(CrestX, LeftY),
			FVector2D(CrestW, ReputationH2));
		CharacterSheetReputationTitle->SetText(ViewModel.ReputationTitle);
		SetTextColor(CharacterSheetReputationTitle, ViewModel.ReputationTitleColor);
		SetFontSize(CharacterSheetReputationTitle, 8.0f * S);
		SetSlotPosSize(CharacterSheetReputationTitle,
			FVector2D(CrestX + 12.0f * S, LeftY + 8.0f * S),
			FVector2D(CrestW - 24.0f * S, 16.0f * S));
		CharacterSheetReputationBody->SetText(ViewModel.ReputationBody);
		SetFontSize(CharacterSheetReputationBody, 8.0f * S);
		SetSlotPosSize(CharacterSheetReputationBody,
			FVector2D(CrestX + 12.0f * S, LeftY + 26.0f * S),
			FVector2D(CrestW - 24.0f * S, ReputationH2 - 30.0f * S));
	}

	SetSlotPosSize(CharacterSheetMiddlePanelBg, FVector2D(MidX, BodyY), FVector2D(MidW, ColH));
	SetSlotPosSize(CharacterSheetMiddleTitle, FVector2D(MidX + 16.0f * S, BodyY + 10.0f * S),
		FVector2D(MidW - 32.0f * S, 20.0f * S));
	SetFontSize(CharacterSheetMiddleTitle, 11.0f * S);
	if (Progression.UnassignedStatPoints > 0)
	{
		CharacterSheetStatPointBg->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		CharacterSheetStatPointText->SetJustification(ETextJustify::Center);
		SetTextColor(CharacterSheetStatPointText, FLinearColor(0.05f, 0.06f, 0.08f, 1.0f));
		CharacterSheetStatPointText->SetText(FText::FromString(FString::Printf(
			TEXT("待分配属性点: %d"), Progression.UnassignedStatPoints)));
		SetSlotPosSize(CharacterSheetStatPointBg,
			FVector2D(MidX + MidW - 132.0f * S, BodyY + 10.0f * S),
			FVector2D(118.0f * S, 22.0f * S));
		SetSlotPosSize(CharacterSheetStatPointText,
			FVector2D(MidX + MidW - 132.0f * S, BodyY + 13.0f * S),
			FVector2D(118.0f * S, 18.0f * S));
	}
	else
	{
		CharacterSheetStatPointBg->SetVisibility(ESlateVisibility::Collapsed);
		CharacterSheetStatPointText->SetJustification(ETextJustify::Right);
		SetTextColor(CharacterSheetStatPointText, CWUITheme::TextMuted);
		CharacterSheetStatPointText->SetText(FText::FromString(TEXT("待分配: 0 点")));
		SetSlotPosSize(CharacterSheetStatPointText,
			FVector2D(MidX + MidW - 132.0f * S, BodyY + 10.0f * S),
			FVector2D(118.0f * S, 18.0f * S));
	}
	SetFontSize(CharacterSheetStatPointText, 8.0f * S);

	float SpecY = BodyY + 42.0f * S;
	const float CardH = 58.0f * S;
	for (int32 StatIndex = 0; StatIndex < CharacterStatRows.Num(); ++StatIndex)
	{
		FCharacterStatRowWidgets& Row = CharacterStatRows[StatIndex];
		if (!ViewModel.Attributes.IsValidIndex(StatIndex))
		{
			Row.RowBg->SetVisibility(ESlateVisibility::Collapsed);
			Row.Icon->SetVisibility(ESlateVisibility::Collapsed);
			Row.Name->SetVisibility(ESlateVisibility::Collapsed);
			Row.Value->SetVisibility(ESlateVisibility::Collapsed);
			Row.Effect->SetVisibility(ESlateVisibility::Collapsed);
			Row.PlusButton->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		const FCWAttributeUIData& Attr = ViewModel.Attributes[StatIndex];
		const float CX = MidX + 14.0f * S;
		const float CW = MidW - 28.0f * S;
		SetSlotPosSize(Row.RowBg, FVector2D(CX, SpecY), FVector2D(CW, CardH));
		SetSlotPosSize(Row.Icon, FVector2D(CX + 8.0f * S, SpecY + 10.0f * S),
			FVector2D(34.0f * S, 34.0f * S));
		ApplyTextureOrTint(Row.Icon, Attr.IconAssetId, CWUITheme::GoldTitle);
		SetSlotPosSize(Row.Name, FVector2D(CX + 52.0f * S, SpecY + 8.0f * S),
			FVector2D(160.0f * S, 18.0f * S));
		Row.Name->SetText(Attr.DisplayName);
		SetFontSize(Row.Name, 9.0f * S);

		const bool bCanRaise = Attr.bCanIncrease;
		const float BtnW = 44.0f * S;
		const float BtnH = 22.0f * S;
		const float BtnX = CX + CW - BtnW - 8.0f * S;
		const float BtnY = SpecY + 20.0f * S;
		const float ValueRight = bCanRaise ? (BtnX - 12.0f * S) : (CX + CW - 10.0f * S);
		Row.Value->SetText(FText::FromString(FString::Printf(TEXT("%d / 10"), Attr.CurrentValue)));
		SetFontSize(Row.Value, 9.0f * S);
		SetSlotPosSize(Row.Value, FVector2D(CX + 52.0f * S, SpecY + 8.0f * S),
			FVector2D(FMath::Max(30.0f * S, ValueRight - (CX + 52.0f * S)), 18.0f * S));

		const float PipXStart = CX + 52.0f * S;
		const float PipY = SpecY + 29.0f * S;
		const float PipW = 19.0f * S;
		const float PipGap = 3.0f * S;
		for (int32 PipIndex = 0; PipIndex < Row.Pips.Num() && PipIndex < 10; ++PipIndex)
		{
			const bool bFilled = (PipIndex < Attr.CurrentValue);
			SetSlotPosSize(Row.Pips[PipIndex],
				FVector2D(PipXStart + PipIndex * (PipW + PipGap), PipY - 1.0f * S),
				FVector2D(PipW, 10.0f * S));
			ApplyTextureOrTint(Row.Pips[PipIndex],
				bFilled ? TEXT("UI_Pip_SpecialFull") : TEXT("UI_Pip_SpecialEmpty"),
				bFilled ? CWUITheme::GoldTitle : FLinearColor(0.08f, 0.10f, 0.15f, 0.95f));
			SetImageTint(Row.Pips[PipIndex], FLinearColor::White);
		}
		Row.Effect->SetText(Attr.EffectText);
		SetFontSize(Row.Effect, 8.0f * S);
		SetSlotPosSize(Row.Effect, FVector2D(CX + 52.0f * S, SpecY + 38.0f * S),
			FVector2D(FMath::Max(80.0f * S, CW - 62.0f * S), 16.0f * S));
		Row.PlusButton->SetVisibility(bCanRaise
			? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		SetSlotPosSize(Row.PlusButton, FVector2D(BtnX, BtnY), FVector2D(BtnW, BtnH));
		SetFontSize(Row.PlusText, 11.0f * S);
		SpecY += CardH + 3.0f * S;
	}

	SetSlotPosSize(CharacterSheetRightPanelBg, FVector2D(RightX, BodyY), FVector2D(RightW, ColH));
	SetSlotPosSize(CharacterSheetRightTitle, FVector2D(RightX + 16.0f * S, BodyY + 10.0f * S),
		FVector2D(RightW - 32.0f * S, 20.0f * S));
	SetFontSize(CharacterSheetRightTitle, 11.0f * S);
	if (Progression.UnassignedSkillPoints > 0)
	{
		CharacterSheetSkillPointBg->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		CharacterSheetSkillPointText->SetJustification(ETextJustify::Center);
		SetTextColor(CharacterSheetSkillPointText, FLinearColor(0.05f, 0.06f, 0.08f, 1.0f));
		CharacterSheetSkillPointText->SetText(FText::FromString(FString::Printf(
			TEXT("技能点: %d"), Progression.UnassignedSkillPoints)));
		SetSlotPosSize(CharacterSheetSkillPointBg,
			FVector2D(RightX + RightW - 102.0f * S, BodyY + 10.0f * S),
			FVector2D(88.0f * S, 22.0f * S));
		SetSlotPosSize(CharacterSheetSkillPointText,
			FVector2D(RightX + RightW - 102.0f * S, BodyY + 13.0f * S),
			FVector2D(88.0f * S, 18.0f * S));
	}
	else
	{
		CharacterSheetSkillPointBg->SetVisibility(ESlateVisibility::Collapsed);
		CharacterSheetSkillPointText->SetJustification(ETextJustify::Right);
		SetTextColor(CharacterSheetSkillPointText, CWUITheme::TextMuted);
		CharacterSheetSkillPointText->SetText(FText::FromString(TEXT("技能点: 0")));
		SetSlotPosSize(CharacterSheetSkillPointText,
			FVector2D(RightX + RightW - 102.0f * S, BodyY + 13.0f * S),
			FVector2D(88.0f * S, 18.0f * S));
	}
	SetFontSize(CharacterSheetSkillPointText, 8.0f * S);

	float SkY = BodyY + 42.0f * S;
	const float SkH = 48.0f * S;
	for (int32 SkillIndex = 0; SkillIndex < CharacterSkillRows.Num(); ++SkillIndex)
	{
		FCharacterSkillRowWidgets& Row = CharacterSkillRows[SkillIndex];
		if (!ViewModel.Skills.IsValidIndex(SkillIndex))
		{
			Row.RowBg->SetVisibility(ESlateVisibility::Collapsed);
			Row.Icon->SetVisibility(ESlateVisibility::Collapsed);
			Row.Title->SetVisibility(ESlateVisibility::Collapsed);
			Row.Value->SetVisibility(ESlateVisibility::Collapsed);
			Row.Formula->SetVisibility(ESlateVisibility::Collapsed);
			Row.BarTrack->SetVisibility(ESlateVisibility::Collapsed);
			Row.BarFill->SetVisibility(ESlateVisibility::Collapsed);
			Row.PlusButton->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		const FCWSkillUIData& Skill = ViewModel.Skills[SkillIndex];
		const float SX = RightX + 14.0f * S;
		const float SW = RightW - 28.0f * S;
		SetSlotPosSize(Row.RowBg, FVector2D(SX, SkY), FVector2D(SW, SkH));

		const int32 SkillValue = Skill.CurrentValue;
		const bool bCanRaise = Skill.bCanIncrease;
		const float BtnW = 44.0f * S;
		const float BtnH = 22.0f * S;
		const float BtnX = SX + SW - BtnW - 8.0f * S;
		const float BtnY = SkY + 13.0f * S;
		const float SkillIconSize = 26.0f * S;
		const bool bSkillIcon = ApplyTextureOrTint(Row.Icon,
			Skill.IconAssetId, CWUITheme::TextPrimary);
		Row.Icon->SetVisibility(bSkillIcon
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		SetSlotPosSize(Row.Icon, FVector2D(SX + 8.0f * S, SkY + 6.0f * S),
			FVector2D(SkillIconSize, SkillIconSize));
		const float SkTextX = SX + (bSkillIcon ? SkillIconSize + 14.0f * S : 10.0f * S);

		SetSlotPosSize(Row.Title, FVector2D(SkTextX, SkY + 3.0f * S),
			FVector2D(FMath::Max(80.0f * S, SW - (SkTextX - SX) - 70.0f * S), 16.0f * S));
		Row.Title->SetText(Skill.DisplayName);
		SetFontSize(Row.Title, 8.0f * S);
		const float ValueRight = bCanRaise ? (BtnX - 12.0f * S) : (SX + SW - 10.0f * S);
		Row.Value->SetText(FText::FromString(FString::Printf(TEXT("%d / 100"), SkillValue)));
		SetFontSize(Row.Value, 8.0f * S);
		SetSlotPosSize(Row.Value, FVector2D(SkTextX, SkY + 3.0f * S),
			FVector2D(FMath::Max(30.0f * S, ValueRight - SkTextX), 16.0f * S));
		Row.Formula->SetText(Skill.FormulaText);
		SetFontSize(Row.Formula, 7.0f * S);
		SetSlotPosSize(Row.Formula, FVector2D(SkTextX, SkY + 21.0f * S),
			FVector2D(FMath::Max(80.0f * S, SW - (SkTextX - SX) - 8.0f * S), 14.0f * S));

		const float BarW = FMath::Max(40.0f * S, SW - 20.0f * S);
		const float BarH = 8.0f * S;
		const float BarY = SkY + SkH - 13.0f * S;
		const float SkInsetX = 3.0f * S;
		const float SkInsetY = 1.5f * S;
		SetSlotPosSize(Row.BarTrack, FVector2D(SX + 10.0f * S, BarY),
			FVector2D(BarW, BarH));
		const float Ratio = FMath::Clamp(static_cast<float>(SkillValue) / 100.0f, 0.0f, 1.0f);
		const float InnerSkillW = FMath::Max(0.0f, BarW - SkInsetX * 2.0f);
		const float SkillFillW = SkillValue > 0 ? FMath::Max(3.0f * S, InnerSkillW * Ratio) : 0.0f;
		SetSlotPosSize(Row.BarFill, FVector2D(SX + 10.0f * S + SkInsetX, BarY + SkInsetY),
			FVector2D(SkillFillW, FMath::Max(2.0f * S, BarH - SkInsetY * 2.0f)));
		SetImageTint(Row.BarFill, CWUITheme::SkillFill);

		Row.PlusButton->SetVisibility(bCanRaise
			? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		SetSlotPosSize(Row.PlusButton, FVector2D(BtnX, BtnY), FVector2D(BtnW, BtnH));
		SetFontSize(Row.PlusText, 11.0f * S);
		SkY += SkH + 3.0f * S;
	}

	const float TraitY = SkY + 4.0f * S;
	const float TraitH = (BodyY + ColH) - TraitY - 10.0f * S;
	const bool bShowTrait = TraitH >= 44.0f * S;
	CharacterSheetTraitBg->SetVisibility(bShowTrait
		? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	CharacterSheetTraitTitle->SetVisibility(bShowTrait
		? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	CharacterSheetTraitLine->SetVisibility(bShowTrait
		? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (bShowTrait)
	{
		SetSlotPosSize(CharacterSheetTraitBg, FVector2D(RightX + 14.0f * S, TraitY),
			FVector2D(RightW - 28.0f * S, TraitH));
		SetFontSize(CharacterSheetTraitTitle, 8.0f * S);
		SetSlotPosSize(CharacterSheetTraitTitle,
			FVector2D(RightX + 24.0f * S, TraitY + 8.0f * S),
			FVector2D(RightW - 48.0f * S, 16.0f * S));
		CharacterSheetTraitLine->SetText(ViewModel.TraitText);
		SetTextColor(CharacterSheetTraitLine, ViewModel.TraitColor);
		SetFontSize(CharacterSheetTraitLine, 8.0f * S);
		SetSlotPosSize(CharacterSheetTraitLine,
			FVector2D(RightX + 24.0f * S, TraitY + 30.0f * S),
			FVector2D(RightW - 48.0f * S, 16.0f * S));
	}

	CharacterSheetFooter->SetText(ViewModel.FooterText);
	SetFontSize(CharacterSheetFooter, 8.0f * S);
	SetSlotPosSize(CharacterSheetFooter, FVector2D(L.ContentX + 4.0f * S, L.FooterY),
		FVector2D(FMath::Max(160.0f * S, L.ContentW - 8.0f * S), 18.0f * S));

	LastCharacterSheetName = ViewModel.NameText.ToString();
	LastCharacterSheetLevel = Progression.Level;
	LastCharacterSheetStatCount = ViewModel.Attributes.Num();
	LastCharacterSheetSkillCount = ViewModel.Skills.Num();
	LastCharacterSheetUnassignedStatPoints = Progression.UnassignedStatPoints;
	LastCharacterSheetUnassignedSkillPoints = Progression.UnassignedSkillPoints;
	LastCharacterSheetBounty = Progression.BountyAmount;
}
void UCWHUDRootWidget::HandleCharacterSheetCloseClicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestClose();
	}
}
void UCWHUDRootWidget::HandleCharacterSheetInventoryTabClicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestSwitchToInventory();
	}
}
void UCWHUDRootWidget::HandleCharacterStatPlus0Clicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestAllocateStat(FName(TEXT("Strength")));
	}
}
void UCWHUDRootWidget::HandleCharacterStatPlus1Clicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestAllocateStat(FName(TEXT("Perception")));
	}
}
void UCWHUDRootWidget::HandleCharacterStatPlus2Clicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestAllocateStat(FName(TEXT("Endurance")));
	}
}
void UCWHUDRootWidget::HandleCharacterStatPlus3Clicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestAllocateStat(FName(TEXT("Charisma")));
	}
}
void UCWHUDRootWidget::HandleCharacterStatPlus4Clicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestAllocateStat(FName(TEXT("Intelligence")));
	}
}
void UCWHUDRootWidget::HandleCharacterStatPlus5Clicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestAllocateStat(FName(TEXT("Agility")));
	}
}
void UCWHUDRootWidget::HandleCharacterStatPlus6Clicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestAllocateStat(FName(TEXT("Luck")));
	}
}
void UCWHUDRootWidget::HandleCharacterSkillPlus0Clicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestAllocateSkill(FName(TEXT("Speech")));
	}
}
void UCWHUDRootWidget::HandleCharacterSkillPlus1Clicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestAllocateSkill(FName(TEXT("Barter")));
	}
}
void UCWHUDRootWidget::HandleCharacterSkillPlus2Clicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestAllocateSkill(FName(TEXT("Sneak")));
	}
}
void UCWHUDRootWidget::HandleCharacterSkillPlus3Clicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestAllocateSkill(FName(TEXT("Lockpick")));
	}
}
void UCWHUDRootWidget::HandleCharacterSkillPlus4Clicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestAllocateSkill(FName(TEXT("Sleight")));
	}
}
void UCWHUDRootWidget::HandleCharacterSkillPlus5Clicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestAllocateSkill(FName(TEXT("Melee")));
	}
}
void UCWHUDRootWidget::HandleCharacterSkillPlus6Clicked()
{
	if (CharacterSheetController)
	{
		CharacterSheetController->RequestAllocateSkill(FName(TEXT("Observation")));
	}
}

void UCWHUDRootWidget::HandleCharacterSheetPanelAction(ECWCharacterSheetPanelAction Action, FName TargetName)
{
	if (!CharacterSheetController)
	{
		return;
	}
	switch (Action)
	{
	case ECWCharacterSheetPanelAction::Close:
		CharacterSheetController->RequestClose();
		break;
	case ECWCharacterSheetPanelAction::SwitchToInventory:
		CharacterSheetController->RequestSwitchToInventory();
		break;
	case ECWCharacterSheetPanelAction::OpenQuestLog:
		CharacterSheetController->RequestOpenQuestLog();
		break;
	case ECWCharacterSheetPanelAction::OpenMap:
		CharacterSheetController->RequestOpenMap();
		break;
	case ECWCharacterSheetPanelAction::AllocateStat:
		CharacterSheetController->RequestAllocateStat(TargetName);
		break;
	case ECWCharacterSheetPanelAction::AllocateSkill:
		CharacterSheetController->RequestAllocateSkill(TargetName);
		break;
	default:
		break;
	}
}
