// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Simulation/CWCausalOntologyLibrary.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Interaction/CWActionRuleSetDataAsset.h"
#include "Dialogue/CWTextAssembler.h"
#include "Core/CWGameplayTypes.h"
#include "UObject/Package.h"

TArray<ECWCausalProperty> UCWCausalOntologyLibrary::GetEntityProperties(FName EntityID)
{
	TArray<ECWCausalProperty> Props;
	if (EntityID.IsNone() || EntityID == FName(TEXT("None")))
	{
		return Props;
	}

	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get())
	{
		Props = Registry->GetEntityProperties(EntityID);
		if (Props.Num() > 0)
		{
			return Props;
		}
	}

	// 通用语义前缀兜底（供未加载内容包时的轻量单元测试使用）
	if (EntityID == FName(TEXT("Item_Silver_Candlestick")))
	{
		Props.Append({ ECWCausalProperty::HighValue, ECWCausalProperty::Contraband, ECWCausalProperty::IncriminatingEvidence });
	}
	else if (EntityID == FName(TEXT("Item_DebtNote")) || EntityID == FName(TEXT("Clue_Secret_Ledger")))
	{
		Props.Append({ ECWCausalProperty::IncriminatingEvidence, ECWCausalProperty::BlackmailLeverage });
	}
	else if (EntityID == FName(TEXT("Item_PassagePermit")) || EntityID == FName(TEXT("Item_RoyalPass")))
	{
		Props.Append({ ECWCausalProperty::OfficialSeal });
	}
	else if (EntityID == FName(TEXT("Item_LockpickSet")) || EntityID == FName(TEXT("Item_Lockpick")))
	{
		Props.Append({ ECWCausalProperty::LockpickTool, ECWCausalProperty::Contraband });
	}
	else if (EntityID == FName(TEXT("Item_PlayerCoins")) || EntityID == FName(TEXT("Item_GoldCoin")) || EntityID == FName(TEXT("Currency_Coin")))
	{
		Props.Append({ ECWCausalProperty::Currency });
	}
	else if (EntityID.ToString().Contains(TEXT("Key")))
	{
		Props.Append({ ECWCausalProperty::Key });
	}
	return Props;
}

bool UCWCausalOntologyLibrary::HasCausalProperty(FName EntityID, ECWCausalProperty Property)
{
	return GetEntityProperties(EntityID).Contains(Property);
}

bool UCWCausalOntologyLibrary::IsContrabandOrIncriminating(FName ItemID, bool bIsPlanted)
{
	if (bIsPlanted)
	{
		return true;
	}
	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get())
	{
		if (Registry->IsContrabandItem(ItemID))
		{
			return true;
		}
	}
	return HasCausalProperty(ItemID, ECWCausalProperty::Contraband) ||
		HasCausalProperty(ItemID, ECWCausalProperty::Toxic) ||
		ItemID == FName(TEXT("Item_Silver_Candlestick"));
}

FString UCWCausalOntologyLibrary::PropertyToTagString(ECWCausalProperty Property)
{
	switch (Property)
	{
	case ECWCausalProperty::Toxic: return TEXT("Prop.Toxic");
	case ECWCausalProperty::UnknownSubstance: return TEXT("Prop.UnknownSubstance");
	case ECWCausalProperty::Contraband: return TEXT("Prop.Contraband");
	case ECWCausalProperty::OfficialSeal: return TEXT("Prop.OfficialSeal");
	case ECWCausalProperty::Fake: return TEXT("Prop.Fake");
	case ECWCausalProperty::Decoy: return TEXT("Prop.Decoy");
	case ECWCausalProperty::BlackmailLeverage: return TEXT("Prop.BlackmailLeverage");
	case ECWCausalProperty::Currency: return TEXT("Prop.Currency");
	case ECWCausalProperty::LockpickTool: return TEXT("Prop.LockpickTool");
	case ECWCausalProperty::Key: return TEXT("Prop.Key");
	case ECWCausalProperty::IncriminatingEvidence: return TEXT("Prop.IncriminatingEvidence");
	case ECWCausalProperty::HighValue: return TEXT("Prop.HighValue");
	case ECWCausalProperty::Confession: return TEXT("Prop.Confession");
	case ECWCausalProperty::SmugglingRecord: return TEXT("Prop.SmugglingRecord");
	case ECWCausalProperty::MedicalRecord: return TEXT("Prop.MedicalRecord");
	case ECWCausalProperty::CorpseLink: return TEXT("Prop.CorpseLink");
	default: return TEXT("Prop.Unknown");
	}
}

FString UCWCausalOntologyLibrary::CapabilityToTagString(ECWNPCCapability Capability)
{
	switch (Capability)
	{
	case ECWNPCCapability::EnforceLaw: return TEXT("Cap.EnforceLaw");
	case ECWNPCCapability::AnalyzeSubstance: return TEXT("Cap.AnalyzeSubstance");
	case ECWNPCCapability::ForgeDocument: return TEXT("Cap.ForgeDocument");
	case ECWNPCCapability::TradeTools: return TEXT("Cap.TradeTools");
	case ECWNPCCapability::UnlockAccess: return TEXT("Cap.UnlockAccess");
	case ECWNPCCapability::BlackmailTarget: return TEXT("Cap.BlackmailTarget");
	case ECWNPCCapability::HostileRival: return TEXT("Cap.HostileRival");
	default: return TEXT("Cap.None");
	}
}

