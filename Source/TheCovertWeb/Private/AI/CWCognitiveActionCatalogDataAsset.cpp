// Copyright TheCovertWeb Project. All Rights Reserved.

#include "AI/CWCognitiveActionCatalogDataAsset.h"
#include "Core/CWAssetStreamingSubsystem.h"
#include "Core/CWProjectSettings.h"

const UDataTable* UCWCognitiveActionCatalogDataAsset::GetTable() const
{
	if (CachedTable)
	{
		return CachedTable;
	}
	if (ActionTable.IsNull())
	{
		return nullptr;
	}
	UCWCognitiveActionCatalogDataAsset* MutableThis = const_cast<UCWCognitiveActionCatalogDataAsset*>(this);
	MutableThis->CachedTable = UCWAssetStreamingSubsystem::ResolveSoftObjectStatic(ActionTable, TEXT("DataAsset.CognitiveActions"));
	return CachedTable;
}

TArray<FCWCognitiveActionDef> UCWCognitiveActionCatalogDataAsset::GetAllActions() const
{
	TArray<FCWCognitiveActionDef> Out;
	if (const UDataTable* Table = GetTable())
	{
		TArray<FCWCognitiveActionDef*> Rows;
		Table->GetAllRows<FCWCognitiveActionDef>(TEXT("UCWCognitiveActionCatalogDataAsset"), Rows);
		for (const FCWCognitiveActionDef* Row : Rows)
		{
			if (Row && !Row->ActionID.IsNone())
			{
				Out.Add(*Row);
			}
		}
	}
	if (Out.Num() == 0)
	{
		Out = GetBuiltInDefaultActions();
	}
	return Out;
}

bool UCWCognitiveActionCatalogDataAsset::FindAction(FName ActionID, FCWCognitiveActionDef& OutDef) const
{
	if (ActionID.IsNone())
	{
		return false;
	}
	const TArray<FCWCognitiveActionDef> All = GetAllActions();
	for (const FCWCognitiveActionDef& Def : All)
	{
		if (Def.ActionID.IsEqual(ActionID, ENameCase::IgnoreCase))
		{
			OutDef = Def;
			return true;
		}
	}
	return false;
}

const TArray<FCWCognitiveActionDef>& UCWCognitiveActionCatalogDataAsset::GetBuiltInDefaultActions()
{
	static TArray<FCWCognitiveActionDef> Defaults;
	if (Defaults.Num() == 0)
	{
		auto AddRow = [&](FName ID, const TCHAR* Summary, ECWBehaviorPrimitive Prim, ECWActionTargetType TargetType,
			int32 Priority, bool bAllowDeal, bool bHostileGate, FName PresTag, FName FallbackKey,
			std::initializer_list<const TCHAR*> ReqCaps = {}, std::initializer_list<const TCHAR*> ForbidTags = {})
		{
			FCWCognitiveActionDef Def;
			Def.ActionID = ID;
			Def.PromptSummary = Summary;
			Def.BehaviorPrimitive = Prim;
			Def.TargetType = TargetType;
			Def.Priority = Priority;
			Def.bAllowsDealProposal = bAllowDeal;
			Def.bRequiresHostileThreshold = bHostileGate;
			Def.PresentationTag = PresTag;
			Def.FallbackBarkRuleKey = FallbackKey;
			for (const TCHAR* C : ReqCaps) { Def.RequiredAnyCapabilities.Add(FName(C)); }
			for (const TCHAR* F : ForbidTags) { Def.ForbiddenTags.Add(FName(F)); }
			Defaults.Add(MoveTemp(Def));
		};

		AddRow(FName(TEXT("MaintainRoutine")), TEXT("维持日常工作或按兵不动，可顺势提出常规回馈或交易条款"),
			ECWBehaviorPrimitive::HoldRoutine, ECWActionTargetType::None,
			50, true, false, FName(TEXT("Pres.Routine.Hold")), FName(TEXT("CogFallback.MaintainRoutine")));

		AddRow(FName(TEXT("InspectTarget")), TEXT("亲自走近目标物件、容器或嫌疑人进行物理查验"),
			ECWBehaviorPrimitive::ApproachAndInspect, ECWActionTargetType::Interactable,
			70, false, false, FName(TEXT("Pres.Inspect.Search")), FName(TEXT("CogFallback.InspectTarget")));

		AddRow(FName(TEXT("ConfrontNPC")), TEXT("走近目标当面质问或施压对峙（非暴力）"),
			ECWBehaviorPrimitive::ApproachAndEngageSocial, ECWActionTargetType::LivingNonSelf,
			85, true, false, FName(TEXT("Pres.Social.Confront")), FName(TEXT("CogFallback.ConfrontNPC")));

		AddRow(FName(TEXT("NegotiateBackroom")), TEXT("私下接触目标提出秘密交易、妥协或花钱/用职权消灾封口"),
			ECWBehaviorPrimitive::ApproachAndEngageSocial, ECWActionTargetType::LivingNonSelf,
			82, true, false, FName(TEXT("Pres.Social.WhisperDeal")), FName(TEXT("CogFallback.NegotiateBackroom")));

		AddRow(FName(TEXT("EvadeThreat")), TEXT("因畏惧或避险而迅速拉开距离、回避或撤离现场"),
			ECWBehaviorPrimitive::EvadeOrFlee, ECWActionTargetType::LivingNonSelf,
			88, false, false, FName(TEXT("Pres.Evade.Flee")), FName(TEXT("CogFallback.EvadeThreat")));

		AddRow(FName(TEXT("SpreadRumor")), TEXT("主动找在场其他角色传递消息、通风报信或散布风声"),
			ECWBehaviorPrimitive::ApproachAndRelay, ECWActionTargetType::LivingNonSelf,
			72, true, false, FName(TEXT("Pres.Social.WhisperRumor")), FName(TEXT("CogFallback.SpreadRumor")));

		AddRow(FName(TEXT("ReportToAuthority")), TEXT("立刻前往向具备执法或领导权威的上级举报异常"),
			ECWBehaviorPrimitive::ApproachAndRelay, ECWActionTargetType::AuthorityNPC,
			75, false, false, FName(TEXT("Pres.Social.Report")), FName(TEXT("CogFallback.ReportToAuthority")),
			{}, { TEXT("Authority") });

		AddRow(FName(TEXT("LockOrGuardZone")), TEXT("接管并封锁关键区域或哨卡，严禁无关人员通行"),
			ECWBehaviorPrimitive::GuardOrLockZone, ECWActionTargetType::Zone,
			65, false, false, FName(TEXT("Pres.Guard.Lockdown")), FName(TEXT("CogFallback.LockOrGuardZone")),
			{ TEXT("EnforceLaw"), TEXT("CanLock") }, {});

		AddRow(FName(TEXT("RevokeTrustAndAlert")), TEXT("撤销对目标的信任并进入高度戒备状态"),
			ECWBehaviorPrimitive::HoldRoutine, ECWActionTargetType::LivingNonSelf,
			80, false, false, FName(TEXT("Pres.Social.RejectAlert")), FName(TEXT("CogFallback.RevokeTrustAndAlert")));

		AddRow(FName(TEXT("EngageHostile")), TEXT("拔武器或直接动手展开敌对攻击（仅限关系<= -50或目击重罪）"),
			ECWBehaviorPrimitive::EngageHostile, ECWActionTargetType::LivingNonSelf,
			100, false, true, FName(TEXT("Pres.Combat.Engage")), FName(TEXT("CogFallback.EngageHostile")));
	}
	return Defaults;
}

