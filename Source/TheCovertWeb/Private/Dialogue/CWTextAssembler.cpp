// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Dialogue/CWTextAssembler.h"
#include "Core/CWLog.h"
#include "Core/CWGameModeBase.h"
#include "Engine/World.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

UCWTextAssembler::UCWTextAssembler()
{
	EnsureBuiltinTablesInitialized();
	LoadRuleDBFromCSV();
}

FName UCWTextAssembler::EmotionToName(ECWEmotion Emotion)
{
	switch (Emotion)
	{
	case ECWEmotion::Calm: return FName(TEXT("CALM"));
	case ECWEmotion::Cooperative: return FName(TEXT("COOPERATIVE"));
	case ECWEmotion::Defensive: return FName(TEXT("DEFENSIVE"));
	case ECWEmotion::Suspicious: return FName(TEXT("SUSPICIOUS"));
	case ECWEmotion::Alert: return FName(TEXT("ALERT"));
	case ECWEmotion::Fearful:
	case ECWEmotion::Panic: return FName(TEXT("FEARFUL"));
	case ECWEmotion::Greed: return FName(TEXT("GREED"));
	case ECWEmotion::Hostile:
	case ECWEmotion::Rage: return FName(TEXT("HOSTILE"));
	default: return FName(TEXT("CALM"));
	}
}

