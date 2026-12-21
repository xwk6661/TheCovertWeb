// Copyright TheCovertWeb Project. All Rights Reserved.

/**
 * @file CWNPCStrategyServiceInternal.h
 * @brief 管线 B（UCWNPCStrategyService）内部共享常量与提案 JSON 序列化辅助
 *
 * 架构说明：
 * - 本头文件仅限 Private/AI/ 下 CWNPCStrategyService*.cpp 内部包含，不对外暴露；
 * - 集中定义单 NPC 冷却、显著性阈值、并发上限、软预算基数与熔断参数，确保调度层与管线层口径唯一。
 */

#pragma once

#include "CoreMinimal.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWCognitiveTypes.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace CWNPCStrategyDetail
{
	/** @brief 单名 NPC 两次策略推演之间的默认冷却秒数 */
	constexpr float PerNPCCooldownSeconds = 8.0f;

	/** @brief 非紧急刺激触发策略重规划的累计显著性阈值 */
	constexpr float SalienceTriggerThreshold = 0.7f;

	/** @brief 目标切换迟滞余量（防止相近优先级目标来回抖动） */
	constexpr int32 HysteresisMargin = 10;

	/** @brief 触发熔断器进入 Open 状态的连续网络/解析失败次数阈值 */
	constexpr int32 CircuitFailureThreshold = 3;

	/** @brief 熔断器打开后的冷却恢复时间（秒） */
	constexpr double CircuitOpenCooldownSeconds = 60.0;

	/** @brief 会话软预算基础下限（实际预算为 max(24, 3 * NPC数)） */
	constexpr int32 BaseSessionSoftBudgetCap = 24;

	/** @brief 管线 B 允许同时在途的最大异步 LLM 请求数 */
	constexpr int32 MaxInFlightConcurrent = 4;

	/** @brief RecordedReplay 模式 FIFO 缓存条目上限 */
	constexpr int32 MaxReplayCacheEntries = 64;

	/** @brief LiveLLM 门禁拒绝后允许的最大纠偏重试次数 */
	constexpr int32 MaxCorrectionRetries = 1;

	/** @brief 将流言传播策略枚举转换为协议字符串 */
	inline FString RumorStrategyToString(ECWRumorStrategy Strategy)
	{
		switch (Strategy)
		{
		case ECWRumorStrategy::Truthful: return TEXT("Truthful");
		case ECWRumorStrategy::Withhold: return TEXT("Withhold");
		case ECWRumorStrategy::Distort:  return TEXT("Distort");
		default:                         return TEXT("None");
		}
	}

	/** @brief 将强类型认知提案序列化为紧凑 JSON（供兜底验证与录制回放复用） */
	inline FString ProposalToJsonString(const FCWCognitiveProposal& Proposal)
	{
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("goal"), UCWNPCCognitiveComponent::GoalToString(Proposal.Goal));
		Obj->SetStringField(TEXT("target_id"), Proposal.TargetID.ToString());
		Obj->SetStringField(TEXT("evidence_tag"), Proposal.EvidenceTag.ToString());

		TArray<TSharedPtr<FJsonValue>> BArr;
		for (const FCWBeliefUpdateProposal& BU : Proposal.BeliefUpdates)
		{
			TSharedRef<FJsonObject> BObj = MakeShared<FJsonObject>();
			BObj->SetStringField(TEXT("key"), BU.Key.ToString());
			BObj->SetStringField(TEXT("value"), BU.Value);
			if (!BU.AnchorMemoryID.IsEmpty())
			{
				BObj->SetStringField(TEXT("anchor_memory_id"), BU.AnchorMemoryID);
			}
			BObj->SetNumberField(TEXT("confidence"), BU.Confidence);
			BArr.Add(MakeShared<FJsonValueObject>(BObj));
		}
		Obj->SetArrayField(TEXT("belief_updates"), BArr);

		TArray<TSharedPtr<FJsonValue>> RArr;
		for (const FCWRelationDeltaProposal& RD : Proposal.RelationDeltas)
		{
			TSharedRef<FJsonObject> RObj = MakeShared<FJsonObject>();
			RObj->SetStringField(TEXT("target_id"), RD.TargetID.ToString());
			RObj->SetNumberField(TEXT("delta"), RD.Delta);
			RArr.Add(MakeShared<FJsonValueObject>(RObj));
		}
		Obj->SetArrayField(TEXT("relation_deltas"), RArr);

		if (Proposal.RumorStrategy != ECWRumorStrategy::None)
		{
			Obj->SetStringField(TEXT("rumor_policy"), RumorStrategyToString(Proposal.RumorStrategy));
		}
		if (Proposal.MotiveBoosts.Num() > 0)
		{
			TSharedRef<FJsonObject> BoostObj = MakeShared<FJsonObject>();
			for (const TPair<FName, int32>& Pair : Proposal.MotiveBoosts)
			{
				BoostObj->SetNumberField(Pair.Key.ToString(), Pair.Value);
			}
			Obj->SetObjectField(TEXT("motive_boosts"), BoostObj);
		}
		if (!Proposal.DealProposalTerms.IsEmpty())
		{
			Obj->SetStringField(TEXT("deal_terms"), Proposal.DealProposalTerms);
		}

		Obj->SetStringField(TEXT("bark_line"), Proposal.BarkLine);
		Obj->SetStringField(TEXT("greeting_brief"), Proposal.GreetingBrief);
		if (!Proposal.SituationComment.IsEmpty())
		{
			Obj->SetStringField(TEXT("situation_comment"), Proposal.SituationComment);
		}

		FString Out;
		TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Obj, Writer);
		return Out;
	}
}
