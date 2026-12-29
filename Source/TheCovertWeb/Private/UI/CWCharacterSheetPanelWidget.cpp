// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWCharacterSheetPanelWidget.h"

#include "Animation/WidgetAnimation.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Engine/Texture2D.h"
#include "UI/CWCharacterSheetRowWidgets.h"
#include "UI/CWUIKitSubsystem.h"
#include "UI/CWUITheme.h"

UCWCharacterSheetPanelWidget::UCWCharacterSheetPanelWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWCharacterSheetPanelWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (DossierHeader)
	{
		DossierHeader->OnTabSelected.AddUniqueDynamic(this, &UCWCharacterSheetPanelWidget::HandleDossierTabSelected);
		DossierHeader->OnCloseClicked.AddUniqueDynamic(this, &UCWCharacterSheetPanelWidget::HandleCloseClicked);
	}

	CollectRows();
}

void UCWCharacterSheetPanelWidget::CollectRows()
{
	AttributeRows.Reset();
	SkillRows.Reset();
	if (!WidgetTree)
	{
		return;
	}

	for (int32 RowIdx = 0; RowIdx < MaxStatRows; ++RowIdx)
	{
		if (UCWAttributeRowWidget* Row = Cast<UCWAttributeRowWidget>(
			WidgetTree->FindWidget(FName(*FString::Printf(TEXT("StatRow%d"), RowIdx)))))
		{
			Row->OnPlusClicked.AddUniqueDynamic(this, &UCWCharacterSheetPanelWidget::HandleStatPlusClicked);
			AttributeRows.Add(Row);
		}
	}
	if (AttributeRows.Num() == 0 && AttributeListBox)
	{
		for (UWidget* Child : AttributeListBox->GetAllChildren())
		{
			if (UCWAttributeRowWidget* Row = Cast<UCWAttributeRowWidget>(Child))
			{
				Row->OnPlusClicked.AddUniqueDynamic(this, &UCWCharacterSheetPanelWidget::HandleStatPlusClicked);
				AttributeRows.Add(Row);
			}
		}
	}

	for (int32 RowIdx = 0; RowIdx < MaxSkillRows; ++RowIdx)
	{
		if (UCWSkillRowWidget* Row = Cast<UCWSkillRowWidget>(
			WidgetTree->FindWidget(FName(*FString::Printf(TEXT("SkillRow%d"), RowIdx)))))
		{
			Row->OnPlusClicked.AddUniqueDynamic(this, &UCWCharacterSheetPanelWidget::HandleSkillPlusClicked);
			SkillRows.Add(Row);
		}
	}
	if (SkillRows.Num() == 0 && SkillListBox)
	{
		for (UWidget* Child : SkillListBox->GetAllChildren())
		{
			if (UCWSkillRowWidget* Row = Cast<UCWSkillRowWidget>(Child))
			{
				Row->OnPlusClicked.AddUniqueDynamic(this, &UCWCharacterSheetPanelWidget::HandleSkillPlusClicked);
				SkillRows.Add(Row);
			}
		}
	}
}