void UCWTextAssembler::EnsureBuiltinTablesInitialized()
{
	if (bTablesInitialized)
	{
		return;
	}
	bTablesInitialized = true;

	auto AddL1 = [&](const TCHAR* RowId, int32 Prio, const TCHAR* NPC, const TCHAR* F, const TCHAR* R, const TCHAR* X, const TCHAR* Pool)
	{
		FCWDialogueL1HeroRow Row;
		Row.Priority = Prio;
		Row.NPC_ID = FName(NPC);
		Row.Match_F = FName(F);
		Row.Match_R = FName(R);
		Row.Match_X = FName(X);
		Row.Text_Pool = Pool;
		BuiltinL1Rows.Add(TPair<FName, FCWDialogueL1HeroRow>(FName(RowId), Row));
	};

	// Beat-2 物理结算通用高光池（具体场景台词与实体显示名全部由内容包注入）
	AddL1(TEXT("Beat2_Inspect_FoundCipher"), 140, TEXT("*"), TEXT("Beat2_Inspect_FoundCipher"), TEXT("*"), TEXT("*"),
		TEXT("果然藏着违禁物证与剧毒！来人，即刻拿下{RefPhrase}！||人赃并获！{RefPhrase}休想抵赖，束手就擒！"));
	AddL1(TEXT("Beat2_Inspect_Clean"), 140, TEXT("*"), TEXT("Beat2_Inspect_Clean"), TEXT("*"), TEXT("*"),
		TEXT("口袋干净得很……你敢空口消遣本官？||搜了个空！诬告之罪另计，赏金加倍！"));
	AddL1(TEXT("Beat2_Dispatch_InCellar"), 140, TEXT("*"), TEXT("Beat2_Dispatch_InCellar"), TEXT("*"), TEXT("*"),
		TEXT("账目线索果然大有蹊跷，我且在此核查片刻。||暂离岗哨，清点区域账册与违禁存货！"));
	AddL1(TEXT("Beat2_Engage_Arrest"), 140, TEXT("*"), TEXT("Beat2_Engage_Arrest"), TEXT("*"), TEXT("*"),
		TEXT("罪证确凿，拿下{RefPhrase}！||别让{RefPhrase}逃了，当场缉拿！"));

	auto AddL2 = [&](const TCHAR* RowId, const TCHAR* NPC, const TCHAR* Seg, const TCHAR* K1, const TCHAR* K2, const TCHAR* ReqSlot, TArray<FString> Vars)
	{
		FCWDialogueL2MicroRow Row;
		Row.NPC_ID = FName(NPC);
		Row.Segment = FName(Seg);
		Row.Key_Primary = FName(K1);
		Row.Key_Secondary = FName(K2);
		Row.Require_Slot = FName(ReqSlot);
		Row.Variants = MoveTemp(Vars);
		BuiltinL2Rows.Add(TPair<FName, FCWDialogueL2MicroRow>(FName(RowId), Row));
	};

	// L2 Segment A: 情绪跳变触发 (作为独立轻柔神态起手行，避免生硬（）前缀)
	AddL2(TEXT("L2_A_Calm"), TEXT("*"), TEXT("Seg_A_Emotion"), TEXT("CALM"), TEXT("*"), TEXT(""),
		{ TEXT("对方神色平静地注视着你。"), TEXT("对方微微颔首，语调平稳。") });
	AddL2(TEXT("L2_A_Coop"), TEXT("*"), TEXT("Seg_A_Emotion"), TEXT("COOPERATIVE"), TEXT("*"), TEXT(""),
		{ TEXT("对方眉梢一挑，神情松动了几分。"), TEXT("对方压低声音，示意靠前说话。") });
	AddL2(TEXT("L2_A_Def"), TEXT("*"), TEXT("Seg_A_Emotion"), TEXT("DEFENSIVE"), TEXT("*"), TEXT(""),
		{ TEXT("对方退后半步，神情明显多了一分戒备。"), TEXT("对方抱紧双臂，语气透出推诿。") });
	AddL2(TEXT("L2_A_Susp"), TEXT("*"), TEXT("Seg_A_Emotion"), TEXT("SUSPICIOUS"), TEXT("*"), TEXT(""),
		{ TEXT("对方眯起双眼，反复打量眼前动静。"), TEXT("对方皱紧眉头，目光里满是怀疑。") });
	AddL2(TEXT("L2_A_Alert"), TEXT("*"), TEXT("Seg_A_Emotion"), TEXT("ALERT"), TEXT("*"), TEXT(""),
		{ TEXT("对方手按腰间，目光如刃扫视四周。"), TEXT("对方脸色骤沉，绷紧身躯戒备。") });
	AddL2(TEXT("L2_A_Fear"), TEXT("*"), TEXT("Seg_A_Emotion"), TEXT("FEARFUL"), TEXT("*"), TEXT(""),
		{ TEXT("对方脸色发白，额角渗出细汗。"), TEXT("对方声音微颤，仓皇朝四周瞥了一眼。") });
	AddL2(TEXT("L2_A_Hostile"), TEXT("*"), TEXT("Seg_A_Emotion"), TEXT("HOSTILE"), TEXT("*"), TEXT(""),
		{ TEXT("对方双目圆睁，脸色瞬间阴沉下来。"), TEXT("对方冷笑一声，厉声喝斥。") });

	// L2 Segment B: 裁决立场与理由码 (自然中文表达，杜绝代词词法叠加)
	AddL2(TEXT("L2_B_Grant"), TEXT("*"), TEXT("Seg_B_Verdict"), TEXT("F_GRANT_ACCESS"), TEXT("*"), TEXT(""),
		{ TEXT("条件妥当，这事我这就替你办妥。"), TEXT("既已核实无误，便依你所请放行。") });
	AddL2(TEXT("L2_B_AskGap"), TEXT("*"), TEXT("Seg_B_Verdict"), TEXT("F_ASK_GAP"), TEXT("R_MISSING_EVIDENCE_OR_ITEM"), TEXT(""),
		{ TEXT("空口无凭，拿来实在的物证再说。"), TEXT("单凭这点线索远远不够定案，再去查清楚。") });
	AddL2(TEXT("L2_B_AskCoins"), TEXT("*"), TEXT("Seg_B_Verdict"), TEXT("F_ASK_GAP"), TEXT("R_INSUFFICIENT_RESOURCES"), TEXT(""),
		{ TEXT("你口袋里的银币还不够数，先凑齐了再来开口。"), TEXT("筹码分量太轻，银币凑够数了再谈这桩交易。") });
	AddL2(TEXT("L2_B_DenyMissingItem"), TEXT("*"), TEXT("Seg_B_Verdict"), TEXT("F_DENY_RULE"), TEXT("R_MISSING_EVIDENCE_OR_ITEM"), TEXT(""),
		{ TEXT("你随身根本没带着这件东西，别拿虚话消遣我！"), TEXT("摊开手给我瞧清楚——你手里根本没有那样物件！") });
	AddL2(TEXT("L2_B_DenyAuth"), TEXT("*"), TEXT("Seg_B_Verdict"), TEXT("F_DENY_RULE"), TEXT("R_UNAUTHORIZED_ACTION"), TEXT(""),
		{ TEXT("这超出了我的职权范围，休得强人所难。"), TEXT("我无权替你办这种差事，请另寻他处。") });
	AddL2(TEXT("L2_B_DenyCoins"), TEXT("*"), TEXT("Seg_B_Verdict"), TEXT("F_DENY_RULE"), TEXT("R_INSUFFICIENT_RESOURCES"), TEXT(""),
		{ TEXT("你口袋里的银币还不够数，恕不赊账。"), TEXT("筹码分量太轻，银币凑齐再来交易。") });
	AddL2(TEXT("L2_B_ExposeLie"), TEXT("*"), TEXT("Seg_B_Verdict"), TEXT("F_EXPOSE_LIE"), TEXT("*"), TEXT(""),
		{ TEXT("休想空手套白狼，这里可没有你要的东西！"), TEXT("前后矛盾的鬼话也想瞒过我？") });
	AddL2(TEXT("L2_B_Redirect"), TEXT("*"), TEXT("Seg_B_Verdict"), TEXT("F_REDIRECT_ALT"), TEXT("*"), TEXT(""),
		{ TEXT("既已毁去物证，那条路便行不通了，另寻他法脱身吧。"), TEXT("密匣既已烧毁，别再纠缠此事，另觅出路。") });
	AddL2(TEXT("L2_B_WrongNPC"), TEXT("*"), TEXT("Seg_B_Verdict"), TEXT("F_WRONG_NPC"), TEXT("*"), TEXT(""),
		{ TEXT("这事不归我管，你找错对象了。"), TEXT("此间事务与我无关，另问他人去。") });

	// L2 Segment C: 两拍 Beat 1 短祈使句 (2~8字，Verb.None 时省略)
	AddL2(TEXT("L2_C_Inspect"), TEXT("*"), TEXT("Seg_C_Beat1_Imperative"), TEXT("Verb.InspectTarget"), TEXT("*"), TEXT(""),
		{ TEXT("站着别动，我过去查验。"), TEXT("先别走，我去搜{Pronoun}。") });
	AddL2(TEXT("L2_C_Move"), TEXT("*"), TEXT("Seg_C_Beat1_Imperative"), TEXT("Verb.DispatchMove"), TEXT("*"), TEXT(""),
		{ TEXT("我这就过去看看。"), TEXT("跟紧些，我过去巡查。") });
	AddL2(TEXT("L2_C_Hostile"), TEXT("*"), TEXT("Seg_C_Beat1_Imperative"), TEXT("Verb.EngageHostile"), TEXT("*"), TEXT(""),
		{ TEXT("拿下{Pronoun}！"), TEXT("别让{Pronoun}跑了！") });
}

