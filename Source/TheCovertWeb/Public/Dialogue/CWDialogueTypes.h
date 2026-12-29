// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Core/CWTypes.h"
#include "CWDialogueTypes.generated.h"

class ACWNPCCharacter;
class APawn;
class UCWSpecialStatsComponent;

/**
 * @enum ECWDialogueMenuLevel
 * @brief 对话选项层级（一级：常规交谈/任务/锚点；二级：物证出示/质询指证/职能行动）
 */
UENUM(BlueprintType)
enum class ECWDialogueMenuLevel : uint8
{
	Root                UMETA(DisplayName = "一级对话选项"),
	EvidenceAndActions  UMETA(DisplayName = "二级：物证、指证与行动")
};

/**
 * @struct FCWDialogueChoice
 * @brief 对话分支选项结构体
 *
 * 对应类 SUDS DSL 中以星号 `*` 引导的决策选项：
 * 1. 交互分流：挂钩 Channel 1（日常直觉问答）、Channel 2（属性技能检定）、Channel 3（物证出示施压）；
 * 2. 约束门槛：支持物品持有判定 (RequiredItemID) 与 SPECIAL 属性阈值 (RequiredStatName / RequiredMinStatValue)；
 * 3. 因果伴生：支持选择后向因果世界派发事件 (EventOnSelect) 及一次性消费标记 (bOneShot)。
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWDialogueChoice
{
	GENERATED_BODY()

	/** @brief 选项唯一标识符 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FName ChoiceID = NAME_None;

	/** @brief 按钮显示的本地化文本（如“【凭证出示】出示领主银质烛台”） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FText ChoiceText;

	/** @brief 选定后跳转的目标对白节点 ID（如 :ExplainMartialLaw 或 :end） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FName TargetNodeID = NAME_None;

	/** @brief 归属的交互通道（用于 HUD 数字键映射与着色） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	ECWInteractionChannel Channel = ECWInteractionChannel::Channel1_NativeDirect;

	/** @brief 可选的前置物品约束：玩家背包中必须持有的 ItemID */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FName RequiredItemID = NAME_None;

	/** @brief 可选的前置世界事实要求（须 GlobalFacts 中已登记） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FName RequiredFactID = NAME_None;

	/** @brief 可选的前置真相键为 true 时才可见（如 Truth.Destroyed.<Item>） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FName RequiredTruthKey = NAME_None;

	/** @brief 可选的前置真相键不得为 true（为 true 时隐藏，如门已开启后隐藏旧询问） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FName ForbiddenTruthKey = NAME_None;

	/** @brief 可选的前置认知键为 true 时才可见（如 Belief.Player.PoisonIsAconite） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FName RequiredBeliefKey = NAME_None;

	/** @brief 可选的前置认知键不得为 true（如已验毒后隐藏重复验毒引导） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FName ForbiddenBeliefKey = NAME_None;

	/** @brief 可选的最低银币持有量门槛 (Item_PlayerCoins >= RequiredMinCoins) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	int32 RequiredMinCoins = 0;

	/** @brief 本会话实际生效的银币价格（已按区域 PriceMultiplier 向上取整；0 表示无扣费） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	int32 EffectiveCoinCost = 0;

	/** @brief 可选的前置属性阈值（如力量 Strength >= 6） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	int32 RequiredMinStatValue = 0;

	/** @brief 前置检定的属性/技能名称（"Strength", "Charisma", "Agility", "Speech", "Barter"） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FName RequiredStatName = NAME_None;

	/** @brief 技能/口才掷骰检定难度 DC（>0 时在 UI 右侧展示检定徽章，0 表示无 DC） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	int32 SkillCheckDC = 0;

	/** @brief 选定后向单写者世界模拟器发射的事件标签（如 "Act.Gate.Open", "Act.Item.Fenced"） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FName EventOnSelect = NAME_None;

	/** @brief 是否为一次性选项（选择后在本会话或生命周期内置灰/隐藏） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	bool bOneShot = false;

	/** @brief 是否为退出口径（选定后立即退出对话并恢复自由控制） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	bool bIsExit = false;

	/** @brief 是否为菜单层级导航项（进入二级菜单或返回一级菜单，不触发 NPC 回复与打字机重置） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	bool bIsSubmenuNavigation = false;

	/** @brief [v2] 客户端 0ms 本地重验：要求指定实体仍存活 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FName RequiredAliveEntityID = NAME_None;

	/** @brief [v2] 抽屉 3（ask）是否已被玩家问过（置灰标 [已问]，不销毁当前微树） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	bool bIsVisited = false;

	/** @brief 当选项属于拍板交付/消耗随身非货币物品时置 true，供 UI 显示交付·消耗警示 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	bool bConsumesPlayerItem = false;

	/** @brief 显式禁选原因（非空时选项以置灰软锁态展示并向玩家说明原因，如通缉拒售） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FString ExplicitDisabledReason;
};

namespace CWDialogueLocalization
{
	/** @brief 将内部属性/技能英文标识映射为面向玩家的简体中文显示名 */
	inline FString ResolveSkillDisplayName(FName SkillOrStatName)
	{
		if (SkillOrStatName.IsNone())
		{
			return FString();
		}
		const FString Key = SkillOrStatName.ToString();
		if (Key.Equals(TEXT("Speech"), ESearchCase::IgnoreCase))       return TEXT("口才");
		if (Key.Equals(TEXT("Barter"), ESearchCase::IgnoreCase))       return TEXT("议价");
		if (Key.Equals(TEXT("Sneak"), ESearchCase::IgnoreCase))        return TEXT("潜行");
		if (Key.Equals(TEXT("Stealth"), ESearchCase::IgnoreCase))      return TEXT("潜行");
		if (Key.Equals(TEXT("Lockpick"), ESearchCase::IgnoreCase))     return TEXT("开锁");
		if (Key.Equals(TEXT("Medicine"), ESearchCase::IgnoreCase))     return TEXT("医术");
		if (Key.Equals(TEXT("Alchemy"), ESearchCase::IgnoreCase))      return TEXT("炼药");
		if (Key.Equals(TEXT("Strength"), ESearchCase::IgnoreCase))     return TEXT("力量");
		if (Key.Equals(TEXT("Perception"), ESearchCase::IgnoreCase))   return TEXT("感知");
		if (Key.Equals(TEXT("Endurance"), ESearchCase::IgnoreCase))    return TEXT("耐力");
		if (Key.Equals(TEXT("Charisma"), ESearchCase::IgnoreCase))     return TEXT("魅力");
		if (Key.Equals(TEXT("Intelligence"), ESearchCase::IgnoreCase)) return TEXT("智力");
		if (Key.Equals(TEXT("Agility"), ESearchCase::IgnoreCase))      return TEXT("敏捷");
		if (Key.Equals(TEXT("Luck"), ESearchCase::IgnoreCase))         return TEXT("幸运");
		return Key;
	}
}

