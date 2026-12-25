// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "AI/CWCognitiveTypes.h"
#include "Dialogue/CWDialogueTypes.h"
#include "CWDialogueSession.generated.h"

class ACWNPCCharacter;
class APawn;
class ACWGameModeBase;
class UCWContentRegistrySubsystem;
class UCWQuestWebSubsystem;
class UCWSpecialStatsComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnDialogueSessionEnded);

/**
 * @struct FCWDialogueHistoryEntry
 * @brief 单条对话历史记录
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWDialogueHistoryEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|History")
	FString SpeakerName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|History")
	FString LineText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|History")
	ECWEmotion Emotion = ECWEmotion::Calm;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|History")
	bool bIsPlayerLine = false;
};

/**
 * @class UCWDialogueSession
 * @brief 统一语境对话运行时会话（融合关键叙事锚点 + 动态任务交互钩子 + 二级物证/指证/职能菜单 + SPECIAL 检定）
 *
 * 严格单一通道（WP-04 收口 + v7 二级菜单分层）：
 * 1. 一级菜单（Root）：仅暴露常规近况询问、关键叙事锚点、动态协议条款、活跃任务钩子、二级菜单入口与告辞；
 * 2. 二级菜单（EvidenceAndActions）：收纳物证出示、线索告知/当面质询、执法指证搜查、挑拨与专业交易服务；
 * 3. 每次生成选项均实时校验 QuestWeb Hook 失效谓词组与实体存活态；
 * 4. 所有状态写入经 UCWWorldSimulation / UCWQuestWebSubsystem 单写者落盘。
 */
UCLASS(BlueprintType)
class THECOVERTWEB_API UCWDialogueSession : public UObject
{
	GENERATED_BODY()

public:
	static const FName SubmenuEvidenceActionsID;
	static const FName SubmenuBackID;

	UCWDialogueSession();

	/** @brief 本次及历史会话中已被选中的一次性选项集合（当前对话 NPC） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dialogue|Runtime")
	TSet<FName> ChoicesTaken;

	/** @brief 按 NPCID 持久化的一次性选项记录，防止切换对话对象时重置并重复刷取奖励 */
	UPROPERTY(Transient)
	TMap<FName, FString> ChoicesTakenByNPCSerialized;

	TMap<FName, TSet<FName>> ChoicesTakenByNPC;

	/** @brief 当前所处对话选项层级（默认一级菜单，物证/指证等动作收纳于二级菜单） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dialogue|Runtime")
	ECWDialogueMenuLevel CurrentMenuLevel = ECWDialogueMenuLevel::Root;

	/** @brief 当前答复正文与情绪 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dialogue|Runtime")
	FString ActiveTopicResponseText;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dialogue|Runtime")
	ECWEmotion ActiveTopicEmotion = ECWEmotion::Calm;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dialogue|Runtime")
	bool bHasActiveTopicResponse = false;

	/** @brief 本次会话按时间顺序记录的完整对话日志 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dialogue|Runtime")
	TArray<FCWDialogueHistoryEntry> ConversationHistory;

	/** @brief 当前会话是否已结束 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dialogue|Runtime")
	bool bIsEnded = true;

	/** @brief 会话终止广播委托 */
	UPROPERTY(BlueprintAssignable, Category = "Dialogue|Runtime")
	FOnDialogueSessionEnded OnSessionEnded;

	/** @brief 启动统一语境对话会话 */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|Runtime")
	void StartSession(ACWNPCCharacter* InNPC, APawn* InPlayer);

	/** @brief 向对话记录追加一条发言 */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|History")
	void AppendHistoryEntry(const FString& SpeakerName, const FString& LineText, ECWEmotion Emotion = ECWEmotion::Calm, bool bIsPlayerLine = false);

	/** @brief 获取开场白或近况（优先读取预烘焙 GreetingBrief，其次读内容包规则库） */
	FString ResolveDynamicOpeningText() const;

	/** @brief 校验选项是否满足选择条件（背包装备、银币、SPECIAL 属性检定） */
	UFUNCTION(BlueprintPure, Category = "Dialogue|Runtime")
	bool CanChooseOption(const FCWDialogueChoice& Choice, FString& OutDisabledReason) const;

	/** @brief 玩家执行选项决策 */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|Runtime")
	bool ChooseOption(int32 OptionIndex);

	/** @brief 切换到指定对话菜单层级 */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|Runtime")
	void EnterSubmenu(ECWDialogueMenuLevel TargetLevel);

	/** @brief 返回一级对话菜单 */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|Runtime")
	void ReturnToRootMenu();

