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
#include "UI/CWHUDRootWidgetInternal.h"
#include "Core/CWProjectSettings.h"
#include "UI/CWOverheadBarkWidget.h"
#include "UI/CWHUDStatusViewModel.h"

using namespace CWHUDRootWidgetInternal;
void UCWHUDRootWidget::BuildSituationCard()
{
	SituationBorder = MakeBorder(TEXT("SituationBorder"), FLinearColor(0.012f, 0.016f, 0.025f, 0.78f), SideCardPadding);
	AddToCanvas(SituationBorder, FAnchors(1.0f, 0.0f, 1.0f, 0.0f), FVector2D(1.0f, 0.0f), FVector2D(-24.0f, 24.0f),
		FVector2D::ZeroVector, true);

	SituationSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SituationSizeBox"));
	SituationSizeBox->SetWidthOverride(368.0f);
	SituationBorder->SetContent(SituationSizeBox);

	UVerticalBox* VBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("SituationVBox"));
	SituationSizeBox->SetContent(VBox);

	SituationTitle = MakeText(TEXT("SituationTitle"), 17, CWUITheme::GoldTitle);
	SituationTitle->SetAutoWrapText(true);
	if (UVerticalBoxSlot* VSlot = VBox->AddChildToVerticalBox(SituationTitle))
	{
		VSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 1.0f));
	}

	USizeBox* DividerBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SituationDividerBox"));
	DividerBox->SetHeightOverride(8.0f);
	SituationDivider = MakeImage(TEXT("SituationDivider"), CWUITheme::AntiqueBrass);
	DividerBox->SetContent(SituationDivider);
	if (UVerticalBoxSlot* VSlot = VBox->AddChildToVerticalBox(DividerBox))
	{
		VSlot->SetPadding(FMargin(0.0f, 2.0f, 0.0f, 6.0f));
	}

	SituationBodyBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("SituationBodyBox"));
	VBox->AddChildToVerticalBox(SituationBodyBox);

	SituationLines.Reserve(6);
	for (int32 i = 0; i < 6; ++i)
	{
		UTextBlock* Line = MakeText(*FString::Printf(TEXT("SituationLine_%d"), i), 13, CWUITheme::TextPrimary);
		Line->SetAutoWrapText(true);
		if (UVerticalBoxSlot* VSlot = SituationBodyBox->AddChildToVerticalBox(Line))
		{
			VSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 3.0f));
		}
		Line->SetVisibility(ESlateVisibility::Collapsed);
		SituationLines.Add(Line);
	}

	SituationFooter = MakeText(TEXT("SituationFooter"), 11, CWUITheme::TextSecondary);
	SituationFooter->SetAutoWrapText(true);
	if (UVerticalBoxSlot* VSlot = VBox->AddChildToVerticalBox(SituationFooter))
	{
		VSlot->SetPadding(FMargin(0.0f, 7.0f, 0.0f, 0.0f));
	}
}
void UCWHUDRootWidget::BuildPerceptionLegend()
{
	LegendBorder = MakeBorder(TEXT("PerceptionLegendBorder"), FLinearColor(0.012f, 0.016f, 0.025f, 0.78f), SideCardPadding);
	AddToCanvas(LegendBorder, FAnchors(1.0f, 0.0f, 1.0f, 0.0f), FVector2D(1.0f, 0.0f), FVector2D(-24.0f, 220.0f),
		FVector2D::ZeroVector, true);

	USizeBox* LegendSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("PerceptionLegendSizeBox"));
	LegendSize->SetWidthOverride(344.0f);
	LegendBorder->SetContent(LegendSize);

	UVerticalBox* VBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("PerceptionLegendVBox"));
	LegendSize->SetContent(VBox);

	LegendTitle = MakeText(TEXT("PerceptionLegendTitle"), 14, CWUITheme::GoldTitle);
	LegendTitle->SetText(FText::FromString(TEXT("NPC 感知视野图例 [N 开关]")));
	VBox->AddChildToVerticalBox(LegendTitle);

	LegendLines.Reserve(4);
	const TCHAR* StaticLegend[4] = {
		TEXT("青色扇区：135° 视野 (8.5m)"),
		TEXT("黄色圆圈：听觉警戒圈 (3.5m)"),
		TEXT("绿线可见 / 红线遮挡 / 蓝线守卫联防"),
		TEXT("金色警觉 / 红色拔剑迎战")
	};
	for (int32 i = 0; i < 4; ++i)
	{
		UTextBlock* Line = MakeText(*FString::Printf(TEXT("PerceptionLegendLine_%d"), i), 11, CWUITheme::TextSecondary);
		Line->SetText(FText::FromString(StaticLegend[i]));
		if (UVerticalBoxSlot* VSlot = VBox->AddChildToVerticalBox(Line))
		{
			VSlot->SetPadding(FMargin(0.0f, 3.0f, 0.0f, 0.0f));
		}
		LegendLines.Add(Line);
	}
	LegendBorder->SetVisibility(ESlateVisibility::Collapsed);
}
void UCWHUDRootWidget::BuildCombatPanel()
{
	CombatBorder = MakeBorder(TEXT("CombatBorder"), FLinearColor(0.012f, 0.016f, 0.025f, 0.62f), FMargin(0.0f));
	AddToCanvas(CombatBorder, FAnchors(0.0f, 1.0f, 0.0f, 1.0f), FVector2D(0.0f, 1.0f), FVector2D(16.0f, -16.0f),
		FVector2D(438.0f, 120.0f));

	UCanvasPanel* CombatCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("CombatCanvas"));
	CombatBorder->SetContent(CombatCanvas);

	const TCHAR* RowNames[4] = { TEXT("生命值"), TEXT("行动点"), TEXT("精力值"), TEXT("架势韧性") };
	const TCHAR* IconKeys[4] = { TEXT("HP"), TEXT("AP"), TEXT("Stamina"), TEXT("Poise") };
	const float BarHeights[4] = { 14.0f, 10.0f, 10.0f, 7.0f };

	CombatRows.Reserve(4);
	for (int32 i = 0; i < 4; ++i)
	{
		FStatRowWidgets Row;
		Row.Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(),
			*FString::Printf(TEXT("CombatRow_%d"), i));
		AddToPanel(CombatCanvas, Row.Root, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.0f, 0.0f),
			FVector2D(12.0f, 12.0f + i * 23.0f), FVector2D(382.0f, 23.0f));

		Row.Icon = MakeImage(*FString::Printf(TEXT("CombatIcon_%d"), i), CWUITheme::TextPrimary);
		AddToPanel(Row.Root, Row.Icon, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.0f, 0.0f),
			FVector2D(0.0f, 3.5f), FVector2D(16.0f, 16.0f));

		Row.Label = MakeText(*FString::Printf(TEXT("CombatLabel_%d"), i), 12, CWUITheme::TextPrimary);
		Row.Label->SetText(FText::FromString(RowNames[i]));
		AddToPanel(Row.Root, Row.Label, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.0f, 0.0f),
			FVector2D(24.0f, 3.0f), FVector2D(76.0f, 18.0f));

		const float BarTop = (23.0f - BarHeights[i]) * 0.5f;
		Row.BarBg = MakeImage(*FString::Printf(TEXT("CombatBarBg_%d"), i), CWUITheme::FallbackPanelBg);
		AddToPanel(Row.Root, Row.BarBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.0f, 0.0f),
			FVector2D(100.0f, BarTop), FVector2D(190.0f, BarHeights[i]));

		Row.BarFill = MakeImage(*FString::Printf(TEXT("CombatBarFill_%d"), i), CWUITheme::VitalHP);
		AddToPanel(Row.Root, Row.BarFill, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.0f, 0.0f),
			FVector2D(100.0f, BarTop), FVector2D(190.0f, BarHeights[i]));

		Row.Value = MakeText(*FString::Printf(TEXT("CombatValue_%d"), i), 12, CWUITheme::TextSecondary);
		Row.Value->SetJustification(ETextJustify::Right);
		AddToPanel(Row.Root, Row.Value, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.0f, 0.0f),
			FVector2D(292.0f, 3.0f), FVector2D(90.0f, 18.0f));

		CombatRows.Add(Row);
	}

	CombatStateBorder = MakeBorder(TEXT("CombatStateBorder"), FLinearColor(0.012f, 0.016f, 0.025f, 0.9f), FMargin(8.0f, 2.0f));
	CombatStateText = MakeText(TEXT("CombatStateText"), 11, CWUITheme::TextPrimary);
	CombatStateBorder->SetContent(CombatStateText);
	AddToCanvas(CombatStateBorder, FAnchors(0.0f, 1.0f, 0.0f, 1.0f), FVector2D(0.0f, 1.0f), FVector2D(16.0f, -148.0f),
		FVector2D::ZeroVector, true);
	CombatStateBorder->SetVisibility(ESlateVisibility::Collapsed);
}
void UCWHUDRootWidget::BuildEnemyBar()
{
	EnemyCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("EnemyBarCanvas"));
	AddToCanvas(EnemyCanvas, FAnchors(0.5f, 0.0f, 0.5f, 0.0f), FVector2D(0.5f, 0.0f), FVector2D(0.0f, 102.0f),
		FVector2D(280.0f, 40.0f));

	EnemyHpBg = MakeImage(TEXT("EnemyHpBg"), FLinearColor(0.02f, 0.03f, 0.06f, 0.88f));
	AddToPanel(EnemyCanvas, EnemyHpBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(280.0f, 14.0f));

	EnemyHpFill = MakeImage(TEXT("EnemyHpFill"), FLinearColor(0.9f, 0.25f, 0.2f, 0.9f));
	AddToPanel(EnemyCanvas, EnemyHpFill, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(280.0f, 14.0f));

	EnemyText = MakeText(TEXT("EnemyText"), 11, CWUITheme::TextPrimary);
	AddToPanel(EnemyCanvas, EnemyText, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.0f, 0.0f),
		FVector2D(6.0f, -1.0f), FVector2D(268.0f, 16.0f));

	EnemyPoiseBg = MakeImage(TEXT("EnemyPoiseBg"), FLinearColor(0.02f, 0.03f, 0.06f, 0.88f));
	AddToPanel(EnemyCanvas, EnemyPoiseBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.0f, 0.0f),
		FVector2D(0.0f, 16.0f), FVector2D(280.0f, 7.0f));

	EnemyPoiseFill = MakeImage(TEXT("EnemyPoiseFill"), FLinearColor(1.0f, 0.75f, 0.2f, 0.9f));
	AddToPanel(EnemyCanvas, EnemyPoiseFill, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.0f, 0.0f),
		FVector2D(0.0f, 16.0f), FVector2D(280.0f, 7.0f));

	EnemyCanvas->SetVisibility(ESlateVisibility::Collapsed);
}
void UCWHUDRootWidget::BuildLockOn()
{
	LockOnCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("LockOnCanvas"));
	AddToCanvas(LockOnCanvas, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D::ZeroVector, FVector2D(100.0f, 60.0f));

	LockOnImage = MakeImage(TEXT("LockOnImage"), CWUITheme::GoldTitle);
	AddToPanel(LockOnCanvas, LockOnImage, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.0f, 0.0f),
		FVector2D(38.0f, 22.0f), FVector2D(24.0f, 24.0f));

	LockOnText = MakeText(TEXT("LockOnText"), 14, CWUITheme::GoldTitle);
	LockOnText->SetText(FText::FromString(TEXT("◆")));
	LockOnText->SetJustification(ETextJustify::Center);
	AddToPanel(LockOnCanvas, LockOnText, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.0f, 0.0f),
		FVector2D(0.0f, 2.0f), FVector2D(100.0f, 16.0f));

	LockOnCanvas->SetVisibility(ESlateVisibility::Collapsed);
}
void UCWHUDRootWidget::BuildFloatingDamagePool()
{
	FloatingDamageTexts.Reserve(8);
	for (int32 i = 0; i < 8; ++i)
	{
		UTextBlock* Text = MakeText(*FString::Printf(TEXT("FloatingDamage_%d"), i), 16, CWUITheme::VitalDanger);
		AddToCanvas(Text, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.5f, 0.5f), FVector2D::ZeroVector,
			FVector2D::ZeroVector, true);
		Text->SetVisibility(ESlateVisibility::Collapsed);
		FloatingDamageTexts.Add(Text);
	}
}
void UCWHUDRootWidget::BuildOverheadBarkPool()
{
	if (TSubclassOf<UCWOverheadBarkWidget> BarkWBPClass = UCWProjectSettings::Get()->ResolveOverheadBarkWidgetClass())
	{
		CustomOverheadBarkWidgets.Reserve(6);
		for (int32 i = 0; i < 6; ++i)
		{
			UCWOverheadBarkWidget* BarkWidget = CreateWidget<UCWOverheadBarkWidget>(this, BarkWBPClass);
			if (!BarkWidget)
			{
				BarkWidget = WidgetTree->ConstructWidget<UCWOverheadBarkWidget>(
					BarkWBPClass, *FString::Printf(TEXT("WBP_CWOverheadBark_%d"), i));
				if (BarkWidget)
				{
					BarkWidget->SetPlayerContext(GetPlayerContext());
				}
			}
			if (!BarkWidget)
			{
				continue;
			}
			AddToPanel(HUDLayer, BarkWidget, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.5f, 1.0f),
				FVector2D::ZeroVector, FVector2D::ZeroVector, true);
			BarkWidget->SetVisibility(ESlateVisibility::Collapsed);
			CustomOverheadBarkWidgets.Add(BarkWidget);
		}
		if (CustomOverheadBarkWidgets.Num() > 0)
		{
			return;
		}
	}

	OverheadBarkWidgets.Reserve(6);
	for (int32 i = 0; i < 6; ++i)
	{
		FOverheadBarkWidgets Entry;
		Entry.Root = MakeBorder(*FString::Printf(TEXT("OverheadBarkBorder_%d"), i),
			FLinearColor(0.03f, 0.036f, 0.052f, 0.92f), FMargin(0.0f));
		AddToPanel(HUDLayer, Entry.Root, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.5f, 1.0f),
			FVector2D::ZeroVector, FVector2D::ZeroVector, true);

		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(),
			*FString::Printf(TEXT("OverheadBarkRow_%d"), i));
		Entry.Root->SetContent(Row);

		Entry.StripBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),
			*FString::Printf(TEXT("OverheadBarkStripBox_%d"), i));
		Entry.StripBox->SetWidthOverride(4.0f);
		Entry.StripBox->SetMinDesiredHeight(34.0f);
		Entry.Strip = MakeImage(*FString::Printf(TEXT("OverheadBarkStrip_%d"), i), CWUITheme::GoldTitle);
		Entry.StripBox->SetContent(Entry.Strip);
		if (UHorizontalBoxSlot* StripSlot = Row->AddChildToHorizontalBox(Entry.StripBox))
		{
			StripSlot->SetPadding(FMargin(8.0f, 6.0f, 0.0f, 6.0f));
			StripSlot->SetVerticalAlignment(VAlign_Fill);
		}

		Entry.ContentBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),
			*FString::Printf(TEXT("OverheadBarkContentBox_%d"), i));
		Entry.ContentBox->SetMaxDesiredWidth(270.0f);
		UVerticalBox* TextCol = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(),
			*FString::Printf(TEXT("OverheadBarkTextCol_%d"), i));
		Entry.ContentBox->SetContent(TextCol);

		Entry.SpeakerText = MakeText(*FString::Printf(TEXT("OverheadBarkSpeaker_%d"), i), 11, CWUITheme::GoldTitle);
		if (UVerticalBoxSlot* SpSlot = TextCol->AddChildToVerticalBox(Entry.SpeakerText))
		{
			SpSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 2.0f));
		}

		Entry.BodyText = MakeText(*FString::Printf(TEXT("OverheadBarkBody_%d"), i), 13, CWUITheme::TextPrimary);
		Entry.BodyText->SetAutoWrapText(true);
		TextCol->AddChildToVerticalBox(Entry.BodyText);

		if (UHorizontalBoxSlot* BodySlot = Row->AddChildToHorizontalBox(Entry.ContentBox))
		{
			BodySlot->SetPadding(FMargin(10.0f, 6.0f, 12.0f, 6.0f));
			BodySlot->SetVerticalAlignment(VAlign_Center);
		}

		Entry.TailGlyph = MakeText(*FString::Printf(TEXT("OverheadBarkTail_%d"), i), 11, CWUITheme::GoldTitle);
		Entry.TailGlyph->SetText(FText::FromString(TEXT("▼")));
		AddToPanel(HUDLayer, Entry.TailGlyph, FAnchors(0.0f, 0.0f, 0.0f, 0.0f), FVector2D(0.5f, 0.5f),
			FVector2D::ZeroVector, FVector2D::ZeroVector, true);

		Entry.Root->SetVisibility(ESlateVisibility::Collapsed);
		Entry.TailGlyph->SetVisibility(ESlateVisibility::Collapsed);
		OverheadBarkWidgets.Add(Entry);
	}
}

