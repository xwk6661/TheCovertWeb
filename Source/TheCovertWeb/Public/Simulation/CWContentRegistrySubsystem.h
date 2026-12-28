// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "GameplayTagContainer.h"
#include "Core/CWContentPackTypes.h"
#include "Core/Scene/CWSceneDefinitionDataAsset.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "CWContentRegistrySubsystem.generated.h"

/**
 * @class UCWContentRegistrySubsystem
 * @brief 运行期数据驱动世界内容注册表（替代各模块内场景硬编码）
 *
 * 挂载于 UWorld 生命周期，由 UCWSceneSetupSubsystem::SetupFromDefinition 自动填充，
 * 向因果本体库、交互规则、对话组装、知识传播、任务中枢与 AI 规划器提供零硬编码只读查询。
 */
UCLASS()
class THECOVERTWEB_API UCWContentRegistrySubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** @brief 获取当前世界注册表（WorldContext 为空时回退至最近激活的活动注册表） */
	static UCWContentRegistrySubsystem* Get(const UObject* WorldContext = nullptr);

	/** @brief 清空并重新装载一份场景/内容包定义 */
	void RegisterContentPack(const UCWSceneDefinitionDataAsset* Definition);

	/**
	 * @brief [P0-2] 叠加式内容注入：只合并文案/派系/地标等元数据，不改变「是否已装载内容包」状态。
	 *
	 * 用于程序化构建的遗留场景（如 CWTownSceneBuilder 手工搭建的城镇），
	 * 使其同样满足「场景资产唯一来源」而不触发内容包专属 HUD/装配分支。
	 */
	void ApplyContentOverlay(const UCWSceneDefinitionDataAsset* Definition);

	/** @brief 清空已加载内容包数据 */
	void ClearRegistry();

	FName GetActivePackID() const { return ActivePackID; }
	FString GetActiveSceneName() const { return ActiveSceneName; }
	bool HasLoadedContentPack() const { return bHasLoadedPack; }

	const FCWContentItemSpec* FindItemSpec(FName ItemID) const { return ItemSpecs.Find(ItemID); }
	const TMap<FName, FCWContentItemSpec>& GetItemSpecMap() const { return ItemSpecs; }
	const FCWSceneNPCSpec* FindNPCSpec(FName NPCID) const { return NPCSpecs.Find(NPCID); }
	const TMap<FName, FCWSceneNPCSpec>& GetNPCSpecMap() const { return NPCSpecs; }
	const FCWContentZoneSpec* FindZoneSpec(FName ZoneID) const { return ZoneSpecs.Find(ZoneID); }
	const FCWScenePropSpec* FindPropSpec(FName PropID) const { return PropSpecs.Find(PropID); }
	const TMap<FName, FCWScenePropSpec>& GetPropSpecMap() const { return PropSpecs; }
	const FCWContentFactionSpec* FindFactionSpec(FName FactionID) const { return FactionSpecs.Find(FactionID); }

	TArray<ECWCausalProperty> GetEntityProperties(FName EntityID) const;
	bool ItemHasCausalTag(FName ItemID, const FString& TagName) const;
	TArray<ECWNPCCapability> GetNPCCapabilities(FName NPCID) const;
	bool CanPlantItem(FName ItemID) const;
	bool IsContrabandItem(FName ItemID) const;
	bool IsNPCAuthority(FName NPCID, FName RoleTag, const TArray<FName>& ExtraCapabilities) const;

	FString ResolveEntityDisplayName(FName EntityID) const;
	bool TryFindZoneArchwayWaypoint(FName ZoneID, const FVector& ActorLocation, FVector& OutWaypoint) const;
	bool IsPropagatableEventTag(const FGameplayTag& EventTag) const;

	const FCWContentInteractionRule* FindInteractionRule(
		FName TriggerAction,
		FName ActorNPCID = NAME_None,
		FName TargetID = NAME_None,
		FName RequiredItemOrFactID = NAME_None) const;

	const TArray<FCWContentInteractionRule>& GetAllInteractionRules() const { return InteractionRules; }
	const TArray<FCWContentDialogueRule>& GetDialogueRules() const { return DialogueRules; }
	const TArray<FCWContentEvidenceWeightRule>& GetEvidenceWeightRules() const { return EvidenceWeightRules; }
	const TArray<FCWContentQuestFrameSpec>& GetQuestFrames() const { return QuestFrames; }
	const TArray<FCWContentFactionSpec>& GetAllFactions() const { return FactionList; }
	const TArray<FCWContentZoneSpec>& GetAllZones() const { return ZoneList; }
	const TArray<FCWContentCompassPOI>& GetCompassPOIs() const { return CompassPOIs; }
	const TArray<FName>& GetExposedWorldTruthKeys() const { return ExposedWorldTruthKeys; }

	FString GetLLMPrompt(const FString& Key, const FString& DefaultValue = TEXT("")) const;
	FString GetMetadataString(FName Key, const FString& DefaultValue = TEXT("")) const;

	/**
	 * @brief [P0-2] 空安全静态取文案：注册表缺失时直接返回 DefaultValue。
	 * 供渲染/交互等高频调用点使用，避免每处手写 nullptr 判定。
	 */
	static FString ResolveMetadataString(const UObject* WorldContext, FName Key, const FString& DefaultValue = TEXT(""));

	/** @brief [P0-2] 空安全静态取实体显示名：注册表缺失或未登记时返回 DefaultValue。 */
	static FString ResolveEntityDisplayName(const UObject* WorldContext, FName EntityID, const FString& DefaultValue);

	/** @brief [P0-2] 取存档定位地标表（无内容包时返回空数组，调用方走 MetadataStrings 兜底） */
	const TArray<FCWContentSavePOI>& GetSaveLandmarks() const { return SaveLandmarks; }

	/** @brief [P2-5] 结构化权威判定：仅凭 RoleTag 权威标签表 + 派系能力位，无字符串兜底 */
	bool IsAuthorityRole(FName RoleTag) const;

	/** @brief [v12] 全仓唯一敌对关系阈值裁判（法外/销赃/走私角色 -75，其余 -50） */
	int32 GetHostileRelationThreshold(FName NPCID) const;

	/** @brief [v12] 全仓唯一敌对关系判定（关系值 <= 阈值即敌对，与目击命案扣 -50 严格对齐） */
	bool IsRelationHostileForNPC(FName NPCID, int32 RelationScore) const;

	/**
	 * @brief [P2-5] 空安全静态入口：按 NPC 实体判定是否具备守卫/权威职能。
	 *
	 * 全仓「守卫协同 / 守卫不溃逃 / 权威通报」等逻辑的唯一判定入口，
	 * 取代原先散落的 RoleName.Contains("Guard") / NPCID.Contains("Guard") 字符串猜测。
	 */
	static bool IsAuthorityNPC(const class ACWNPCCharacter* NPC);

	/** @brief [P2-5] 查询实体所属派系规格（内容包 NPC 规格 → 运行时注册的实体派系 → FactionID） */
	const FCWContentFactionSpec* FindFactionOfEntity(FName EntityID) const;

	/**
	 * @brief [P2-5] 运行时登记实体所属派系（程序化生成的 NPC 不在内容包 NPCSpecs 内，需显式登记）
	 * @note 由 ACWNPCCharacter::BeginPlay / EndPlay 维护，保证结构化判定覆盖全部在场实体
	 */
	void RegisterEntityFaction(FName EntityID, FName FactionID);
	void UnregisterEntityFaction(FName EntityID);

	static bool ParseCausalPropertyName(FName PropName, ECWCausalProperty& OutProp);
	static bool ParseNPCCapabilityName(FName CapName, ECWNPCCapability& OutCap);