FString UCWCausalOntologyLibrary::DescribeEntityOntology(FName EntityID)
{
	const TArray<ECWCausalProperty> Props = GetEntityProperties(EntityID);
	if (Props.Num() == 0)
	{
		return TEXT("General");
	}
	TArray<FString> Parts;
	for (ECWCausalProperty P : Props)
	{
		Parts.Add(PropertyToTagString(P));
	}
	return FString::Join(Parts, TEXT(","));
}

TArray<ECWNPCCapability> UCWCausalOntologyLibrary::GetNPCCapabilities(FName NPCID)
{
	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get())
	{
		TArray<ECWNPCCapability> RegCaps = Registry->GetNPCCapabilities(NPCID);
		if (RegCaps.Num() > 0)
		{
			return RegCaps;
		}
	}

	TArray<ECWNPCCapability> Caps;
	if (NPCID.ToString().StartsWith(TEXT("Guard_")))
	{
		Caps.Append({ ECWNPCCapability::EnforceLaw, ECWNPCCapability::UnlockAccess });
	}
	return Caps;
}

bool UCWCausalOntologyLibrary::HasNPCCapability(FName NPCID, ECWNPCCapability Capability)
{
	return GetNPCCapabilities(NPCID).Contains(Capability);
}

TArray<ECWNPCCapability> UCWCausalOntologyLibrary::GetEffectiveNPCCapabilities(
	FName NPCID,
	const UCWActionRuleSetDataAsset* RuleSet)
{
	TArray<ECWNPCCapability> Caps = GetNPCCapabilities(NPCID);
	if (!RuleSet)
	{
		return Caps;
	}

	auto AddCap = [&Caps](ECWNPCCapability Cap)
	{
		Caps.AddUnique(Cap);
	};

	if (RuleSet->IsVerbAllowed(ECWTwoBeatActionType::InspectTarget) ||
		RuleSet->IsVerbAllowed(ECWTwoBeatActionType::EngageHostile))
	{
		AddCap(ECWNPCCapability::EnforceLaw);
	}
	if (RuleSet->IsVerbAllowed(ECWTwoBeatActionType::PerformService))
	{
		AddCap(ECWNPCCapability::AnalyzeSubstance);
	}
	if (RuleSet->IsVerbAllowed(ECWTwoBeatActionType::TransferItem) ||
		RuleSet->ItemOrServiceCoinCost.Num() > 0)
	{
		AddCap(ECWNPCCapability::TradeTools);
	}
	if (RuleSet->IsVerbAllowed(ECWTwoBeatActionType::GrantAccess))
	{
		AddCap(ECWNPCCapability::UnlockAccess);
	}
	return Caps;
}

