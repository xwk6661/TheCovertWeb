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
 * @brief v2 四抽屉统一语境对话运行时会话（MenuStack 路径栈 + 双通道微树游标 + 0ms 前置断言）
 *
 * 四抽屉职责：
 * 1. 抽屉 1（常驻基础项）：受敌对/通缉门控，含销案、常驻问答、常规买卖兜底与离开；
 * 2. 抽屉 2（话题目录）：NPC 同时牵涉 >=2 个活跃任务议题时确定性生成 [关于：…] 话题入口入栈；
 * 3. 抽屉 3（当场打听 ask）：纯问询，点击置灰标 [已问]，不销毁当前微树；
 * 4. 抽屉 4（当场拍板 commit）：0ms 本地前置重验 + 五类原子原语 + 失败 0ms 预烘焙挽回子分支。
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

	/** @brief 通用菜单路径栈（空栈=Root；可压入 Topic_<QuestID> / Submenu_EvidenceAndActions / Recovery_<NodeID>） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dialogue|Runtime")
	TArray<FName> MenuStack;

	/** @brief 向后兼容的一二级菜单镜像（与 MenuStack 同步） */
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

	/** @brief 启动四抽屉对话会话（0ms 消费通道 1 纯 NPC 开场白或静态兜底） */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|Runtime")
	void StartSession(ACWNPCCharacter* InNPC, APawn* InPlayer);

	/** @brief 向对话记录追加一条发言 */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|History")
	void AppendHistoryEntry(const FString& SpeakerName, const FString& LineText, ECWEmotion Emotion = ECWEmotion::Calm, bool bIsPlayerLine = false);

	/** @brief 获取开场白或近况（优先读取微树通道 1 开场白 / 预烘焙 GreetingBrief，其次规则库兜底） */
	FString ResolveDynamicOpeningText() const;

	/** @brief 0ms 客户端前置断言校验（持物、持币、目标存活、SPECIAL 阈值、一次性消费） */
	UFUNCTION(BlueprintPure, Category = "Dialogue|Runtime")
	bool CanChooseOption(const FCWDialogueChoice& Choice, FString& OutDisabledReason) const;

	/** @brief 玩家执行选项决策 */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|Runtime")
	bool ChooseOption(int32 OptionIndex);

	/** @brief 向路径栈压入一层菜单（Topic_* / Submenu_EvidenceAndActions / Recovery_*） */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|Runtime")
	void PushMenuLevel(FName MenuID);

	/** @brief 从路径栈逐级弹出 1 层菜单（ESC 逐级返回） */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|Runtime")
	bool PopMenuLevel();

	/** @brief 获取当前菜单栈顶 ID（位于根菜单时返回 NAME_None） */
	UFUNCTION(BlueprintPure, Category = "Dialogue|Runtime")
	FName GetCurrentMenuID() const { return MenuStack.Num() > 0 ? MenuStack.Last() : NAME_None; }

	/** @brief 切换到指定对话菜单层级（向后兼容接口） */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|Runtime")
	void EnterSubmenu(ECWDialogueMenuLevel TargetLevel);

	/** @brief 返回一级根菜单（清空路径栈） */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|Runtime")
	void ReturnToRootMenu();

	/** @brief 当前是否处于任意子菜单中（话题目录 / 物证行动 / 失败挽回） */
	UFUNCTION(BlueprintPure, Category = "Dialogue|Runtime")
	bool IsInSubmenu() const { return MenuStack.Num() > 0; }

	/** @brief 获取当前路径栈顶下的可用分支选项列表 */
	TArray<FCWDialogueChoice> GetAvailableChoices() const;

	/** @brief 获取指定菜单层级下的动态分支选项列表（供无头测试与层级查询使用） */
	TArray<FCWDialogueChoice> GetChoicesForMenuLevel(ECWDialogueMenuLevel Level) const;

	/** @brief 获取当前展示的口语台词正文 */
	UFUNCTION(BlueprintPure, Category = "Dialogue|Runtime")
	FString GetCurrentDialogueFullText() const;

	/** @brief 若当前会话正展示冷启动兜底开场白且玩家尚未推进话题，当异步微树抵达时无感热刷新开场白 */
	bool TryRefreshFromLiveMicroTree();

	/** @brief 终止当前会话 */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|Runtime")
	void EndSession();