const FCWEntityDisplayNameRow* UCWTextAssembler::FindEntityRow(FName EntityID) const
{
	if (EntityDisplayNamesTable)
	{
		if (const FCWEntityDisplayNameRow* Found = EntityDisplayNamesTable->FindRow<FCWEntityDisplayNameRow>(EntityID, TEXT("TextAssembler"), false))
		{
			return Found;
		}
	}
	return BuiltinEntities.Find(EntityID);
}

FString UCWTextAssembler::ResolveEntityDisplayName(FName EntityID) const
{
	const_cast<UCWTextAssembler*>(this)->EnsureBuiltinTablesInitialized();
	if (EntityID == NAME_None || EntityID == FName(TEXT("None")))
	{
		return FString();
	}
	if (const FCWEntityDisplayNameRow* Row = FindEntityRow(EntityID))
	{
		if (!Row->DisplayName.IsEmpty())
		{
			return Row->DisplayName;
		}
	}
	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this))
	{
		const FString RegName = Registry->ResolveEntityDisplayName(EntityID);
		if (!RegName.IsEmpty() && RegName != EntityID.ToString())
		{
			return RegName;
		}
	}
	return FString();
}

int32 UCWTextAssembler::PickNonRepeatingVariant(FName RowID, int32 NumVariants, FCWNPCDialogueState& InOutState) const
{
	if (NumVariants <= 1)
	{
		return 0;
	}

	TArray<int32>& Recent = InOutState.RecentVariantQueue.FindOrAdd(RowID);
	int32 ChosenIdx = 0;
	for (int32 i = 0; i < NumVariants; ++i)
	{
		if (!Recent.Contains(i))
		{
			ChosenIdx = i;
			break;
		}
	}
	if (Recent.Contains(ChosenIdx))
	{
		ChosenIdx = (Recent.Last() + 1) % NumVariants;
	}

	Recent.Add(ChosenIdx);
	if (Recent.Num() > 3)
	{
		Recent.RemoveAt(0);
	}
	return ChosenIdx;
}

