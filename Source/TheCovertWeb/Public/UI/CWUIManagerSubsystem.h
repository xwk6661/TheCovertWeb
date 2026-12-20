// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CWUIManagerSubsystem.generated.h"

class ACWHUD;
class UCWHUDRootWidget;

/**
 * @class UCWUIManagerSubsystem
 * @brief Phase 3 UMG 化入口：托管 HUD 常驻层控件，并提供 Canvas/UMG 双路径切换。
 *
 * 设计约束：
 *   1. 单一开关：`UCWProjectSettings::bUseUMGUI`，可用控制台 `cw.UI.UMG -1/0/1` 临时覆盖；
 *   2. 控件纯 C++ 构建（WidgetTree），不依赖任何 WBP 资产，干净检出即可运行；
 *   3. 创建失败/树未构建时返回 nullptr，ACWHUD 自动回退 Canvas，绝不出现"无 HUD"；
 *   4. 逐面板迁移：常驻层 + 任务日志（B1）+ 对话/交涉（B2）+ 搜刮/扒窃（B3）
 *      + 暂停/存档/读档（B4）+ 背包/文书（B5）+ 角色档案（B6）已接管；其余模态仍走 Canvas，可用
 *      `cw.UI.UMG.QuestLog`、`cw.UI.UMG.Dialogue`、`cw.UI.UMG.Looting`、
 *      `cw.UI.UMG.Pause`、`cw.UI.UMG.Inventory`、`cw.UI.UMG.CharacterSheet`
 *      单独回退对应面板。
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

	/** @brief 当前是否启用 UMG 常驻层（设置 + 控制台覆盖） */
	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsUMGEnabled() const;

	/** @brief 任务日志面板是否由 UMG 接管（受 cw.UI.UMG.QuestLog 独立覆盖） */
	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsQuestLogUMGEnabled() const;

	/** @brief 商路地图面板是否由 UMG 接管（受 cw.UI.UMG.Map 独立覆盖） */
	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsMapUMGEnabled() const;

	/** @brief 对话/交涉面板是否由 UMG 接管（受 cw.UI.UMG.Dialogue 独立覆盖） */
	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsDialogueUMGEnabled() const;

	/** @brief 搜刮/扒窃面板是否由 UMG 接管（受 cw.UI.UMG.Looting 独立覆盖） */
	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsLootingUMGEnabled() const;

	/** @brief 暂停/存档/读档面板是否由 UMG 接管（受 cw.UI.UMG.Pause 独立覆盖） */
	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsPauseUMGEnabled() const;

	/** @brief 背包/文书面板是否由 UMG 接管（受 cw.UI.UMG.Inventory 独立覆盖） */
	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsInventoryUMGEnabled() const;

	/** @brief 角色档案面板是否由 UMG 接管（受 cw.UI.UMG.CharacterSheet 独立覆盖） */
	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsCharacterSheetUMGEnabled() const;

	/** @brief 按需创建 HUD 根控件；不可用或创建失败返回 nullptr */
	UCWHUDRootWidget* EnsureHUDWidget(ACWHUD* HUD);

	/** @brief 每帧刷新 HUD 数据（HUD::DrawHUD 调用） */
	void RefreshHUD(ACWHUD* HUD, bool bModalOpen);

	/** @brief 销毁控件（HUD EndPlay / 关卡切换） */
	void ReleaseHUDWidget();

	/** @brief 当前 HUD 根控件 */
	UFUNCTION(BlueprintPure, Category = "CW|UI")
	UCWHUDRootWidget* GetHUDWidget() const { return HUDWidget; }

	/** @brief 把当前 UMG 树/状态写入 Saved/umg_hud_probe.json（无头验收） */
	void DumpProbe(ACWHUD* HUD, const FString& OptionalPath = FString()) const;

	/** @brief Run Stage 2 hybrid Dialogue & Bark live probe */
	static void RunStage2UIProbe(UWorld* World, bool bExitOnComplete);

	/** @brief Run Stage 3 Enhanced Input full-keyplate live probe */
	static void RunStage3InputProbe(UWorld* World, bool bExitOnComplete);

private:
	/** @brief 控制台覆盖优先；未覆盖时读 Project Settings */
	static bool ResolveUMGEnabledSetting();

	UPROPERTY(Transient)
	TObjectPtr<UCWHUDRootWidget> HUDWidget = nullptr;
};
