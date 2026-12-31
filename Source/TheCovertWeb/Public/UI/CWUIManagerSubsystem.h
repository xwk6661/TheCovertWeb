// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CWUIManagerSubsystem.generated.h"

class ACWHUD;
class UCWHUDRootWidget;
struct FCWInventoryUseResult;
enum class ECWQuestObjectiveState : uint8;
enum class ECWQuestLifecycle : uint8;

/**
 * @enum ECWUIDirtyFlags
 * @brief UI 脏标记位掩码：驱动模态面板按需增量刷新，取代每帧 20 参数全量轮询。
 */
enum class ECWUIDirtyFlags : uint32
{
	None           = 0,
	LiveHUD        = 1u << 0,
	QuestLog       = 1u << 1,
	Map            = 1u << 2,
	Dialogue       = 1u << 3,
	Looting        = 1u << 4,
	Pickpocket     = 1u << 5,
	Trade          = 1u << 6,
	PauseMenu      = 1u << 7,
	Inventory      = 1u << 8,
	Document       = 1u << 9,
	CharacterSheet = 1u << 10,
	AllModals      = QuestLog | Map | Dialogue | Looting | Pickpocket | Trade | PauseMenu | Inventory | Document | CharacterSheet,
	All            = LiveHUD | AllModals
};
ENUM_CLASS_FLAGS(ECWUIDirtyFlags);

/**
 * @struct FCWUIModalVisibilityState
 * @brief 统一的模态面板显隐状态快照（取代 20 布尔参数签名）。
 */
struct THECOVERTWEB_API FCWUIModalVisibilityState
{
	bool bAnyModalOpen = false;
	bool bQuestLogOpen = false;
	bool bMapOpen = false;
	bool bDialogueOpen = false;
	bool bLootingOpen = false;
	bool bPickpocketOpen = false;
	bool bPauseOpen = false;
	bool bInventoryOpen = false;
	bool bDocumentOpen = false;
	bool bCharacterSheetOpen = false;
	bool bTradeOpen = false;

	bool operator==(const FCWUIModalVisibilityState& Other) const
	{
		return bAnyModalOpen == Other.bAnyModalOpen
			&& bQuestLogOpen == Other.bQuestLogOpen
			&& bMapOpen == Other.bMapOpen
			&& bDialogueOpen == Other.bDialogueOpen
			&& bLootingOpen == Other.bLootingOpen
			&& bPickpocketOpen == Other.bPickpocketOpen
			&& bPauseOpen == Other.bPauseOpen
			&& bInventoryOpen == Other.bInventoryOpen
			&& bDocumentOpen == Other.bDocumentOpen
			&& bCharacterSheetOpen == Other.bCharacterSheetOpen
			&& bTradeOpen == Other.bTradeOpen;
	}

	bool operator!=(const FCWUIModalVisibilityState& Other) const
	{
		return !(*this == Other);
	}
};

/**
 * @class UCWUIManagerSubsystem
 * @brief 统一 UMG 管理器与模态状态协调子系统（WBP 设计器树单路径 + 脏标记驱动刷新）。
 *
 * 架构约束：
 *   1. WBP_CWHUDRoot 及全部模态 WBP 为唯一视图树来源，不再保留 C++ 程序化回退树；
 *   2. 所有模态开关、背包/文书/角色档案/暂停/任务日志/浮动反馈业务均由本子系统或独立交互服务承载，
 *      ACWHUD 不再声明任何 friend class；
 *   3. 模态面板通过 MarkDirty / 状态跃迁按需刷新，避免每帧无条件重建 ViewModel。
 */