TArray<FCWCognitiveActionDef> UCWCognitiveActionCatalogDataAsset::ResolveAllActions()
{
	if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
	{
		if (const UCWCognitiveActionCatalogDataAsset* Catalog = Settings->ResolveCognitiveActionCatalog())
		{
			return Catalog->GetAllActions();
		}
	}
	return GetBuiltInDefaultActions();
}

bool UCWCognitiveActionCatalogDataAsset::ResolveAction(FName ActionID, FCWCognitiveActionDef& OutDef)
{
	if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
	{
		if (const UCWCognitiveActionCatalogDataAsset* Catalog = Settings->ResolveCognitiveActionCatalog())
		{
			return Catalog->FindAction(ActionID, OutDef);
		}
	}
	for (const FCWCognitiveActionDef& Def : GetBuiltInDefaultActions())
	{
		if (Def.ActionID.IsEqual(ActionID, ENameCase::IgnoreCase))
		{
			OutDef = Def;
			return true;
		}
	}
	return false;
}

bool UCWCognitiveActionCatalogDataAsset::DoesNPCSatisfyActionGates(
	const FCWCognitiveActionDef& Def,
	const TArray<FString>& Capabilities,
	const TArray<FString>& PersonalityTags)
{
	auto HasTag = [&](FName Tag) -> bool
	{
		const FString TagStr = Tag.ToString();
		for (const FString& C : Capabilities)
		{
			if (C.Equals(TagStr, ESearchCase::IgnoreCase)) { return true; }
		}
		for (const FString& P : PersonalityTags)
		{
			if (P.Equals(TagStr, ESearchCase::IgnoreCase)) { return true; }
		}
		return false;
	};

	if (Def.RequiredAnyCapabilities.Num() > 0)
	{
		bool bMatchedReq = false;
		for (const FName Req : Def.RequiredAnyCapabilities)
		{
			if (HasTag(Req))
			{
				bMatchedReq = true;
				break;
			}
		}
		if (!bMatchedReq)
		{
			return false;
		}
	}

	for (const FName Forbid : Def.ForbiddenTags)
	{
		if (HasTag(Forbid))
		{
			return false;
		}
	}
	return true;
}