void UCWHUDRootWidget::BuildNotifications()
{
	UVerticalBox* VBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("NotificationVBox"));
	AddToPanel(NotificationLayer, VBox, FAnchors(0.5f, 0.0f, 0.5f, 0.0f), FVector2D(0.5f, 0.0f),
		FVector2D(0.0f, 70.0f), FVector2D::ZeroVector, true);

	NotificationWidgets.Reserve(4);
	for (int32 i = 0; i < 4; ++i)
	{
		FNotificationWidgets Entry;
		Entry.Root = MakeBorder(*FString::Printf(TEXT("NotificationBorder_%d"), i),
			FLinearColor(0.025f, 0.032f, 0.048f, 0.9f), FMargin(0.0f));
		if (UVerticalBoxSlot* VSlot = VBox->AddChildToVerticalBox(Entry.Root))
		{
			VSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 6.0f));
			VSlot->SetHorizontalAlignment(HAlign_Center);
		}

		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(),
			*FString::Printf(TEXT("NotificationRow_%d"), i));
		Entry.Root->SetContent(Row);

		Entry.StripBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),
			*FString::Printf(TEXT("NotificationStripBox_%d"), i));
		Entry.StripBox->SetWidthOverride(5.0f);
		Entry.StripBox->SetHeightOverride(30.0f);
		Entry.Strip = MakeImage(*FString::Printf(TEXT("NotificationStrip_%d"), i), CWUITheme::VitalAP);
		Entry.StripBox->SetContent(Entry.Strip);
		if (UHorizontalBoxSlot* StripSlot = Row->AddChildToHorizontalBox(Entry.StripBox))
		{
			StripSlot->SetPadding(FMargin(12.0f, 6.0f, 0.0f, 6.0f));
			StripSlot->SetVerticalAlignment(VAlign_Center);
		}

		Entry.TextBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),
			*FString::Printf(TEXT("NotificationTextBox_%d"), i));
		Entry.TextBox->SetWidthOverride(470.0f);
		Entry.Text = MakeText(*FString::Printf(TEXT("NotificationText_%d"), i), 14, CWUITheme::TextPrimary);
		Entry.Text->SetAutoWrapText(true);
		Entry.TextBox->SetContent(Entry.Text);
		if (UHorizontalBoxSlot* HSlot = Row->AddChildToHorizontalBox(Entry.TextBox))
		{
			HSlot->SetPadding(FMargin(14.0f, 6.0f, 16.0f, 6.0f));
			HSlot->SetVerticalAlignment(VAlign_Center);
		}

		Entry.Root->SetVisibility(ESlateVisibility::Collapsed);
		NotificationWidgets.Add(Entry);
	}
}
void UCWHUDRootWidget::BuildControlsHelp()
{
	ControlsBorder = MakeBorder(TEXT("ControlsHelpBorder"), FLinearColor(0.012f, 0.016f, 0.025f, 0.94f), SideCardPadding);
	AddToCanvas(ControlsBorder, FAnchors(0.0f, 1.0f, 0.0f, 1.0f), FVector2D(0.0f, 1.0f), FVector2D(24.0f, -24.0f),
		FVector2D(435.0f, 228.0f));

	UVerticalBox* VBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ControlsHelpVBox"));
	ControlsBorder->SetContent(VBox);

	const TCHAR* Lines[] = {
		TEXT("◆ 类魂战斗操作指南 (Souls-Like Combat)"),
		TEXT("• [Q / 鼠标中键] 类魂锁定敌对目标 | 鼠标左右微滑切锁"),
		TEXT("• [鼠标左键] 轻攻击连招 (三段) | [X] 重攻击蓄力劈砍"),
		TEXT("• [鼠标右键 按住] 举盾防御 (免伤85%) | [F] 完美招架弹反"),
		TEXT("• [V] 武器专属战技 (Weapon Art) | [Z] 切换武器库"),
		TEXT("• [空格 Space / Alt] 战术翻滚闪避 (0.35s 无敌帧)"),
		TEXT("• [W/A/S/D] 角色移动 | [CapsLock] 步行/慢跑 | [ [ / ] ] 微调移速"),
		TEXT("• [C] 潜行下蹲绕背扒窃 | [E] 拾取/交涉 | [K] 角色属性 | [I/Tab] 行囊"),
		TEXT("• [G] 慢放模式 (0.2x/0.05x) | [B] 碰撞箱可视化 | [N] 感知图例")
	};

	for (int32 i = 0; i < UE_ARRAY_COUNT(Lines); ++i)
	{
		const bool bHeader = (i == 0);
		UTextBlock* Line = MakeText(*FString::Printf(TEXT("ControlsHelpLine_%d"), i),
			bHeader ? 13 : 11, bHeader ? CWUITheme::GoldTitle : CWUITheme::TextPrimary);
		Line->SetText(FText::FromString(Lines[i]));
		Line->SetAutoWrapText(true);
		if (UVerticalBoxSlot* VSlot = VBox->AddChildToVerticalBox(Line))
		{
			VSlot->SetPadding(FMargin(0.0f, bHeader ? 0.0f : 2.0f, 0.0f, 0.0f));
		}
		ControlLines.Add(Line);
	}
	ControlsBorder->SetVisibility(ESlateVisibility::Collapsed);
}
void UCWHUDRootWidget::RefreshSituation(const FCWHUDStatusViewModel& ViewModel, float ViewW, float S)
{
	(void)ViewW;
	const FCWHUDSituationViewModel& Situation = ViewModel.Situation;
	if (SituationTitle) { SituationTitle->SetText(Situation.Title); }
	if (SituationFooter) { SituationFooter->SetText(Situation.Footer); }
	LastSituationTitle = Situation.Title.ToString();
	LastSituationLines.Reset();

	for (int32 Index = 0; Index < SituationLines.Num(); ++Index)
	{
		if (Situation.Lines.IsValidIndex(Index))
		{
			const FCWHUDSituationLineViewModel& Line = Situation.Lines[Index];
			SituationLines[Index]->SetText(Line.Text);
			SetTextColor(SituationLines[Index], Line.Color);
			SituationLines[Index]->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			LastSituationLines.Add(Line.Text.ToString());
		}
		else
		{
			SituationLines[Index]->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	if (LegendBorder)
	{
		LegendBorder->SetVisibility(Situation.bShowPerceptionLegend
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (Situation.bShowPerceptionLegend && !bDesignerTreeBound)
		{
			const FVector2D CardSize = SituationBorder ? SituationBorder->GetCachedGeometry().GetLocalSize() : FVector2D(340.0f, 120.0f);
			SetSlotPos(LegendBorder, FVector2D(-24.0f * S,
				24.0f * S + FMath::Max(60.0f, static_cast<float>(CardSize.Y)) + 10.0f * S));
			for (TObjectPtr<UTextBlock>& Line : LegendLines)
			{
				SetFontSize(Line, 11.0f * S);
			}
			SetFontSize(LegendTitle, 14.0f * S);
		}
	}
}
void UCWHUDRootWidget::RefreshCombat(const FCWHUDStatusViewModel& ViewModel, float S)
{
	const FCWHUDCombatViewModel& Combat = ViewModel.Combat;
	if (!Combat.bVisible)
	{
		if (CombatBorder) { CombatBorder->SetVisibility(ESlateVisibility::Collapsed); }
		if (CombatStateBorder) { CombatStateBorder->SetVisibility(ESlateVisibility::Collapsed); }
		return;
	}

	const float BarHeights[4] = { 14.0f, 10.0f, 10.0f, 7.0f };
	if (CombatBorder)
	{
		CombatBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		if (!bDesignerTreeBound)
		{
			SetSlotPosSize(CombatBorder, FVector2D(16.0f * S, -16.0f * S), FVector2D(438.0f * S, 120.0f * S));
		}
	}
	for (int32 Index = 0; Index < CombatRows.Num() && Index < Combat.Vitals.Num(); ++Index)
	{
		FStatRowWidgets& Row = CombatRows[Index];
		const FCWHUDCombatVitalViewModel& Vital = Combat.Vitals[Index];
		const FLinearColor LabelColor = Vital.bLow ? CWUITheme::VitalDanger : CWUITheme::TextPrimary;

		if (bDesignerTreeBound)
		{
			if (UCanvasPanelSlot* FillSlot = Row.BarFill ? Cast<UCanvasPanelSlot>(Row.BarFill->Slot) : nullptr)
			{
				FVector2D FillSize = FillSlot->GetSize();
				FillSize.X = Row.DesignFillMaxWidth * FMath::Clamp(Vital.Percent, 0.0f, 1.0f);
				FillSlot->SetSize(FillSize);
			}
		}
		else
		{
			const float BarTop = (23.0f - BarHeights[Index]) * 0.5f;
			const float FillInsetX = 4.0f * S;
			const float FillInsetY = FMath::Min(2.0f * S, BarHeights[Index] * 0.22f * S);
			const float FillMaxW = FMath::Max(0.0f, 190.0f * S - FillInsetX * 2.0f);
			const float FillH = FMath::Max(2.0f * S, BarHeights[Index] * S - FillInsetY * 2.0f);

			SetSlotPosSize(Row.Root, FVector2D(38.0f * S, (14.0f + Index * 23.0f) * S),
				FVector2D(384.0f * S, 23.0f * S));
			SetSlotPosSize(Row.Icon, FVector2D(0.0f, (23.0f - 16.0f) * 0.5f * S),
				FVector2D(16.0f * S, 16.0f * S));
			SetSlotPosSize(Row.Label, FVector2D(24.0f * S, 3.0f * S), FVector2D(76.0f * S, 18.0f * S));
			SetSlotPosSize(Row.BarBg, FVector2D(100.0f * S, BarTop * S),
				FVector2D(190.0f * S, BarHeights[Index] * S));
			SetSlotPosSize(Row.BarFill, FVector2D(100.0f * S + FillInsetX, BarTop * S + FillInsetY),
				FVector2D(FillMaxW * Vital.Percent, FillH));
			SetSlotPosSize(Row.Value, FVector2D(292.0f * S, 3.0f * S), FVector2D(90.0f * S, 18.0f * S));
			SetFontSize(Row.Label, 12.0f * S);
			SetFontSize(Row.Value, 12.0f * S);
		}

		if (Row.Label) { Row.Label->SetText(Vital.Label); }
		if (Row.Value) { Row.Value->SetText(Vital.Value); }
		SetTextColor(Row.Label, LabelColor);
		SetTextColor(Row.Value, Vital.bLow ? CWUITheme::VitalDanger : CWUITheme::TextSecondary);
		SetImageTint(Row.BarFill, Vital.FillColor);
	}

	LastCombatState = Combat.StateText.ToString();
	if (CombatStateBorder)
	{
		CombatStateBorder->SetVisibility(Combat.bShowState
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (!bDesignerTreeBound)
		{
			SetSlotPos(CombatStateBorder, FVector2D(16.0f * S, -138.0f * S));
		}
	}
	if (CombatStateText)
	{
		CombatStateText->SetText(Combat.StateText);
		SetTextColor(CombatStateText, Combat.StateColor);
	}
}
void UCWHUDRootWidget::RefreshEnemyBar(const FCWHUDStatusViewModel& ViewModel, float ViewW, float S)
{
	(void)ViewW;
	if (!EnemyCanvas)
	{
		return;
	}
	const FCWHUDEnemyBarViewModel& Enemy = ViewModel.EnemyBar;
	if (!Enemy.bVisible)
	{
		EnemyCanvas->SetVisibility(ESlateVisibility::Collapsed);
		bLastEnemyVisible = false;
		return;
	}

	if (bDesignerTreeBound)
	{
		if (UCanvasPanelSlot* HpFillSlot = EnemyHpFill ? Cast<UCanvasPanelSlot>(EnemyHpFill->Slot) : nullptr)
		{
			FVector2D Size = HpFillSlot->GetSize();
			Size.X = DesignEnemyHpWidth * FMath::Clamp(Enemy.HealthPercent, 0.0f, 1.0f);
			HpFillSlot->SetSize(Size);
		}
	}
	else
	{
		SetSlotPosSize(EnemyHpBg, FVector2D::ZeroVector, FVector2D(280.0f * S, 14.0f * S));
		SetSlotPosSize(EnemyHpFill, FVector2D::ZeroVector,
			FVector2D(280.0f * S * Enemy.HealthPercent, 14.0f * S));
		SetSlotPosSize(EnemyText, FVector2D(6.0f * S, -1.0f * S), FVector2D(268.0f * S, 16.0f * S));
	}
	SetImageTint(EnemyHpFill, Enemy.HealthColor);
	if (EnemyText) { EnemyText->SetText(Enemy.NameText); }

	if (EnemyPoiseBg)
	{
		EnemyPoiseBg->SetVisibility(Enemy.bHasPoise
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (EnemyPoiseFill)
	{
		EnemyPoiseFill->SetVisibility(Enemy.bHasPoise
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (Enemy.bHasPoise)
	{
		if (bDesignerTreeBound)
		{
			if (UCanvasPanelSlot* PoiseFillSlot = EnemyPoiseFill ? Cast<UCanvasPanelSlot>(EnemyPoiseFill->Slot) : nullptr)
			{
				FVector2D Size = PoiseFillSlot->GetSize();
				Size.X = DesignEnemyPoiseWidth * FMath::Clamp(Enemy.PoisePercent, 0.0f, 1.0f);
				PoiseFillSlot->SetSize(Size);
			}
		}
		else
		{
			SetSlotPosSize(EnemyPoiseBg, FVector2D(0.0f, 16.0f * S), FVector2D(280.0f * S, 7.0f * S));
			SetSlotPosSize(EnemyPoiseFill, FVector2D(0.0f, 16.0f * S),
				FVector2D(280.0f * S * Enemy.PoisePercent, 7.0f * S));
		}
	}
	EnemyCanvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	bLastEnemyVisible = true;
}
void UCWHUDRootWidget::RefreshLockOn(const FCWHUDStatusViewModel& ViewModel, float S)
{
	if (!LockOnCanvas)
	{
		return;
	}
	const FCWHUDLockOnViewModel& LockOn = ViewModel.LockOn;
	if (!LockOn.bVisible)
	{
		LockOnCanvas->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	LockOnCanvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (bDesignerTreeBound)
	{
		SetSlotPos(LockOnCanvas,
			FVector2D(LockOn.ScreenPosition.X - 50.0f * S, LockOn.ScreenPosition.Y - 30.0f * S));
	}
	else
	{
		SetSlotPosSize(LockOnCanvas,
			FVector2D(LockOn.ScreenPosition.X - 50.0f * S, LockOn.ScreenPosition.Y - 30.0f * S),
			FVector2D(100.0f * S, 60.0f * S));
		SetSlotPosSize(LockOnImage, FVector2D(38.0f * S, 22.0f * S), FVector2D(24.0f * S, 24.0f * S));
		SetSlotPosSize(LockOnText, FVector2D(0.0f, 2.0f * S), FVector2D(100.0f * S, 16.0f * S));
	}
}
void UCWHUDRootWidget::RefreshFloatingDamage(
	const FCWHUDStatusViewModel& ViewModel, float S, bool bAdvanceLife)
{
	if (!bAdvanceLife)
	{
		for (TObjectPtr<UTextBlock>& Text : FloatingDamageTexts)
		{
			if (Text) { Text->SetVisibility(ESlateVisibility::Collapsed); }
		}
		return;
	}

	int32 Used = 0;
	const TArray<FCWHUDFloatingDamageViewModel>& Damages = ViewModel.FloatingDamages;
	for (int32 Index = 0; Index < Damages.Num() && Used < FloatingDamageTexts.Num(); ++Index)
	{
		const FCWHUDFloatingDamageViewModel& Damage = Damages[Index];
		UTextBlock* Text = FloatingDamageTexts[Used];
		if (Text)
		{
			Text->SetText(Damage.Text);
			SetTextColor(Text, Damage.Color);
			Text->SetRenderOpacity(Damage.Opacity);
			SetFontSize(Text, (Damage.bCritical ? 21.0f : 17.0f) * S);
			Text->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			SetSlotPos(Text, Damage.ScreenPosition);
		}
		++Used;
	}
	for (int32 Index = Used; Index < FloatingDamageTexts.Num(); ++Index)
	{
		if (FloatingDamageTexts[Index])
		{
			FloatingDamageTexts[Index]->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}
void UCWHUDRootWidget::RefreshOverheadBarks(
	const FCWHUDStatusViewModel& ViewModel, float ViewW, float ViewH, float S)
{
	(void)ViewW;
	(void)ViewH;
	const bool bUseCustomBarkWidgets = CustomOverheadBarkWidgets.Num() > 0;
	const TArray<FCWHUDBarkPlacementViewModel>& Barks = ViewModel.Barks;
	int32 Used = 0;

	for (int32 Index = 0; Index < Barks.Num(); ++Index)
	{
		const FCWHUDBarkPlacementViewModel& Item = Barks[Index];
		const FCWBarkViewModel& Bark = Item.Presentation;
		if (bUseCustomBarkWidgets)
		{
			if (Used < CustomOverheadBarkWidgets.Num())
			{
				if (UCWOverheadBarkWidget* BarkWidget = CustomOverheadBarkWidgets[Used])
				{
					BarkWidget->ApplyViewModel(Bark);
					BarkWidget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
					SetSlotPos(BarkWidget, Item.Position);
				}
				++Used;
			}
			continue;
		}

		if (Used >= OverheadBarkWidgets.Num())
		{
			break;
		}
		FOverheadBarkWidgets& Entry = OverheadBarkWidgets[Used];
		Entry.SpeakerText->SetText(Bark.Speaker);
		SetTextColor(Entry.SpeakerText, Bark.AccentColor);
		SetFontSize(Entry.SpeakerText, 11.0f * S);
		Entry.BodyText->SetText(Bark.Message);
		SetTextColor(Entry.BodyText, CWUITheme::TextPrimary);
		SetFontSize(Entry.BodyText, 13.0f * S);
		Entry.ContentBox->SetMaxDesiredWidth(Bark.MaxWidth);
		Entry.StripBox->SetMinDesiredHeight(34.0f * S);
		SetImageTint(Entry.Strip, Bark.AccentColor);
		Entry.Root->SetRenderOpacity(Bark.Opacity);
		Entry.Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		SetSlotPos(Entry.Root, Item.Position);
		SetTextColor(Entry.TailGlyph, Bark.AccentColor);
		SetFontSize(Entry.TailGlyph, 11.0f * S);
		Entry.TailGlyph->SetRenderOpacity(Bark.Opacity);
		Entry.TailGlyph->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		SetSlotPos(Entry.TailGlyph, FVector2D(Item.Position.X, Item.Position.Y + 8.0f * S));
		++Used;
	}

	if (bUseCustomBarkWidgets)
	{
		for (int32 Index = Used; Index < CustomOverheadBarkWidgets.Num(); ++Index)
		{
			if (CustomOverheadBarkWidgets[Index])
			{
				CustomOverheadBarkWidgets[Index]->SetVisibility(ESlateVisibility::Collapsed);
			}
		}
	}
	else
	{
		for (int32 Index = Used; Index < OverheadBarkWidgets.Num(); ++Index)
		{
			OverheadBarkWidgets[Index].Root->SetVisibility(ESlateVisibility::Collapsed);
			OverheadBarkWidgets[Index].TailGlyph->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

void UCWHUDRootWidget::RefreshNotifications(
	const FCWHUDStatusViewModel& ViewModel, float ViewW, float S)
{
	int32 Used = 0;
	const TArray<FCWHUDNotificationViewModel>& Notifications = ViewModel.Notifications;
	for (int32 Index = 0; Index < Notifications.Num() && Used < NotificationWidgets.Num(); ++Index)
	{
		FNotificationWidgets& Entry = NotificationWidgets[Used];
		const FCWHUDNotificationViewModel& Notification = Notifications[Index];
		if (Entry.Root)
		{
			Entry.Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			Entry.Root->SetRenderOpacity(Notification.Opacity);
		}
		if (Entry.Text)
		{
			Entry.Text->SetText(Notification.Text);
			SetTextColor(Entry.Text, CWUITheme::TextPrimary);
			if (!bDesignerTreeBound)
			{
				SetFontSize(Entry.Text, 14.0f * S);
			}
		}
		if (!bDesignerTreeBound)
		{
			if (Entry.StripBox) { Entry.StripBox->SetHeightOverride(30.0f * S); }
			if (Entry.TextBox) { Entry.TextBox->SetWidthOverride(FMath::Clamp(470.0f * S, 300.0f, ViewW - 120.0f)); }
		}
		SetImageTint(Entry.Strip, Notification.Color);
		++Used;
	}
	for (int32 Index = Used; Index < NotificationWidgets.Num(); ++Index)
	{
		if (NotificationWidgets[Index].Root)
		{
			NotificationWidgets[Index].Root->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	LastNotificationCount = Notifications.Num();
}
void UCWHUDRootWidget::RefreshControlsHelp(const FCWHUDStatusViewModel& ViewModel)
{
	if (ControlsBorder)
	{
		ControlsBorder->SetVisibility(ViewModel.bShowControlsHelp
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
}