UCLASS()
class THECOVERTWEB_API UCWUIManagerSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** @brief 取当前世界的 UMG 管理器 */
	static UCWUIManagerSubsystem* Get(const UObject* WorldContext);

	/** @brief 取当前世界玩家控制器对应的 ACWHUD（供玩法层免除重复 Cast<ACWHUD>） */
	static ACWHUD* GetActiveHUD(const UObject* WorldContext);

	/** @brief 当前是否启用 UMG 常驻层（设置 + 控制台覆盖） */
	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsUMGEnabled() const;

	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsQuestLogUMGEnabled() const;

	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsMapUMGEnabled() const;

	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsDialogueUMGEnabled() const;

	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsLootingUMGEnabled() const;

	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsPauseUMGEnabled() const;

	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsInventoryUMGEnabled() const;

	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsCharacterSheetUMGEnabled() const;

	/** @brief 标记指定 UI 区域为脏，触发下一帧增量同步 */
	void MarkDirty(ECWUIDirtyFlags Flags) { PendingDirtyFlags |= Flags; }

	/** @brief 按需创建并绑定 WBP_CWHUDRoot 根控件 */
	UCWHUDRootWidget* EnsureHUDWidget(ACWHUD* HUD);

	/** @brief 基于脏标记与模态跃迁同步 HUD 与模态层（由 ACWHUD::DrawHUD 调度） */
	void RefreshHUD(ACWHUD* HUD, bool bModalOpen);

	/** @brief 销毁控件（HUD EndPlay / 关卡切换） */
	void ReleaseHUDWidget();

	/** @brief 当前 HUD 根控件 */
	UFUNCTION(BlueprintPure, Category = "CW|UI")
	UCWHUDRootWidget* GetHUDWidget() const { return HUDWidget; }

	/** @brief 把当前 UMG 树/状态写入 Saved/umg_hud_probe.json（供外部探针复用） */
	void DumpProbe(ACWHUD* HUD, const FString& OptionalPath = FString()) const;

	// =========================================================================
	// 从原 Private/Core/HUD/* 迁入的统一 HUD 反馈与模态业务入口（零 friend class）
	// =========================================================================

	static void AddFloatingDamage(ACWHUD* HUD, float InDamage, bool bInCrit, const FVector& InWorldLoc);
	static void AddCombatCallout(ACWHUD* HUD, const FString& Label, FLinearColor Color, const FVector& InWorldLoc, bool bEmphasize);
	static void ShowNotification(ACWHUD* HUD, const FString& Message, FLinearColor Color, float Duration);

	static void ToggleInventory(ACWHUD* HUD);
	static void OpenInventory(ACWHUD* HUD);
	static void DropInventoryItem(ACWHUD* HUD, int32 ItemIndex);
	static void UseInventoryItem(ACWHUD* HUD, int32 ItemIndex);
	static bool UseInventoryItemWithResult(ACWHUD* HUD, int32 ItemIndex, FCWInventoryUseResult& OutResult);
	static void CloseInventory(ACWHUD* HUD);
	static void OpenDocumentReader(ACWHUD* HUD, const FText& InTitle, const FText& InBody);
	static void CloseDocumentReader(ACWHUD* HUD);

	static void ToggleCharacterSheet(ACWHUD* HUD);
	static void OpenCharacterSheet(ACWHUD* HUD);
	static void CloseCharacterSheet(ACWHUD* HUD);

	static void OpenPauseMenu(ACWHUD* HUD);
	static void OpenDeathMenu(ACWHUD* HUD);
	static void ClosePauseMenu(ACWHUD* HUD);
	static void TogglePauseMenu(ACWHUD* HUD);
	static void OpenSaveGameBrowser(ACWHUD* HUD);
	static void OpenLoadGameBrowser(ACWHUD* HUD);
	static void BackToPauseMainMenu(ACWHUD* HUD);
	static void RefreshSaveSlotList(ACWHUD* HUD);

	static void ToggleQuestLog(ACWHUD* HUD);
	static void OpenQuestLog(ACWHUD* HUD);
	static void CloseQuestLog(ACWHUD* HUD);

private:
	static bool ResolveUMGEnabledSetting();
	static FString FormatObjectiveStateBadge(ECWQuestObjectiveState State);
	static FString FormatLifecycleBadge(ECWQuestLifecycle Lifecycle);

	UPROPERTY(Transient)
	TObjectPtr<UCWHUDRootWidget> HUDWidget = nullptr;

	ECWUIDirtyFlags PendingDirtyFlags = ECWUIDirtyFlags::All;
	FCWUIModalVisibilityState LastModalState;
	bool bHasSyncedOnce = false;
};