void UCWCharacterSheetPanelWidget::ApplyViewModel(const FCWCharacterSheetViewModel& ViewModel, bool bShow)
{
	const bool bVisible = bShow && ViewModel.bHasData;
	SetVisibility(bVisible ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);

	if (!bVisible)
	{
		bWasVisible = false;
		return;
	}

	if (!bWasVisible && Anim_OpenFade)
	{
		PlayAnimation(Anim_OpenFade);
	}
	bWasVisible = true;

	if (DossierHeader)
	{
		DossierHeader->ApplyHeader(
			FText::FromString(TEXT("THE COVERT WEB // 角色档案")),
			ECWDossierTab::Character,
			ViewModel.CoinsText,
			CWUITheme::GoldTitle,
			FText::FromString(TEXT("关闭")));
	}

	if (NameText) { NameText->SetText(ViewModel.NameText); }
	if (ClassText) { ClassText->SetText(ViewModel.ClassText); }
	if (LevelText) { LevelText->SetText(ViewModel.LevelText); }
	if (ReputationTitleText)
	{
		ReputationTitleText->SetText(ViewModel.ReputationTitle);
		ReputationTitleText->SetColorAndOpacity(FSlateColor(ViewModel.ReputationTitleColor));
	}
	if (ReputationBodyText) { ReputationBodyText->SetText(ViewModel.ReputationBody); }
	if (TraitText)
	{
		TraitText->SetText(ViewModel.TraitText);
		TraitText->SetColorAndOpacity(FSlateColor(ViewModel.TraitColor));
	}
	if (FooterText) { FooterText->SetText(ViewModel.FooterText); }
	if (AttributePointsText)
	{
		const int32 Pts = ViewModel.Progression.UnassignedStatPoints;
		AttributePointsText->SetText(FText::FromString(FString::Printf(TEXT("剩余属性点：%d"), Pts)));
		AttributePointsText->SetColorAndOpacity(FSlateColor(Pts > 0 ? CWUITheme::GoldTitle : CWUITheme::TextSecondary));
	}
	if (SkillPointsText)
	{
		const int32 Pts = ViewModel.Progression.UnassignedSkillPoints;
		SkillPointsText->SetText(FText::FromString(FString::Printf(TEXT("剩余技能点：%d"), Pts)));
		SkillPointsText->SetColorAndOpacity(FSlateColor(Pts > 0 ? CWUITheme::GoldTitle : CWUITheme::TextSecondary));
	}

	if (UCWUIKitSubsystem* UIKit = UCWUIKitSubsystem::Get(this))
	{
		auto ApplyImageId = [UIKit](UImage* Target, FName AssetId)
		{
			if (!Target || AssetId.IsNone())
			{
				return;
			}
			if (UTexture2D* Tex = UIKit->Resolve(AssetId))
			{
				FSlateBrush Brush = Target->GetBrush();
				Brush.SetResourceObject(Tex);
				Brush.TintColor = FSlateColor(FLinearColor::White);
				Target->SetBrush(Brush);
			}
		};
		ApplyImageId(PortraitImage, ViewModel.PortraitAssetId);
		ApplyImageId(FactionIcon, ViewModel.FactionAssetId);
	}

	for (int32 RowIdx = 0; RowIdx < AttributeRows.Num(); ++RowIdx)
	{
		if (UCWAttributeRowWidget* Row = AttributeRows[RowIdx].Get())
		{
			if (ViewModel.Attributes.IsValidIndex(RowIdx))
			{
				Row->ApplyViewModel(ViewModel.Attributes[RowIdx], true);
			}
			else
			{
				FCWAttributeUIData Empty;
				Row->ApplyViewModel(Empty, false);
			}
		}
	}

	for (int32 RowIdx = 0; RowIdx < SkillRows.Num(); ++RowIdx)
	{
		if (UCWSkillRowWidget* Row = SkillRows[RowIdx].Get())
		{
			if (ViewModel.Skills.IsValidIndex(RowIdx))
			{
				Row->ApplyViewModel(ViewModel.Skills[RowIdx], true);
			}
			else
			{
				FCWSkillUIData Empty;
				Row->ApplyViewModel(Empty, false);
			}
		}
	}
}

void UCWCharacterSheetPanelWidget::HandleDossierTabSelected(ECWDossierTab SelectedTab)
{
	if (SelectedTab == ECWDossierTab::Inventory)
	{
		OnCharacterSheetAction.Broadcast(ECWCharacterSheetPanelAction::SwitchToInventory, NAME_None);
	}
	else if (SelectedTab == ECWDossierTab::QuestLog)
	{
		OnCharacterSheetAction.Broadcast(ECWCharacterSheetPanelAction::OpenQuestLog, NAME_None);
	}
	else if (SelectedTab == ECWDossierTab::Map)
	{
		OnCharacterSheetAction.Broadcast(ECWCharacterSheetPanelAction::OpenMap, NAME_None);
	}
}

void UCWCharacterSheetPanelWidget::HandleCloseClicked()
{
	OnCharacterSheetAction.Broadcast(ECWCharacterSheetPanelAction::Close, NAME_None);
}

void UCWCharacterSheetPanelWidget::HandleStatPlusClicked(FName TargetName)
{
	if (!TargetName.IsNone())
	{
		OnCharacterSheetAction.Broadcast(ECWCharacterSheetPanelAction::AllocateStat, TargetName);
	}
}

void UCWCharacterSheetPanelWidget::HandleSkillPlusClicked(FName TargetName)
{
	if (!TargetName.IsNone())
	{
		OnCharacterSheetAction.Broadcast(ECWCharacterSheetPanelAction::AllocateSkill, TargetName);
	}
}