FString UCWTextAssembler::FormatTemplate(const FString& RawTemplate, FName TargetEntityID, FName ChipEntityID) const
{
	FName LookupID = (TargetEntityID != NAME_None && TargetEntityID != FName(TEXT("None"))) ? TargetEntityID : ChipEntityID;
	const FCWEntityDisplayNameRow* Row = FindEntityRow(LookupID);

	FString DisplayName = Row ? Row->DisplayName : FString();
	if (DisplayName.IsEmpty())
	{
		if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this))
		{
			DisplayName = Registry->ResolveEntityDisplayName(LookupID);
		}
	}
	if (DisplayName.IsEmpty())
	{
		DisplayName = LookupID.ToString();
	}
	const FString RefPhrase = Row ? Row->RefPhrase : DisplayName;
	const FString Pronoun = Row ? Row->Pronoun : TEXT("他");

	FString Out = RawTemplate;
	Out.ReplaceInline(TEXT("{TargetName}"), *DisplayName);
	Out.ReplaceInline(TEXT("{TargetNPC}"), *DisplayName);
	Out.ReplaceInline(TEXT("{RefPhrase}"), *RefPhrase);
	Out.ReplaceInline(TEXT("{Pronoun}"), *Pronoun);
	return Out;
}

FString UCWTextAssembler::AssembleBeat2Receipt(
	FName NPCID,
	FName ReceiptKey,
	FName TargetID,
	FCWNPCDialogueState& InOutState)
{
	EnsureBuiltinTablesInitialized();
	InOutState.PendingVerb = NAME_None;

	for (const auto& Pair : BuiltinL1Rows)
	{
		if ((Pair.Value.NPC_ID == NPCID || Pair.Value.NPC_ID == FName(TEXT("*"))) &&
			Pair.Value.Match_F == ReceiptKey)
		{
			TArray<FString> Pool;
			Pair.Value.Text_Pool.ParseIntoArray(Pool, TEXT("||"), true);
			if (Pool.Num() > 0)
			{
				const int32 Idx = PickNonRepeatingVariant(Pair.Key, Pool.Num(), InOutState);
				return FormatTemplate(Pool[Idx], TargetID, NAME_None);
			}
		}
	}
	return TEXT("查验完毕，按规矩办事。");
}