	/** @brief 当前是否处于二级子菜单中 */
	UFUNCTION(BlueprintPure, Category = "Dialogue|Runtime")
	bool IsInSubmenu() const { return CurrentMenuLevel != ECWDialogueMenuLevel::Root; }

	/** @brief 获取当前菜单层级下的动态可用分支选项列表 */
	TArray<FCWDialogueChoice> GetAvailableChoices() const;

	/** @brief 获取指定菜单层级下的动态分支选项列表（供无头测试与层级查询使用） */
	TArray<FCWDialogueChoice> GetChoicesForMenuLevel(ECWDialogueMenuLevel Level) const;

	/** @brief 获取当前展示的口语台词正文 */
	UFUNCTION(BlueprintPure, Category = "Dialogue|Runtime")
	FString GetCurrentDialogueFullText() const;

	/** @brief 终止当前会话 */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|Runtime")
	void EndSession();

private:
	TArray<FCWDialogueChoice> BuildRootChoices() const;
	TArray<FCWDialogueChoice> BuildSecondaryActionChoices() const;

	/** @brief 向 LLM 发起严格基于 NPC 局部认知、相关任务态、人物关系与可见随身物品的动态台词与选项请求 */
	void RequestLiveDialogueResponse(const FString& PlayerUtterance, bool bIsOpening, const FString& PresetFallbackText, bool bUpdateLine = true);
	bool HasRelevantResolvedQuestOrVisibleItem(FString& OutFallbackGreeting) const;
	uint32 LiveDialogueRequestGen = 0;

	/** @brief 由事件预烘焙或引导兜底生成的简短对话选项（<= 2 条，打开对话框 0ms 直接展示） */
	TArray<FString> DynamicAIOptions;

	/** @brief 本次打开对话框时快照冻结的交易/回馈条款（防止后台异步回包中途改写导致 UI 抽风跳变） */
	FString SessionDealTerms;
	FCWDealProposal SessionDealProposal;

	/** @brief 当前引导交付目标（若玩家手持该任务物品但对话对象并非收件人） */
	FString CachedGuidedDeliveryTargetName;
	FString CachedGuidedItemName;

	bool ExecuteAskStatus(ACWNPCCharacter* NPC, ACWGameModeBase* GM, const UCWContentRegistrySubsystem* Reg, const UCWQuestWebSubsystem* QuestWeb, int32 RelScore, FString& OutLine, ECWEmotion& OutMood) const;
	bool ExecuteAnchorChoice(const FCWDialogueChoice& Choice, const FName& AnchorID, ACWNPCCharacter* NPC, ACWGameModeBase* GM, const UCWContentRegistrySubsystem* Reg, FString& OutLine, ECWEmotion& OutMood);
	bool ExecuteHookChoice(const FCWDialogueChoice& Choice, const FName& HookID, ACWNPCCharacter* NPC, UWorld* World, ACWGameModeBase* GM, UCWQuestWebSubsystem* QuestWeb, UCWSpecialStatsComponent* PlayerStats, FString& OutLine, ECWEmotion& OutMood);
	bool ExecutePresentItem(const FCWDialogueChoice& Choice, ACWNPCCharacter* NPC, UWorld* World, ACWGameModeBase* GM, const UCWContentRegistrySubsystem* Reg, int32 RelScore, FString& OutLine, ECWEmotion& OutMood);
	bool ExecuteClaim(const FCWDialogueChoice& Choice, const FString& ChoiceIDStr, ACWNPCCharacter* NPC, UWorld* World, ACWGameModeBase* GM, const UCWContentRegistrySubsystem* Reg, int32 RelScore, FString& OutLine, ECWEmotion& OutMood);
	bool ExecuteDealTerms(const FCWDialogueChoice& Choice, ACWNPCCharacter* NPC, UWorld* World, ACWGameModeBase* GM, const UCWContentRegistrySubsystem* Reg, FString& OutLine, ECWEmotion& OutMood);
	bool TryDeliverProactiveGiftOnOpen(ACWNPCCharacter* NPC, UWorld* World, ACWGameModeBase* GM, const UCWContentRegistrySubsystem* Reg, FString& InOutOpeningLine);
	bool ExecuteCapabilityAction(const FCWDialogueChoice& Choice, const FString& ChoiceIDStr, ACWNPCCharacter* NPC, UWorld* World, ACWGameModeBase* GM, const UCWContentRegistrySubsystem* Reg, int32 RelScore, FString& OutLine, ECWEmotion& OutMood);

	TWeakObjectPtr<ACWNPCCharacter> CachedNPC;
	TWeakObjectPtr<APawn> CachedPlayer;
};