private:
	static TWeakObjectPtr<UCWContentRegistrySubsystem> ActiveRegistryWeak;

	bool bHasLoadedPack = false;
	FName ActivePackID = NAME_None;
	FString ActiveSceneName;

	TMap<FName, FCWContentItemSpec> ItemSpecs;
	TMap<FName, FCWSceneNPCSpec> NPCSpecs;
	TMap<FName, FCWContentZoneSpec> ZoneSpecs;
	TMap<FName, FCWScenePropSpec> PropSpecs;
	TMap<FName, FCWContentFactionSpec> FactionSpecs;
	TMap<FName, FString> EntityDisplayNames;

	TArray<FCWContentFactionSpec> FactionList;
	TArray<FCWContentZoneSpec> ZoneList;
	TArray<FCWContentInteractionRule> InteractionRules;
	TArray<FCWContentDialogueRule> DialogueRules;
	TArray<FCWContentEvidenceWeightRule> EvidenceWeightRules;
	TArray<FCWContentQuestFrameSpec> QuestFrames;
	TArray<FCWContentCompassPOI> CompassPOIs;
	TArray<FCWContentSavePOI> SaveLandmarks;   // [P0-2] 存档定位地标（可选节）
	TArray<FName> ExposedWorldTruthKeys;
	TArray<FString> PropagatableEventTagPrefixes;
	TArray<FName> AuthorityRoleTags;

	TMap<FString, FString> LLMSystemPrompts;
	TMap<FName, FString> MetadataStrings;
	TMap<FName, FName> EntityFactionOverrides;   // [P2-5] 运行时实体 → 派系
};