int32 UCWCausalOntologyLibrary::EvaluateChipRelevanceForCapabilities(
	FName TargetNPCID,
	FName ChipID,
	const UCWActionRuleSetDataAsset* RuleSet)
{
	if (ChipID.IsNone() || ChipID == FName(TEXT("None")))
	{
		return 0;
	}

	const TArray<ECWNPCCapability> Caps = GetEffectiveNPCCapabilities(TargetNPCID, RuleSet);
	const TArray<ECWCausalProperty> Props = GetEntityProperties(ChipID);

	auto HasCap = [&Caps](ECWNPCCapability C) { return Caps.Contains(C); };
	auto HasProp = [&Props](ECWCausalProperty P) { return Props.Contains(P); };

	int32 BestScore = 0;
	auto RaiseScore = [&BestScore](int32 Candidate)
	{
		if (Candidate > BestScore)
		{
			BestScore = Candidate;
		}
	};

	if (HasCap(ECWNPCCapability::EnforceLaw))
	{
		if ((HasProp(ECWCausalProperty::HighValue) && HasProp(ECWCausalProperty::OfficialSeal)) ||
			(HasProp(ECWCausalProperty::Toxic) && HasProp(ECWCausalProperty::IncriminatingEvidence) && !HasProp(ECWCausalProperty::Contraband)))
		{
			RaiseScore(3);
		}
		else if (HasProp(ECWCausalProperty::Toxic) ||
			HasProp(ECWCausalProperty::IncriminatingEvidence) ||
			HasProp(ECWCausalProperty::SmugglingRecord) ||
			HasProp(ECWCausalProperty::CorpseLink) ||
			HasProp(ECWCausalProperty::Fake) ||
			HasProp(ECWCausalProperty::Confession) ||
			HasProp(ECWCausalProperty::Contraband))
		{
			RaiseScore(2);
		}
	}

	if (HasCap(ECWNPCCapability::AnalyzeSubstance))
	{
		if (HasProp(ECWCausalProperty::UnknownSubstance))
		{
			RaiseScore(3);
		}
		else if (HasProp(ECWCausalProperty::Toxic) ||
			HasProp(ECWCausalProperty::MedicalRecord) ||
			HasProp(ECWCausalProperty::CorpseLink))
		{
			RaiseScore(2);
		}
	}

	if (HasCap(ECWNPCCapability::TradeTools))
	{
		if (HasProp(ECWCausalProperty::Currency) ||
			HasProp(ECWCausalProperty::LockpickTool))
		{
			RaiseScore(2);
		}
	}

	if (HasCap(ECWNPCCapability::BlackmailTarget))
	{
		if ((HasProp(ECWCausalProperty::HighValue) && HasProp(ECWCausalProperty::OfficialSeal)) ||
			(HasProp(ECWCausalProperty::SmugglingRecord) && HasProp(ECWCausalProperty::BlackmailLeverage)))
		{
			RaiseScore(3);
		}
		else if (HasProp(ECWCausalProperty::BlackmailLeverage) ||
			HasProp(ECWCausalProperty::Confession) ||
			HasProp(ECWCausalProperty::Decoy) ||
			HasProp(ECWCausalProperty::SmugglingRecord) ||
			HasProp(ECWCausalProperty::Contraband))
		{
			RaiseScore(2);
		}
	}

	if (HasCap(ECWNPCCapability::HostileRival))
	{
		if ((HasProp(ECWCausalProperty::HighValue) && HasProp(ECWCausalProperty::OfficialSeal)) ||
			HasProp(ECWCausalProperty::Decoy))
		{
			RaiseScore(3);
		}
		else if (HasProp(ECWCausalProperty::SmugglingRecord) ||
			HasProp(ECWCausalProperty::Toxic) ||
			HasProp(ECWCausalProperty::IncriminatingEvidence))
		{
			RaiseScore(2);
		}
	}

	if (HasCap(ECWNPCCapability::UnlockAccess))
	{
		if (HasProp(ECWCausalProperty::Key) || HasProp(ECWCausalProperty::OfficialSeal))
		{
			RaiseScore(2);
		}
	}

	// 全局通用高价值/关键事实底分（当专有职能未命中时保持基础提示）
	if (BestScore == 0 && (
		HasProp(ECWCausalProperty::HighValue) ||
		HasProp(ECWCausalProperty::Toxic) ||
		HasProp(ECWCausalProperty::SmugglingRecord) ||
		HasProp(ECWCausalProperty::Currency) ||
		HasProp(ECWCausalProperty::IncriminatingEvidence)))
	{
		RaiseScore(1);
	}

	return BestScore;
}

int32 UCWCausalOntologyLibrary::EvaluateCausalEvidenceWeight(
	const UCWWorldState* WS,
	const TArray<FName>& SelectedChips,
	FName SuspectNPCID)
{
	int32 Weight = 0;
	TSet<FName> UniqueEvidence;
	for (const FName& Chip : SelectedChips)
	{
		if (!Chip.IsNone() && Chip != FName(TEXT("None")))
		{
			UniqueEvidence.Add(Chip);
		}
	}

	// 将玩家已自主/外部查明的公开认知与内容包登记的因果线索自动纳入隐式举证权重
	if (WS)
	{
		if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(WS))
		{
			const FString SubstanceKeyStr = Registry->GetMetadataString(TEXT("AnalyzedPoisonPlayerBeliefKey"));
			if (!SubstanceKeyStr.IsEmpty())
			{
				const FName SubstanceKey(*SubstanceKeyStr);
				if (WS->IsNPCBeliefTrue(FName(TEXT("Player")), SubstanceKey))
				{
					UniqueEvidence.Add(SubstanceKey);
				}
			}
			for (const FCWContentEvidenceWeightRule& Rule : Registry->GetEvidenceWeightRules())
			{
				if ((Rule.SuspectNPCID.IsNone() || Rule.SuspectNPCID == SuspectNPCID) && WS->HasGlobalFact(Rule.FactID))
				{
					UniqueEvidence.Add(Rule.FactID);
				}
			}
		}
	}

	for (const FName& EvID : UniqueEvidence)
	{
		const bool bExplicitlyPresented = SelectedChips.Contains(EvID);
		const int32 Mult = bExplicitlyPresented ? 1 : 0; // 隐式辅助仅作交叉加分，显式物证权重大

		if (HasCausalProperty(EvID, ECWCausalProperty::Toxic) ||
			HasCausalProperty(EvID, ECWCausalProperty::HighValue) ||
			HasCausalProperty(EvID, ECWCausalProperty::Confession))
		{
			Weight += bExplicitlyPresented ? 40 : 15;
		}
		else if (HasCausalProperty(EvID, ECWCausalProperty::IncriminatingEvidence) ||
			HasCausalProperty(EvID, ECWCausalProperty::SmugglingRecord))
		{
			Weight += bExplicitlyPresented ? 30 : 15;
		}
		else if (HasCausalProperty(EvID, ECWCausalProperty::CorpseLink) ||
			HasCausalProperty(EvID, ECWCausalProperty::MedicalRecord))
		{
			Weight += bExplicitlyPresented ? 25 : 10;
		}
		(void)Mult;
	}

	return Weight;
}