/**
 * @struct FCWDialogueNode
 * @brief 对话原子节点结构体
 *
 * 承载三段式受控台词拼装规范 (A+B+C Segmented Dialogue Model)：
 * - A 段 (Attitude Prefix): 情绪姿态前缀（如【轻蔑冷笑】、【警惕按刀】）；
 * - B 段 (Core Text): 核心因果剧情台词与契约事实；
 * - C 段 (Tail Remark): 性格短促语尾（如“别怪我没提醒你”、“哼，算你识相”）。
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWDialogueNode
{
	GENERATED_BODY()

	/** @brief 节点唯一命名标识（如 Greeting, ExplainMartialLaw, ThreatenSuccess） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FName NodeID = NAME_None;

	/** @brief 说话者在 UI 顶端显示的本地化名称 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FText SpeakerName;

	/** @brief A 段：NPC 当前心理情绪状态（用于动态派生姿态前缀） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	ECWEmotion Emotion = ECWEmotion::Calm;

	/** @brief 自定义姿态前缀覆盖（若为空，则根据 Emotion 枚举自动映射） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FString CustomAttitudePrefix;

	/** @brief B 段：核心剧情台词内容 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FText DialogueText;

	/** @brief 再次回到或重开此节点时的精简复用台词（避免重复整段开场白） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FText RevisitText;

	/** @brief C 段：个性口吻语尾 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FText TailText;

	/** @brief 当前节点下挂载的决策分支列表 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	TArray<FCWDialogueChoice> Choices;

	/** @brief 是否为终结节点（展示告辞离开或关闭按钮） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	bool bIsExitNode = false;

	/** @brief 进入该节点时自动向单写者世界模拟器触发的因果事件 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FName EventOnEnter = NAME_None;

	/**
	 * @brief 按照 A+B+C 受控范式装配完整台词字符串
	 * @param bIncludeTail 是否包含 C 段语尾（支持语尾冷却抑制复读）
	 * @param bIncludeAttitudePrefix 是否前置拼接 A 段情绪姿态描述
	 */
	FString GetFullDialogueText(bool bIncludeTail = true, bool bIncludeAttitudePrefix = true) const;

	/** @brief 获取 A 段情绪姿态前缀文本 */
	FString GetAttitudePrefixA() const;
};