void UCWTextAssembler::LoadRuleDBFromCSV()
{
	if (bRuleDBLoaded)
	{
		return;
	}
	bRuleDBLoaded = true;
	RuleDBRows.Reset();

	const FString CsvPath = FPaths::ProjectContentDir() / TEXT("Data/Narrative/CWDialogueRuleDB.csv");
	FString CsvContent;
	if (FPaths::FileExists(CsvPath) && FFileHelper::LoadFileToString(CsvContent, *CsvPath))
	{
		TArray<FString> Lines;
		CsvContent.ParseIntoArrayLines(Lines, true);
		for (int32 i = 1; i < Lines.Num(); ++i)
		{
			const FString& RawLine = Lines[i];
			if (RawLine.TrimStartAndEnd().IsEmpty())
			{
				continue;
			}
			// 简易 CSV 拆行（处理第 6 列带双引号的文本池）
			TArray<FString> Fields;
			FString Current;
			bool bInQuotes = false;
			for (int32 c = 0; c < RawLine.Len(); ++c)
			{
				const TCHAR Ch = RawLine[c];
				if (Ch == TEXT('"'))
				{
					bInQuotes = !bInQuotes;
				}
				else if (Ch == TEXT(',') && !bInQuotes)
				{
					Fields.Add(Current);
					Current.Empty();
				}
				else
				{
					Current.AppendChar(Ch);
				}
			}
			Fields.Add(Current);

			if (Fields.Num() >= 6)
			{
				FCWDialogueRuleRow Row;
				Row.RuleID = FName(*Fields[1].TrimStartAndEnd());
				Row.Speaker = FName(*Fields[2].TrimStartAndEnd());
				Row.ConditionExpr = Fields[3].TrimStartAndEnd();
				Row.SpecificityWeight = FCString::Atoi(*Fields[4].TrimStartAndEnd());
				Row.LineVariants = Fields[5].TrimStartAndEnd();
				RuleDBRows.Add(MoveTemp(Row));
			}
		}
	}

	// 从内容包注册表加载自定义对话规则
	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this))
	{
		for (const FCWContentDialogueRule& DRule : Registry->GetDialogueRules())
		{
			if (DRule.RuleKey.ToString().StartsWith(TEXT("L1_"))) { continue; }
			FCWDialogueRuleRow Row;
			Row.RuleID = DRule.RuleKey;
			Row.Speaker = DRule.SpeakerID.IsNone() ? FName(TEXT("*")) : DRule.SpeakerID;
			Row.ConditionExpr = DRule.RuleKey.ToString();
			Row.SpecificityWeight = DRule.Priority > 0 ? DRule.Priority : 90;
			Row.LineVariants = DRule.Text;
			Row.RequiredTruthKey = DRule.RequiredTruthKey;
			Row.SpeakerRoleTag = DRule.SpeakerRoleTag;
			Row.ConditionGroups = DRule.ConditionGroups;
			Row.bHasCondition = !DRule.SpeakerRoleTag.IsNone() || !DRule.RequiredTruthKey.IsNone() || DRule.ConditionGroups.Num() > 0;
			RuleDBRows.Add(MoveTemp(Row));
		}
	}

	// 若磁盘文件缺失，注入通用兜底规则集
	if (RuleDBRows.Num() == 0)
	{
		auto AddMemRule = [this](const TCHAR* ID, const TCHAR* Speaker, const TCHAR* Cond, int32 Weight, const TCHAR* Pool)
		{
			FCWDialogueRuleRow Row;
			Row.RuleID = FName(ID);
			Row.Speaker = FName(Speaker);
			Row.ConditionExpr = Cond;
			Row.SpecificityWeight = Weight;
			Row.LineVariants = Pool;
			RuleDBRows.Add(MoveTemp(Row));
		};
		AddMemRule(TEXT("R38"), TEXT("*"), TEXT("Action_ClaimReceived"), 50, TEXT("嗯……这说法倒也有几分道理，容我细细核实一番。||空口无凭，不过我会留心查证你提到的事。"));
		AddMemRule(TEXT("R39"), TEXT("*"), TEXT("Action_EvidenceReceived"), 55, TEXT("把东西拿来我仔细瞧瞧，别想蒙混过关。||哦？这物证倒有点分量，容我验过再做决断。"));
		AddMemRule(TEXT("R40"), TEXT("*"), TEXT("Fallback_Default"), 10, TEXT("此间事态未明，你先退到一旁去。||现在不是闲聊的时候，各人自便吧。"));
	}
}

