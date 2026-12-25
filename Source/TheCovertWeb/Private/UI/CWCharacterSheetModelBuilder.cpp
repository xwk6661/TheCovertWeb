// Copyright TheCovertWeb Project. All Rights Reserved.

#include "CWCharacterSheetModelBuilder.h"

#include "Simulation/CWSpecialStatsComponent.h"
#include "UI/CWUIKitMap.h"
#include "UI/CWUITheme.h"

namespace CWCharacterSheetModelBuilder
{
	void Fill(
		const UCWSpecialStatsComponent* Stats,
		int32 BountyAmount,
		int32 CoinsAmount,
		const FString& EvidenceStatusLine,
		bool bHasConfirmedEvidence,
		bool bExonerated,
		FCWCharacterSheetViewModel& OutModel)
	{
		if (!Stats)
		{
			return;
		}

		OutModel.bHasData = true;
		OutModel.Attributes.Reset();
		OutModel.Skills.Reset();

		const bool bHasStatPoints = Stats->UnassignedStatPoints > 0;
		const TCHAR AttrCodes[] = { TEXT('S'), TEXT('P'), TEXT('E'), TEXT('C'), TEXT('I'), TEXT('A'), TEXT('L') };
		struct FAttrMeta
		{
			FName Key;
			FText Name;
			int32 Value;
			FText Description;
		};
		const FAttrMeta AttrMeta[] = {
			{ FName(TEXT("Strength")), FText::FromString(TEXT("力量 (Strength)")), Stats->Strength,
			  FText::FromString(FString::Printf(TEXT("近战伤害 +%.0f | 负重 %.0f kg"),
				  Stats->GetMeleeDamage(), Stats->GetMaxCarryWeight())) },
			{ FName(TEXT("Perception")), FText::FromString(TEXT("感知 (Perception)")), Stats->Perception,
			  FText::FromString(TEXT("视听侦测 & 伪证识破")) },
			{ FName(TEXT("Endurance")), FText::FromString(TEXT("耐力 (Endurance)")), Stats->Endurance,
			  FText::FromString(FString::Printf(TEXT("生命上限 %.0f HP"), Stats->GetMaxHealth())) },
			{ FName(TEXT("Charisma")), FText::FromString(TEXT("魅力 (Charisma)")), Stats->Charisma,
			  FText::FromString(FString::Printf(TEXT("口才 %d | 议价 %d"), Stats->GetSpeech(), Stats->GetBarter())) },
			{ FName(TEXT("Intelligence")), FText::FromString(TEXT("智力 (Intelligence)")), Stats->Intelligence,
			  FText::FromString(TEXT("因果推演 & 毒理检验")) },
			{ FName(TEXT("Agility")), FText::FromString(TEXT("敏捷 (Agility)")), Stats->Agility,
			  FText::FromString(FString::Printf(TEXT("体力上限 %.0f AP | 潜行 %d"),
				  Stats->GetMaxActionPoints(), Stats->GetSneak())) },
			{ FName(TEXT("Luck")), FText::FromString(TEXT("幸运 (Luck)")), Stats->Luck,
			  FText::FromString(FString::Printf(TEXT("暴击率 %.1f%%"), Stats->GetCriticalChance())) }
		};
		OutModel.Attributes.Reserve(UE_ARRAY_COUNT(AttrMeta));
		for (const FAttrMeta& Meta : AttrMeta)
		{
			FCWAttributeUIData Attr;
			Attr.AttributeName = Meta.Key;
			Attr.DisplayName = Meta.Name;
			Attr.CurrentValue = Meta.Value;
			Attr.bCanIncrease = bHasStatPoints && Meta.Value < 10;
			Attr.Description = Meta.Description;
			const int32 AttrIndex = OutModel.Attributes.Num();
			Attr.IconAssetId = CWUIKitMap::AttributeIcon(
				AttrCodes[FMath::Clamp(AttrIndex, 0, UE_ARRAY_COUNT(AttrCodes) - 1)]);
			OutModel.Attributes.Add(Attr);
		}
		if (OutModel.Attributes.IsValidIndex(0))
		{
			OutModel.Attributes[0].EffectText = FText::FromString(FString::Printf(
				TEXT("近战伤害+%.0f · 负重上限%.0fkg"), Stats->GetMeleeDamage(), Stats->GetMaxCarryWeight()));
		}
		if (OutModel.Attributes.IsValidIndex(1))
		{
			OutModel.Attributes[1].EffectText = FText::FromString(TEXT("侦测敏锐度 · 识破伪证与暗门细节"));
		}
		if (OutModel.Attributes.IsValidIndex(2))
		{
			OutModel.Attributes[2].EffectText = FText::FromString(FString::Printf(
				TEXT("生命上限 %.0f · 抗击打韧性"), Stats->GetMaxHealth()));
		}
		if (OutModel.Attributes.IsValidIndex(3))
		{
			OutModel.Attributes[3].EffectText = FText::FromString(FString::Printf(
				TEXT("口才加成 · 议价 %d · 对话威望"), Stats->GetBarter()));
		}
		if (OutModel.Attributes.IsValidIndex(4))
		{
			OutModel.Attributes[4].EffectText = FText::FromString(TEXT("因果推演 · 自主化验剧毒与破译密文"));
		}
		if (OutModel.Attributes.IsValidIndex(5))
		{
			OutModel.Attributes[5].EffectText = FText::FromString(FString::Printf(
				TEXT("行动力 %.0f AP · 潜行 %d"), Stats->GetMaxActionPoints(), Stats->GetSneak()));
		}
		if (OutModel.Attributes.IsValidIndex(6))
		{
			OutModel.Attributes[6].EffectText = FText::FromString(FString::Printf(
				TEXT("暴击几率 %.1f%% · 偷窃/投骰运气"), Stats->GetCriticalChance()));
		}

		const bool bHasSkillPoints = Stats->UnassignedSkillPoints > 0;
		const TPair<FName, const TCHAR*> SkillMeta[] = {
			{ FName(TEXT("Speech")), TEXT("口才 (Speech)") },
			{ FName(TEXT("Barter")), TEXT("议价 (Barter)") },
			{ FName(TEXT("Sneak")), TEXT("潜行 (Sneak)") },
			{ FName(TEXT("Lockpick")), TEXT("开锁 (Lockpick)") },
			{ FName(TEXT("Sleight")), TEXT("妙手 (Sleight)") },
			{ FName(TEXT("Melee")), TEXT("近战 (Melee)") },
			{ FName(TEXT("Observation")), TEXT("侦测 (Observation)") }
		};
		OutModel.Skills.Reserve(UE_ARRAY_COUNT(SkillMeta));
		for (const TPair<FName, const TCHAR*>& Entry : SkillMeta)
		{
			FCWSkillUIData Skill;
			Skill.SkillName = Entry.Key;
			Skill.DisplayName = FText::FromString(Entry.Value);
			Skill.CurrentValue = Stats->GetDerivedSkill(Entry.Key);
			Skill.bCanIncrease = bHasSkillPoints && Skill.CurrentValue < 100;
			Skill.FormulaText = FText::FromString(TEXT("属性修正 + 技能点分配"));
			Skill.IconAssetId = CWUIKitMap::SkillIcon(Entry.Key.ToString());
			OutModel.Skills.Add(Skill);
		}

		OutModel.Progression.Level = Stats->CharacterLevel;
		OutModel.Progression.CurrentXP = Stats->CurrentXP;
		OutModel.Progression.MaxXPForNextLevel = Stats->CharacterLevel * 100;
		OutModel.Progression.UnassignedStatPoints = Stats->UnassignedStatPoints;
		OutModel.Progression.UnassignedSkillPoints = Stats->UnassignedSkillPoints;
		OutModel.Progression.CurrentHealth = Stats->CurrentHealth;
		OutModel.Progression.MaxHealth = Stats->GetMaxHealth();
		OutModel.Progression.CurrentActionPoints = Stats->CurrentActionPoints;
		OutModel.Progression.MaxActionPoints = Stats->GetMaxActionPoints();
		OutModel.Progression.CurrentCarryWeight = Stats->CurrentCarryWeight;
		OutModel.Progression.MaxCarryWeight = Stats->GetMaxCarryWeight();
		OutModel.Progression.bIsOverencumbered = Stats->IsOverencumbered();
		OutModel.Progression.BountyAmount = BountyAmount;

		const int32 MaxXP = FMath::Max(100, Stats->CharacterLevel * 100);
		OutModel.NameText = FText::FromString(TEXT("无名旅人"));
		OutModel.ClassText = FText::FromString(FString::Printf(
			TEXT("经验 %d / %d"), Stats->CurrentXP, MaxXP));
		OutModel.CoinsText = FText::FromString(FString::Printf(TEXT("随身银币: %d 枚"), CoinsAmount));
		OutModel.LevelText = FText::FromString(FString::Printf(
			TEXT("LV.%d  调查者"), Stats->CharacterLevel));
		OutModel.PortraitAssetId = CWUIKitMap::PortraitForPlayer();
		OutModel.FactionAssetId = FName(TEXT("UI_Fac_Neutral"));

		const float VitalValues[3] = {
			Stats->CurrentHealth, Stats->CurrentActionPoints, Stats->CurrentCarryWeight
		};
		const float VitalMax[3] = {
			Stats->GetMaxHealth(), Stats->GetMaxActionPoints(), Stats->GetMaxCarryWeight()
		};
		const TCHAR* VitalLabels[3] = {
			TEXT("生命值 (HP)"), TEXT("行动力 / 耐力 (AP)"), TEXT("行囊负重")
		};
		const TCHAR* VitalUnits[3] = { TEXT(""), TEXT(""), TEXT("kg") };
		const FName VitalIcons[3] = {
			CWUIKitMap::VitalIcon(TEXT("HP")),
			CWUIKitMap::VitalIcon(TEXT("AP")),
			CWUIKitMap::VitalIcon(TEXT("Carry"))
		};
		const FLinearColor VitalColors[3] = {
			CWUITheme::VitalHP,
			CWUITheme::VitalAP,
			Stats->IsOverencumbered() ? CWUITheme::VitalDanger : CWUITheme::VitalCarry
		};
		OutModel.Vitals.Reset();
		for (int32 Index = 0; Index < 3; ++Index)
		{
			FCWCharacterVitalUIData Vital;
			Vital.Label = FText::FromString(VitalLabels[Index]);
			Vital.ValueText = FText::FromString(FString::Printf(
				TEXT("%.0f / %.0f %s"), VitalValues[Index], VitalMax[Index], VitalUnits[Index]));
			Vital.Ratio = FMath::Clamp(VitalValues[Index] / FMath::Max(1.0f, VitalMax[Index]), 0.0f, 1.0f);
			Vital.Color = VitalColors[Index];
			Vital.IconAssetId = VitalIcons[Index];
			OutModel.Vitals.Add(Vital);
		}

		OutModel.CombatLines.Reset();
		FCWCharacterCombatLineUIData MeleeLine;
		MeleeLine.Text = FText::FromString(FString::Printf(
			TEXT("• 徒手/近战基础伤害:  %.0f"), Stats->GetMeleeDamage()));
		MeleeLine.Color = CWUITheme::TextPrimary;
		OutModel.CombatLines.Add(MeleeLine);
		FCWCharacterCombatLineUIData CritLine;
		CritLine.Text = FText::FromString(FString::Printf(
			TEXT("• 会心暴击几率 (Luck): %.1f%%"), Stats->GetCriticalChance()));
		CritLine.Color = CWUITheme::TextPrimary;
		OutModel.CombatLines.Add(CritLine);
		FCWCharacterCombatLineUIData MobilityLine;
		MobilityLine.Text = FText::FromString(Stats->IsOverencumbered()
			? TEXT("• 机动状态: 超重迟缓 (禁止冲刺跳跃)")
			: TEXT("• 机动状态: 身轻如燕 (可翻滚疾奔)"));
		MobilityLine.Color = Stats->IsOverencumbered() ? CWUITheme::VitalDanger : CWUITheme::VitalAP;
		OutModel.CombatLines.Add(MobilityLine);

		OutModel.bWanted = BountyAmount > 0;
		OutModel.ReputationTitle = FText::FromString(OutModel.bWanted
			? TEXT("通缉警示 · 法网追查") : TEXT("地区声誉 · 清白良民"));
		OutModel.ReputationBody = FText::FromString(OutModel.bWanted
			? FString::Printf(TEXT("当前悬赏金：%d 枚银币（遇卫兵易被盘查）"), BountyAmount)
			: TEXT("无公开通缉悬赏，可自由通行公共区域。"));
		OutModel.ReputationBoxAssetId = OutModel.bWanted
			? FName(TEXT("UI_Box_AlertRed")) : FName(TEXT("UI_Box_InfoCyan"));
		OutModel.ReputationBackgroundColor = OutModel.bWanted
			? FLinearColor(0.22f, 0.05f, 0.06f, 0.90f)
			: FLinearColor(0.05f, 0.11f, 0.14f, 0.90f);
		OutModel.ReputationTitleColor = OutModel.bWanted
			? CWUITheme::VitalDanger : CWUITheme::GoldTitle;

		FString PerkLine = EvidenceStatusLine;
		if (bExonerated)
		{
			PerkLine = PerkLine.IsEmpty()
				? TEXT("✔ [特许通行]")
				: (PerkLine + TEXT("   ✔ [特许通行]"));
		}
		if (PerkLine.IsEmpty())
		{
			PerkLine = TEXT("• 暂无特殊通缉豁免或查证标记");
		}
		OutModel.TraitText = FText::FromString(PerkLine);
		OutModel.TraitColor = (bHasConfirmedEvidence || bExonerated) ? CWUITheme::VitalAP : CWUITheme::TextSecondary;
		OutModel.FooterText = FText::FromString(
			TEXT("[K] 关闭档案  ·  [I] 打开行囊  ·  [ESC] 返回游戏"));
	}
}