private:
	struct FCWDialogueTopicEntry
	{
		FName TopicID = NAME_None;
		FString Label;
	};

	void SyncLegacyMenuLevelFromStack();
	TArray<FCWDialogueTopicEntry> CollectActiveTopicsForNPC() const;
	TArray<FCWDialogueChoice> BuildRootChoices() const;
	TArray<FCWDialogueChoice> BuildTopicChoices(FName TopicQuestID) const;
	TArray<FCWDialogueChoice> BuildRecoveryChoices(FName ParentNodeID) const;
	TArray<FCWDialogueChoice> BuildSecondaryActionChoices() const;
	void AppendMicroTreeChoices(TArray<FCWDialogueChoice>& OutChoices, FName FilterTopicID, bool bUnassignedOnly = false) const;
	bool PopMenuLevelInternal(bool bRestorePrompt);
	bool HasRelevantResolvedQuestOrVisibleItem(FString& OutFallbackGreeting) const;

	/** @brief 本次打开对话框时快照冻结的交易/回馈条款（防止后台异步回包中途改写导致 UI 抽风跳变） */
	FString SessionDealTerms;
	FCWDealProposal SessionDealProposal;

	bool ExecuteAskStatus(ACWNPCCharacter* NPC, ACWGameModeBase* GM, const UCWContentRegistrySubsystem* Reg, const UCWQuestWebSubsystem* QuestWeb, int32 RelScore, FString& OutLine, ECWEmotion& OutMood) const;
	bool ExecuteAnchorChoice(const FCWDialogueChoice& Choice, const FName& AnchorID, ACWNPCCharacter* NPC, ACWGameModeBase* GM, const UCWContentRegistrySubsystem* Reg, FString& OutLine, ECWEmotion& OutMood);
	bool ExecuteHookChoice(const FCWDialogueChoice& Choice, const FName& HookID, ACWNPCCharacter* NPC, UWorld* World, ACWGameModeBase* GM, UCWQuestWebSubsystem* QuestWeb, UCWSpecialStatsComponent* PlayerStats, FString& OutLine, ECWEmotion& OutMood);
	bool ExecutePresentItem(const FCWDialogueChoice& Choice, ACWNPCCharacter* NPC, UWorld* World, ACWGameModeBase* GM, const UCWContentRegistrySubsystem* Reg, int32 RelScore, FString& OutLine, ECWEmotion& OutMood);
	bool ExecuteMicroTreeNodeChoice(const FCWDialogueChoice& Choice, const FString& ChoiceIDStr, ACWNPCCharacter* NPC, UWorld* World, ACWGameModeBase* GM, UCWSpecialStatsComponent* PlayerStats, FString& OutLine, ECWEmotion& OutMood);
	bool ExecuteMicroTreeRecoveryChoice(const FCWDialogueChoice& Choice, const FString& ChoiceIDStr, ACWNPCCharacter* NPC, UWorld* World, ACWGameModeBase* GM, FString& OutLine, ECWEmotion& OutMood, bool& bOutShouldEndSession);
	bool ExecuteDealTerms(const FCWDialogueChoice& Choice, ACWNPCCharacter* NPC, UWorld* World, ACWGameModeBase* GM, const UCWContentRegistrySubsystem* Reg, FString& OutLine, ECWEmotion& OutMood);
	bool TryDeliverProactiveGiftOnOpen(ACWNPCCharacter* NPC, UWorld* World, ACWGameModeBase* GM, const UCWContentRegistrySubsystem* Reg, FString& InOutOpeningLine);
	bool ExecuteCapabilityAction(const FCWDialogueChoice& Choice, const FString& ChoiceIDStr, ACWNPCCharacter* NPC, UWorld* World, ACWGameModeBase* GM, const UCWContentRegistrySubsystem* Reg, int32 RelScore, FString& OutLine, ECWEmotion& OutMood);

	TWeakObjectPtr<ACWNPCCharacter> CachedNPC;
	TWeakObjectPtr<APawn> CachedPlayer;

	/** @brief 本次会话开场是否因微树尚未预热完毕而暂用了兜底文案（允许首轮无感热替换为 LLM 开场白） */
	bool bOpeningFromColdFallback = false;

	/** @brief 子菜单切换前的 NPC 台词栈（不污染 ConversationHistory） */
	TArray<TPair<FString, ECWEmotion>> MenuPromptStack;

	void ClearChoiceSnapshot() const { LastPresentedChoices.Reset(); bHasPresentedChoicesSnapshot = false; }

	/** @brief 最近一次下发给 UI/调用方的选项快照（防止异步微树刷新导致玩家点击时发生下标漂移误点） */
	mutable TArray<FCWDialogueChoice> LastPresentedChoices;
	mutable FName LastPresentedMenuID = NAME_None;
	mutable bool bHasPresentedChoicesSnapshot = false;
};