FString UCWTextAssembler::QueryContextualRuleLine(
	FName NPCID,
	const FString& ContextTag,
	int32 RelationScore,
	FCWNPCDialogueState& InOutState,
	bool bAllowFallbackDefault,
	bool* bOutMatchedConditional,
	const UCWWorldState* ExplicitWS)
{
	if (bOutMatchedConditional)
	{
		*bOutMatchedConditional = false;
	}
	LoadRuleDBFromCSV();

	const UCWWorldState* WS = ExplicitWS;
	if (!WS)
	{
		if (UWorld* World = GetWorld())
		{
			if (const ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
			{
				WS = GM->WorldState;
			}
		}
	}

	const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this);
	const FCWSceneNPCSpec* NSpec = Registry ? Registry->FindNPCSpec(NPCID) : nullptr;

	const bool bIsOutlawSpeaker = NSpec && (
		NSpec->RoleTags.Contains(FName(TEXT("Role.Outlaw"))) ||
		NSpec->RoleTags.Contains(FName(TEXT("Role.Fence"))) ||
		NSpec->RoleTags.Contains(FName(TEXT("Role.Smuggler"))));
	const int32 HostileThreshold = bIsOutlawSpeaker ? -75 : -50;
	const FString EffectiveTag = !ContextTag.IsEmpty()
		? ContextTag
		: (RelationScore < HostileThreshold ? TEXT("Greeting_Hostile")
		: (RelationScore <= -10 ? TEXT("Greeting_Suspicious") : TEXT("Greeting_Default")));

	TArray<FCWDialogueRuleRow> DynamicRows;
	if (Registry)
	{
		for (const FCWContentDialogueRule& DRule : Registry->GetDialogueRules())
		{
			FCWDialogueRuleRow Row;
			Row.RuleID = DRule.RuleKey;
			Row.Speaker = DRule.SpeakerID.IsNone() ? FName(TEXT("*")) : DRule.SpeakerID;
			Row.ConditionExpr = DRule.RuleKey.ToString();
			Row.SpecificityWeight = DRule.Priority > 0 ? DRule.Priority + 150 : 180;
			Row.LineVariants = DRule.Text;
			Row.RequiredTruthKey = DRule.RequiredTruthKey;
			Row.SpeakerRoleTag = DRule.SpeakerRoleTag;
			Row.ConditionGroups = DRule.ConditionGroups;
			Row.bHasCondition = !DRule.SpeakerRoleTag.IsNone() || !DRule.RequiredTruthKey.IsNone() || DRule.ConditionGroups.Num() > 0;
			DynamicRows.Add(MoveTemp(Row));
		}
	}

	const FCWDialogueRuleRow* BestRow = nullptr;
	int32 BestScore = -1;
	bool bBestMatchedConditional = false;

	auto EvalRows = [&](const TArray<FCWDialogueRuleRow>& Rows)
	{
		for (const FCWDialogueRuleRow& Row : Rows)
		{
			const bool bSpeakerMatch = (Row.Speaker == NPCID) || (Row.Speaker == FName(TEXT("*")));
			if (!bSpeakerMatch)
			{
				continue;
			}
			const bool bCondMatch = (Row.ConditionExpr == EffectiveTag) ||
				(bAllowFallbackDefault && Row.ConditionExpr == TEXT("Fallback_Default")) ||
				(ContextTag.StartsWith(TEXT("Present_")) && Row.ConditionExpr == TEXT("Action_EvidenceReceived")) ||
				(ContextTag.StartsWith(TEXT("Claim_")) && Row.ConditionExpr == TEXT("Action_ClaimReceived")) ||
				(ContextTag.StartsWith(TEXT("Greeting_")) && Row.ConditionExpr == TEXT("Greeting_Default"));
			if (!bCondMatch)
			{
				continue;
			}

			if (!Row.SpeakerRoleTag.IsNone())
			{
				if (!NSpec || !NSpec->RoleTags.Contains(Row.SpeakerRoleTag))
				{
					continue;
				}
			}
			if (!Row.RequiredTruthKey.IsNone())
			{
				if (!WS || (!WS->IsWorldTruthTrue(Row.RequiredTruthKey) && !WS->HasGlobalFact(Row.RequiredTruthKey)))
				{
					continue;
				}
			}
			if (Row.ConditionGroups.Num() > 0)
			{
				if (!WS || !UCWQuestWebSubsystem::EvaluatePredicateGroups(Row.ConditionGroups, WS, NPCID, Registry))
				{
					continue;
				}
			}

			int32 Score = Row.SpecificityWeight;
			if (Row.Speaker == NPCID)
			{
				Score += 100;
			}
			if (Row.ConditionExpr == EffectiveTag)
			{
				Score += 200;
			}
			if (!Row.RequiredTruthKey.IsNone())
			{
				Score += 40;
			}
			if (Row.ConditionGroups.Num() > 0)
			{
				Score += 50;
			}
			if (!Row.SpeakerRoleTag.IsNone())
			{
				Score += 20;
			}

			if (Score > BestScore)
			{
				BestScore = Score;
				BestRow = &Row;
				bBestMatchedConditional = Row.bHasCondition;
			}
		}
	};

	EvalRows(DynamicRows);
	EvalRows(RuleDBRows);

	if (BestRow && !BestRow->LineVariants.IsEmpty())
	{
		if (bOutMatchedConditional)
		{
			*bOutMatchedConditional = bBestMatchedConditional;
		}
		if (BestRow->ConditionExpr == TEXT("Fallback_Default") && EffectiveTag != TEXT("Fallback_Default"))
		{
			UE_LOG(LogCW, Warning,
				TEXT("[TextAssembler] Rule miss -> Fallback_Default (NPC=%s, Tag=%s, Rel=%d). Check ContentPack DialogueRules."),
				*NPCID.ToString(), *EffectiveTag, RelationScore);
		}
		TArray<FString> Pool;
		BestRow->LineVariants.ParseIntoArray(Pool, TEXT("||"), true);
		if (Pool.Num() > 0)
		{
			const int32 Idx = PickNonRepeatingVariant(BestRow->RuleID, Pool.Num(), InOutState);
			return Pool[Idx];
		}
	}
	return bAllowFallbackDefault ? TEXT("此刻局势微妙，容我再仔细考量。") : FString();
}
