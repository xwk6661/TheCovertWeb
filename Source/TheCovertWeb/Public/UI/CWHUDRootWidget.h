// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Blueprint/UserWidget.h"
#include "UI/CWDocumentViewModel.h"
#include "UI/CWPauseMenuViewModel.h"
#include "UI/CWLootingViewModel.h"
#include "UI/CWCharacterSheetViewModel.h"
#include "UI/CWMapViewModel.h"
#include "UI/CWQuestLogViewModel.h"
#include "UI/CWUserWidget.h"
#include "CWHUDRootWidget.generated.h"

class ACWHUD;
class FJsonObject;
class UBorder;
class UButton;
class UCanvasPanel;
class UCanvasPanelSlot;
class UHorizontalBox;
class UImage;
class UScrollBox;
class USizeBox;
class UTextBlock;
class UTexture2D;
class UVerticalBox;
class UWidget;
class UCWInventoryController;
class UCWInventoryScreenWidget;
class UCWDocumentController;
class UCWDocumentReaderWidget;
class UCWQuestLogWidget;
class UCWMapWidget;
class UCWPauseMenuWidget;
class UCWLootingWidget;
class UCWCharacterSheetPanelWidget;
class UCWDialogueController;
class UCWDialogueWidget;
class UCWHUDCharacterSheetController;
class UCWHUDStatusController;
class UCWHUDCompassWidget;
class UCWHUDCenterReticleWidget;
class UCWHUDInteractionPromptWidget;
class UCWHUDSituationWidget;
class UCWHUDVitalsWidget;
class UCWHUDCombatOverlayWidget;
class UCWHUDNotificationStackWidget;
class UCWLootingController;
class UCWOverheadBarkWidget;
class UCWPauseMenuController;
class UCWQuestLogController;
class UCWMapController;
struct FCWPauseMenuViewModel;
struct FCWLootingViewModel;
struct FCWPickpocketViewModel;
struct FCWDocumentViewModel;
struct FCWQuestLogViewModel;
struct FCWCharacterSheetViewModel;
struct FCWDialogueViewModel;
struct FCWInventoryScreenViewModel;
struct FCWHUDStatusViewModel;
struct FSlateBrush;

/**
 * @class UCWHUDRootWidget
 * @brief Phase 3 常驻 HUD 的纯 C++ UMG 根控件。
 *
 * 覆盖范围（当前）：
 *   - 420px 罗盘与 POI 标记；
 *   - 准星 / 潜行徽章 / 锁定标记；
 *   - 世界锚点交互提示（含目击视线副标）；
 *   - 右上局势卡（含任务摘要与感知图例）；
 *   - 左下生命/行动点/精力/架势四条与敌人血条；
 *   - 浮动伤害、通知队列、操作指南卡片；
 *   - 任务日志只读模态（批次 B1，12 行任务卡 + 每卡 4 条目标）；
 *   - 对话/交涉模态（批次 B2，4 张池化选项卡 + 打字机 + 6 行记录抽屉）；
 *   - 搜刮/扒窃模态（批次 B3，8 行搜刮池 + 6+6 行窃取/栽赃池）；
 *   - 暂停/存档/读档模态（批次 B4，8 项主菜单 + 5 槽保存 + 6 槽读取/删除）；
 *   - 背包/文书模态（批次 B5，5×4 物品网格 + 检视面板 + 羊皮纸阅读器）；
 *   - 角色档案模态（批次 B6，三栏 SPECIAL/技能加点 + 生命/负重/通缉摘要）。
 *
 * 所有布局在 `RefreshFromHUD` 中按当前视口与 UI 缩放推导；控件只创建一次，
 * 数据变化只改文本/尺寸/可见性，不在 Tick 里重建渲染树。
 */
UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWHUDRootWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWHUDRootWidget(const FObjectInitializer& ObjectInitializer);

	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/** @brief 构建或绑定 WidgetTree（优先绑定 WBP_CWHUDRoot 设计器树，幂等） */
	void EnsureProgrammaticWidgetTree();

	/** @brief 绑定 WBP_CWHUDRoot 设计器控件树（前后端分离；成功返回 true） */
	bool BindDesignerWidgetTree();

	/** @brief 是否已绑定 WBP_CWHUDRoot 设计器控件树 */
	bool IsDesignerTreeBound() const { return bDesignerTreeBound; }

	/** @brief 每帧用 ACWHUD 的权威状态刷新控件 */
	void RefreshFromHUD(ACWHUD* HUD, bool bModalOpen,
		bool bQuestLogOpen, bool bQuestLogUMGActive,
		bool bMapOpen, bool bMapUMGActive,
		bool bDialogueOpen, bool bDialogueUMGActive,
		bool bLootingOpen, bool bLootingUMGActive,
		bool bPickpocketOpen, bool bPickpocketUMGActive,
		bool bPauseOpen, bool bPauseUMGActive,
		bool bInventoryOpen, bool bInventoryUMGActive,
		bool bDocumentOpen, bool bDocumentUMGActive,
		bool bCharacterSheetOpen, bool bCharacterSheetUMGActive);

	/** @brief WidgetTree 是否已成功构建 */
	bool IsTreeBuilt() const { return bProgrammaticTreeBuilt; }

	// ------------------------------------------------------------------
	// UE 编辑器可视化定制接口（在 WBP_CWHUDRoot 蓝图子类 Details 面板直接编辑）
	// ------------------------------------------------------------------

	/** @brief 贴图资产覆写表：键为 UIKit AssetId（如 UI_Panel_ModalGold / UI_Btn_Primary_Normal），设置后优先替代默认贴图 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI Theme")
	TMap<FName, TObjectPtr<UTexture2D>> TextureOverrides;

	/** @brief 九宫格边距覆写表（单位：原图像素 L, T, R, B），用于在编辑器中微调任意面板或按钮的九宫格切分 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI Theme")
	TMap<FName, FVector4> NineSliceMarginOverrides;

	/** @brief 模态大面板九宫格四角最大渲染像素（防止高分图雕花过厚） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI Theme", meta = (ClampMin = "4.0", ClampMax = "64.0"))
	float ModalMaxCornerPxOverride = 20.0f;

	/** @brief 子卡片/侧边卡片九宫格四角最大渲染像素 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI Theme", meta = (ClampMin = "4.0", ClampMax = "64.0"))
	float CardMaxCornerPxOverride = 16.0f;

	/** @brief 按钮/页签九宫格四角最大渲染像素 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI Theme", meta = (ClampMin = "4.0", ClampMax = "48.0"))
	float BtnMaxCornerPxOverride = 14.0f;

	/** @brief 全局 UI 缩放倍率（1.0 为自适应基准，可在蓝图或运行时微调） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI Layout", meta = (ClampMin = "0.5", ClampMax = "2.0"))
	float UIScaleMultiplier = 1.0f;

	/** @brief 右上局势卡/感知图例/操作指南等侧边卡片的内边距（默认左侧留足 40px 避开金色饰条） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI Layout")
	FMargin SideCardPadding = FMargin(40.0f, 14.0f, 18.0f, 14.0f);

	/** @brief 蓝图可调用：修改覆写表或主题参数后，标记下一帧重新应用所有静态画刷与样式 */
	UFUNCTION(BlueprintCallable, Category = "CW|UI Theme")
	void RefreshThemeBrushes();

	/** @brief 蓝图扩展事件：每次主题画刷应用完成后触发，可在蓝图子类中叠加额外动效或自定义样式 */
	UFUNCTION(BlueprintImplementableEvent, Category = "CW|UI Theme")
	void OnHUDThemeApplied();

	/** @brief 递归统计当前树中的控件数量（诊断用） */
	int32 CountWidgets() const;

	/** @brief 输出验收探针字段 */
	void DumpProbeJson(const TSharedRef<FJsonObject>& Out) const;

	// ------------------------------------------------------------------
	// Designer-authored modular HUD sub-widget bindings (WBP_CWHUDRoot)
	// ------------------------------------------------------------------
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UCanvasPanel> HUDRootCanvas = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UCanvasPanel> HUDLayer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UCanvasPanel> ModalLayer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UCanvasPanel> NotificationLayer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UCWHUDCompassWidget> CompassWidget = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UCWHUDCenterReticleWidget> CenterReticleWidget = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UCWHUDInteractionPromptWidget> InteractionPromptWidget = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UCWHUDSituationWidget> SituationWidget = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UCWHUDVitalsWidget> VitalsWidget = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UCWHUDCombatOverlayWidget> CombatOverlayWidget = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UCWHUDNotificationStackWidget> NotificationStackWidget = nullptr;

private:
	// Legacy flat HUD widget pointers used only by the !bDesignerTreeBound programmatic fallback
	UPROPERTY(Transient) TObjectPtr<UCanvasPanel> CompassHost = nullptr;
	UPROPERTY(Transient) TObjectPtr<UImage> CompassTrack = nullptr;
	UPROPERTY(Transient) TObjectPtr<UImage> CompassPointer = nullptr;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanel> CrosshairCanvas = nullptr;
	UPROPERTY(Transient) TObjectPtr<UImage> CrosshairTexture = nullptr;
	UPROPERTY(Transient) TObjectPtr<UBorder> StealthBorder = nullptr;
	UPROPERTY(Transient) TObjectPtr<USizeBox> StealthIconBox = nullptr;
	UPROPERTY(Transient) TObjectPtr<UImage> StealthIcon = nullptr;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> StealthText = nullptr;
	UPROPERTY(Transient) TObjectPtr<UBorder> PromptBorder = nullptr;
	UPROPERTY(Transient) TObjectPtr<USizeBox> PromptKeycapBox = nullptr;
	UPROPERTY(Transient) TObjectPtr<UImage> PromptKeycap = nullptr;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PromptText = nullptr;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PromptAnchorGlyph = nullptr;
	UPROPERTY(Transient) TObjectPtr<UBorder> PromptSubBorder = nullptr;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PromptSubText = nullptr;
	UPROPERTY(Transient) TObjectPtr<UBorder> SituationBorder = nullptr;
	UPROPERTY(Transient) TObjectPtr<USizeBox> SituationSizeBox = nullptr;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SituationTitle = nullptr;
	UPROPERTY(Transient) TObjectPtr<UImage> SituationDivider = nullptr;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> SituationBodyBox = nullptr;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SituationFooter = nullptr;
	UPROPERTY(Transient) TObjectPtr<UBorder> PerceptionLegendBorder = nullptr;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PerceptionLegendTitle = nullptr;
	UPROPERTY(Transient) TObjectPtr<UBorder> CombatBorder = nullptr;
	UPROPERTY(Transient) TObjectPtr<UBorder> CombatStateBorder = nullptr;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CombatStateText = nullptr;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanel> EnemyBarCanvas = nullptr;
	UPROPERTY(Transient) TObjectPtr<UImage> EnemyHpBg = nullptr;
	UPROPERTY(Transient) TObjectPtr<UImage> EnemyHpFill = nullptr;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> EnemyText = nullptr;
	UPROPERTY(Transient) TObjectPtr<UImage> EnemyPoiseBg = nullptr;
	UPROPERTY(Transient) TObjectPtr<UImage> EnemyPoiseFill = nullptr;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanel> LockOnCanvas = nullptr;
	UPROPERTY(Transient) TObjectPtr<UImage> LockOnImage = nullptr;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> LockOnText = nullptr;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> NotificationVBox = nullptr;
	UPROPERTY(Transient) TObjectPtr<UBorder> ControlsHelpBorder = nullptr;
	void EnsureWhiteTexture();
	void EnsureControllersInitialized();
	void EnsureModalSubWidgetsMounted();
	void ApplyThemeOverridesIfNeeded();

	// ---- 构建 ----
	void BuildCompass();
	void BuildQuestLog();
	void BuildMap();
	void BuildDialogue();
	void BuildLooting();
	void BuildPickpocketing();
	void BuildPauseMenu();
	void BuildSaveBrowser();
	void BuildLoadBrowser();
	void BuildInventory();
	void BuildDocument();
	void BuildCharacterSheet();
	void BuildCrosshair();
	void BuildStealthBadge();
	void BuildPrompt();
	void BuildSituationCard();
	void BuildCombatPanel();
	void BuildEnemyBar();
	void BuildLockOn();
	void BuildFloatingDamagePool();
	void BuildOverheadBarkPool();
	void BuildNotifications();
	void BuildControlsHelp();
	void BuildPerceptionLegend();

	// ---- 刷新 ----
	void RefreshQuestLog(const FCWQuestLogViewModel& ViewModel, float ViewW, float ViewH, float S);
	void RefreshMap(const FCWMapViewModel& ViewModel);
	void RefreshDialogue(const FCWDialogueViewModel& ViewModel, float ViewW, float ViewH, float S);
	void RefreshLooting(const FCWLootingViewModel& ViewModel, float ViewW, float ViewH, float S);
	void RefreshPickpocketing(const FCWPickpocketViewModel& ViewModel, float ViewW, float ViewH, float S);
	void RefreshPauseMenu(const FCWPauseMenuViewModel& ViewModel, float ViewW, float ViewH, float S);
	void RefreshInventory(const FCWInventoryScreenViewModel& ViewModel, bool bShow,
		float ViewW, float ViewH, float S);
	void RefreshDocument(const FCWDocumentViewModel& ViewModel, float ViewW, float ViewH, float S);
	void RefreshCharacterSheet(const FCWCharacterSheetViewModel& ViewModel, bool bShow,
		float ViewW, float ViewH, float S);
	void RefreshCompass(const FCWHUDStatusViewModel& ViewModel, float CenterX, float TopY, float S);
	void RefreshCrosshair(const FCWHUDStatusViewModel& ViewModel, float S);
	void RefreshStealthBadge(const FCWHUDStatusViewModel& ViewModel, float S);
	void RefreshPrompt(const FCWHUDStatusViewModel& ViewModel, float ViewW, float ViewH, float S);
	void RefreshSituation(const FCWHUDStatusViewModel& ViewModel, float ViewW, float S);
	void RefreshCombat(const FCWHUDStatusViewModel& ViewModel, float S);
	void RefreshEnemyBar(const FCWHUDStatusViewModel& ViewModel, float ViewW, float S);
	void RefreshLockOn(const FCWHUDStatusViewModel& ViewModel, float S);
	void RefreshFloatingDamage(const FCWHUDStatusViewModel& ViewModel, float S, bool bAdvanceLife);
	void RefreshOverheadBarks(const FCWHUDStatusViewModel& ViewModel, float ViewW, float ViewH, float S);
	void RefreshNotifications(const FCWHUDStatusViewModel& ViewModel, float ViewW, float S);
	void RefreshControlsHelp(const FCWHUDStatusViewModel& ViewModel);

	// ---- 对话 UMG 交互（按钮事件直接转交 ACWHUD 单写者状态）----
	UFUNCTION()
	void HandleDialogueCloseClicked();

	UFUNCTION()
	void HandleDialogueHistoryToggleClicked();

	UFUNCTION()
	void HandleDialogueHistoryUpClicked();

	UFUNCTION()
	void HandleDialogueHistoryDownClicked();

	UFUNCTION()
	void HandleDialogueSpeechClicked();

	UFUNCTION()
	void HandleDialogueScrollUpClicked();

	UFUNCTION()
	void HandleDialogueScrollDownClicked();

	UFUNCTION()
	void HandleDialogueOption0Clicked();

	UFUNCTION()
	void HandleDialogueOption1Clicked();

	UFUNCTION()
	void HandleDialogueOption2Clicked();

	UFUNCTION()
	void HandleDialogueOption3Clicked();

	// ---- 搜刮 UMG 交互 ----
	UFUNCTION()
	void HandleLootCloseClicked();

	UFUNCTION()
	void HandleLootTakeAllClicked();

	UFUNCTION()
	void HandleLootRow0Clicked();

	UFUNCTION()
	void HandleLootRow1Clicked();

	UFUNCTION()
	void HandleLootRow2Clicked();

	UFUNCTION()
	void HandleLootRow3Clicked();

	UFUNCTION()
	void HandleLootRow4Clicked();

	UFUNCTION()
	void HandleLootRow5Clicked();

	UFUNCTION()
	void HandleLootRow6Clicked();

	UFUNCTION()
	void HandleLootRow7Clicked();

	// ---- 扒窃 UMG 交互 ----
	UFUNCTION()
	void HandlePickpocketCloseClicked();

	UFUNCTION()
	void HandlePickpocketStealTabClicked();

	UFUNCTION()
	void HandlePickpocketPlantTabClicked();

	UFUNCTION()
	void HandlePickpocketStealRow0Clicked();

	UFUNCTION()
	void HandlePickpocketStealRow1Clicked();

	UFUNCTION()
	void HandlePickpocketStealRow2Clicked();

	UFUNCTION()
	void HandlePickpocketStealRow3Clicked();

	UFUNCTION()
	void HandlePickpocketStealRow4Clicked();

	UFUNCTION()
	void HandlePickpocketStealRow5Clicked();

	UFUNCTION()
	void HandlePickpocketPlantRow0Clicked();

	UFUNCTION()
	void HandlePickpocketPlantRow1Clicked();

	UFUNCTION()
	void HandlePickpocketPlantRow2Clicked();

	UFUNCTION()
	void HandlePickpocketPlantRow3Clicked();

	UFUNCTION()
	void HandlePickpocketPlantRow4Clicked();

	UFUNCTION()
	void HandlePickpocketPlantRow5Clicked();

	// ---- 暂停 / 存档 / 读档 UMG 交互 ----
	UFUNCTION()
	void HandlePauseResumeClicked();

	UFUNCTION()
	void HandlePauseCharacterClicked();

	UFUNCTION()
	void HandlePauseInventoryClicked();

	UFUNCTION()
	void HandlePauseSaveClicked();

	UFUNCTION()
	void HandlePauseLoadClicked();

	UFUNCTION()
	void HandlePauseQuickSaveClicked();

	UFUNCTION()
	void HandlePauseQuickLoadClicked();

	UFUNCTION()
	void HandlePauseQuitClicked();

	UFUNCTION()
	void HandleSaveBackClicked();

	UFUNCTION()
	void HandleSaveNewClicked();

	UFUNCTION()
	void HandleSaveRow0Clicked();

	UFUNCTION()
	void HandleSaveRow1Clicked();

	UFUNCTION()
	void HandleSaveRow2Clicked();

	UFUNCTION()
	void HandleSaveRow3Clicked();

	UFUNCTION()
	void HandleSaveRow4Clicked();

	UFUNCTION()
	void HandleLoadBackClicked();

	UFUNCTION()
	void HandleLoadRow0Clicked();

	UFUNCTION()
	void HandleLoadRow1Clicked();

	UFUNCTION()
	void HandleLoadRow2Clicked();

	UFUNCTION()
	void HandleLoadRow3Clicked();

	UFUNCTION()
	void HandleLoadRow4Clicked();

	UFUNCTION()
	void HandleLoadRow5Clicked();

	UFUNCTION()
	void HandleLoadDelete0Clicked();

	UFUNCTION()
	void HandleLoadDelete1Clicked();

	UFUNCTION()
	void HandleLoadDelete2Clicked();

	UFUNCTION()
	void HandleLoadDelete3Clicked();

	UFUNCTION()
	void HandleLoadDelete4Clicked();

	UFUNCTION()
	void HandleLoadDelete5Clicked();

	// ---- 背包 / 文书 UMG 交互 ----
	UFUNCTION()
	void HandleInventoryCloseClicked();

	UFUNCTION()
	void HandleInventoryCharacterTabClicked();

	UFUNCTION()
	void HandleInventoryFilter0Clicked();

	UFUNCTION()
	void HandleInventoryFilter1Clicked();

	UFUNCTION()
	void HandleInventoryFilter2Clicked();

	UFUNCTION()
	void HandleInventoryFilter3Clicked();

	UFUNCTION()
	void HandleInventoryFilter4Clicked();

	UFUNCTION()
	void HandleInventorySlot0Clicked();

	UFUNCTION()
	void HandleInventorySlot1Clicked();

	UFUNCTION()
	void HandleInventorySlot2Clicked();

	UFUNCTION()
	void HandleInventorySlot3Clicked();

	UFUNCTION()
	void HandleInventorySlot4Clicked();

	UFUNCTION()
	void HandleInventorySlot5Clicked();

	UFUNCTION()
	void HandleInventorySlot6Clicked();

	UFUNCTION()
	void HandleInventorySlot7Clicked();

	UFUNCTION()
	void HandleInventorySlot8Clicked();

	UFUNCTION()
	void HandleInventorySlot9Clicked();

	UFUNCTION()
	void HandleInventorySlot10Clicked();

	UFUNCTION()
	void HandleInventorySlot11Clicked();

	UFUNCTION()
	void HandleInventorySlot12Clicked();

	UFUNCTION()
	void HandleInventorySlot13Clicked();

	UFUNCTION()
	void HandleInventorySlot14Clicked();

	UFUNCTION()
	void HandleInventorySlot15Clicked();

	UFUNCTION()
	void HandleInventorySlot16Clicked();

	UFUNCTION()
	void HandleInventorySlot17Clicked();

	UFUNCTION()
	void HandleInventorySlot18Clicked();

	UFUNCTION()
	void HandleInventorySlot19Clicked();

	UFUNCTION()
	void HandleInventoryUseClicked();

	UFUNCTION()
	void HandleInventoryDropClicked();

	UFUNCTION()
	void HandleDocumentCloseClicked();

	UFUNCTION()
	void HandleDocumentReaderAction(ECWDocumentAction Action);

	UFUNCTION()
	void HandlePauseMenuWidgetAction(ECWPauseMenuAction Action, int32 Value);

	UFUNCTION()
	void HandleLootingWidgetAction(ECWLootingAction Action, int32 Value);

	UFUNCTION()
	void HandleCharacterSheetPanelAction(ECWCharacterSheetPanelAction Action, FName TargetName);

	UFUNCTION()
	void HandleMapAction(ECWMapAction Action, FName TargetName);

	UFUNCTION()
	void HandleQuestLogAction(ECWQuestLogAction Action, FName TargetName);

	// ---- 角色档案 UMG 交互 ----
	UFUNCTION()
	void HandleCharacterSheetCloseClicked();

	UFUNCTION()
	void HandleCharacterSheetInventoryTabClicked();

	UFUNCTION()
	void HandleCharacterStatPlus0Clicked();

	UFUNCTION()
	void HandleCharacterStatPlus1Clicked();

	UFUNCTION()
	void HandleCharacterStatPlus2Clicked();

	UFUNCTION()
	void HandleCharacterStatPlus3Clicked();

	UFUNCTION()
	void HandleCharacterStatPlus4Clicked();

	UFUNCTION()
	void HandleCharacterStatPlus5Clicked();

	UFUNCTION()
	void HandleCharacterStatPlus6Clicked();

	UFUNCTION()
	void HandleCharacterSkillPlus0Clicked();

	UFUNCTION()
	void HandleCharacterSkillPlus1Clicked();

	UFUNCTION()
	void HandleCharacterSkillPlus2Clicked();

	UFUNCTION()
	void HandleCharacterSkillPlus3Clicked();

	UFUNCTION()
	void HandleCharacterSkillPlus4Clicked();

	UFUNCTION()
	void HandleCharacterSkillPlus5Clicked();

	UFUNCTION()
	void HandleCharacterSkillPlus6Clicked();

	// ---- 小工具 ----
	UTextBlock* MakeText(const TCHAR* Name, int32 FontSize, const FLinearColor& Color, bool bShadow = true);
	UImage* MakeImage(const TCHAR* Name, const FLinearColor& Color);
	UBorder* MakeBorder(const TCHAR* Name, const FLinearColor& Color, const FMargin& InPadding);
	UCanvasPanelSlot* AddToCanvas(UWidget* Child, const FAnchors& Anchors, const FVector2D& Alignment,
		const FVector2D& Position, const FVector2D& Size, bool bAutoSize = false);
	UCanvasPanelSlot* AddToPanel(UCanvasPanel* Parent, UWidget* Child, const FAnchors& Anchors,
		const FVector2D& Alignment, const FVector2D& Position, const FVector2D& Size, bool bAutoSize = false);
	bool ApplyTextureOrTint(UImage* Image, FName AssetId, const FLinearColor& FallbackTint, bool bNineSlice = false,
		float MaxCornerPx = 0.0f);
	FSlateBrush MakeAssetBrush(FName AssetId, const FLinearColor& FallbackTint, bool bNineSlice = false,
		const FLinearColor& AssetTint = FLinearColor::White, float MaxCornerPx = 0.0f) const;
	UButton* MakeButton(const TCHAR* Name, FName NormalAssetId, FName HoverAssetId,
		const FLinearColor& FallbackNormal, const FLinearColor& FallbackHovered, bool bNineSlice = false,
		const FLinearColor& NormalAssetTint = FLinearColor::White,
		const FLinearColor& HoverAssetTint = FLinearColor::White);
	static float EstimateTextWidth(const FString& Text, float FontSize);
	static FString FormatLifecycleBadge(uint8 Lifecycle);
	static FString FormatObjectiveStateBadge(uint8 State);

	// ---- 树节点 ----
	TObjectPtr<UCanvasPanel> RootCanvas = nullptr;
	TObjectPtr<UTexture2D> WhiteTexture = nullptr;

	// ---- 任务日志模态（Phase 3 批次 B1）----
	TObjectPtr<UCanvasPanel> QuestLogPanel = nullptr;
	TObjectPtr<UImage> QuestLogScrim = nullptr;
	TObjectPtr<UImage> QuestLogPanelBg = nullptr;
	TObjectPtr<UImage> QuestLogHeaderBg = nullptr;
	TObjectPtr<UImage> QuestLogSubBg = nullptr;
	TObjectPtr<UTextBlock> QuestLogTitle = nullptr;
	TObjectPtr<UTextBlock> QuestLogSubtitle = nullptr;
	TObjectPtr<UScrollBox> QuestLogScroll = nullptr;
	TObjectPtr<UVerticalBox> QuestLogList = nullptr;
	TObjectPtr<UTextBlock> QuestLogFooter = nullptr;
	TObjectPtr<UTextBlock> QuestLogEmpty = nullptr;

	struct FQuestLogObjectiveWidgets
	{
		TObjectPtr<UImage> Icon = nullptr;
		TObjectPtr<UTextBlock> Text = nullptr;
	};

	struct FQuestLogRowWidgets
	{
		TObjectPtr<USizeBox> RootSize = nullptr;
		TObjectPtr<UImage> CardBg = nullptr;
		TObjectPtr<UCanvasPanel> Canvas = nullptr;
		TObjectPtr<UImage> QuestIcon = nullptr;
		TObjectPtr<UTextBlock> Title = nullptr;
		TObjectPtr<UTextBlock> Epoch = nullptr;
		TObjectPtr<UBorder> Pill = nullptr;
		TObjectPtr<UTextBlock> PillText = nullptr;
		TArray<FQuestLogObjectiveWidgets> Objectives;
		int32 ObjectiveCount = 0;
	};
	TArray<FQuestLogRowWidgets> QuestLogRows;
	FString LastQuestLogSignature;
	float LastQuestLogScale = 0.0f;
	bool bLastQuestLogVisible = false;
	bool bLastQuestLogUMGActive = false;
	int32 LastQuestLogQuestCount = 0;
	int32 LastQuestLogObjectiveCount = 0;

	// ---- 对话 / 交涉模态（Phase 3 批次 B2；Stage 2 支持 WBP_CWDialoguePanel 混合壳优先接管）----
	UPROPERTY(Transient)
	TObjectPtr<UCWInventoryScreenWidget> CustomInventoryScreenWidget = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWInventoryController> InventoryController = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWDocumentReaderWidget> CustomDocumentReaderWidget = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWQuestLogWidget> CustomQuestLogWidget = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWMapWidget> CustomMapWidget = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWPauseMenuWidget> CustomPauseMenuWidget = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWLootingWidget> CustomLootingWidget = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWCharacterSheetPanelWidget> CustomCharacterSheetWidget = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWDialogueWidget> CustomDialogueWidget = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWDialogueController> CustomDialogueController = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWInventoryController> RootInventoryController = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWDialogueController> RootDialogueController = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWHUDCharacterSheetController> CharacterSheetController = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWHUDStatusController> StatusController = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWQuestLogController> QuestLogController = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWMapController> MapController = nullptr;

	bool bLastMapVisible = false;

	UPROPERTY(Transient)
	TObjectPtr<UCWLootingController> LootingController = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWPauseMenuController> PauseMenuController = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCWDocumentController> DocumentController = nullptr;

	TObjectPtr<UCanvasPanel> DialoguePanel = nullptr;
	TObjectPtr<UImage> DialoguePanelBg = nullptr;
	TObjectPtr<UImage> DialogueHeaderBg = nullptr;
	TObjectPtr<UImage> DialoguePortrait = nullptr;
	TObjectPtr<UImage> DialogueCrest = nullptr;
	TObjectPtr<UBorder> DialogueHeaderBadge = nullptr;
	TObjectPtr<UTextBlock> DialogueHeaderBadgeText = nullptr;
	TObjectPtr<UTextBlock> DialogueTitle = nullptr;
	TObjectPtr<UImage> DialogueEmotionIcon = nullptr;
	TObjectPtr<UTextBlock> DialogueSubtitle = nullptr;
	TObjectPtr<UButton> DialogueHistoryButton = nullptr;
	TObjectPtr<UTextBlock> DialogueHistoryButtonText = nullptr;
	TObjectPtr<UButton> DialogueCloseButton = nullptr;
	TObjectPtr<UTextBlock> DialogueCloseButtonText = nullptr;

	TObjectPtr<UCanvasPanel> DialogueContentPanel = nullptr;
	TObjectPtr<UImage> DialogueSpeechBg = nullptr;
	TObjectPtr<UImage> DialogueSpeechAccent = nullptr;
	TObjectPtr<UButton> DialogueSpeechButton = nullptr;
	TObjectPtr<UTextBlock> DialogueCueText = nullptr;
	TObjectPtr<UTextBlock> DialogueBodyText = nullptr;
	TObjectPtr<UTextBlock> DialogueSkipHint = nullptr;

	struct FDialogueChoiceWidgets
	{
		TObjectPtr<UButton> Button = nullptr;
		TObjectPtr<UCanvasPanel> ContentCanvas = nullptr;
		TObjectPtr<UImage> Accent = nullptr;
		TObjectPtr<UImage> HotkeyBg = nullptr;
		TObjectPtr<UTextBlock> HotkeyText = nullptr;
		TObjectPtr<UTextBlock> ChoiceText = nullptr;
		TObjectPtr<UBorder> TagPill = nullptr;
		TObjectPtr<UTextBlock> TagText = nullptr;
	};
	TArray<FDialogueChoiceWidgets> DialogueChoices;

	TObjectPtr<UButton> DialogueScrollUpButton = nullptr;
	TObjectPtr<UButton> DialogueScrollDownButton = nullptr;
	TObjectPtr<UTextBlock> DialogueScrollUpText = nullptr;
	TObjectPtr<UTextBlock> DialogueScrollDownText = nullptr;
	TObjectPtr<UTextBlock> DialogueScrollHint = nullptr;

	TObjectPtr<UCanvasPanel> DialogueHistoryPanel = nullptr;
	TObjectPtr<UImage> DialogueHistoryBg = nullptr;
	TObjectPtr<UImage> DialogueHistoryTopLine = nullptr;
	TObjectPtr<UTextBlock> DialogueHistoryTitle = nullptr;
	TObjectPtr<UButton> DialogueHistoryUpButton = nullptr;
	TObjectPtr<UButton> DialogueHistoryDownButton = nullptr;
	TObjectPtr<UTextBlock> DialogueHistoryUpText = nullptr;
	TObjectPtr<UTextBlock> DialogueHistoryDownText = nullptr;
	TObjectPtr<UTextBlock> DialogueHistoryEmpty = nullptr;

	struct FDialogueHistoryRowWidgets
	{
		TObjectPtr<UCanvasPanel> Root = nullptr;
		TObjectPtr<UTextBlock> Speaker = nullptr;
		TObjectPtr<UTextBlock> Line = nullptr;
		TObjectPtr<UImage> Divider = nullptr;
	};
	TArray<FDialogueHistoryRowWidgets> DialogueHistoryRows;

	FString LastDialogueSpeaker;
	FString LastDialogueBodyPreview;
	FString LastDialogueSubtitle;
	int32 LastDialogueChoiceCount = 0;
	int32 LastDialogueVisibleChoiceCount = 0;
	int32 LastDialogueHistoryCount = 0;
	bool bLastDialogueVisible = false;
	bool bLastDialogueUMGActive = false;
	bool bLastDialogueSceneMode = false;
	bool bLastDialogueHistoryOpen = false;
	bool bLastDialogueTypewriterComplete = true;
	float LastDialogueScale = 0.0f;

	// ---- 搜刮 / 扒窃模态（Phase 3 批次 B3）----
	TObjectPtr<UImage> LootScrim = nullptr;
	TObjectPtr<UCanvasPanel> LootPanel = nullptr;
	TObjectPtr<UImage> LootPanelBg = nullptr;
	TObjectPtr<UImage> LootHeaderBg = nullptr;
	TObjectPtr<UTextBlock> LootTitle = nullptr;
	TObjectPtr<UButton> LootCloseButton = nullptr;
	TObjectPtr<UTextBlock> LootCloseButtonText = nullptr;
	TObjectPtr<UImage> LootSubBg = nullptr;
	TObjectPtr<UTextBlock> LootEmpty = nullptr;
	TObjectPtr<UButton> LootTakeAllButton = nullptr;
	TObjectPtr<UTextBlock> LootTakeAllButtonText = nullptr;
	TObjectPtr<UTextBlock> LootFooter = nullptr;

	struct FLootRowWidgets
	{
		TObjectPtr<UButton> Button = nullptr;
		TObjectPtr<UCanvasPanel> Canvas = nullptr;
		TObjectPtr<UImage> Icon = nullptr;
		TObjectPtr<UTextBlock> Name = nullptr;
		TObjectPtr<UTextBlock> Detail = nullptr;
		TObjectPtr<UTextBlock> Action = nullptr;
		int32 SourceIndex = INDEX_NONE;
	};
	TArray<FLootRowWidgets> LootRows;
	FString LastLootTitle;
	FString LastLootEmpty;
	int32 LastLootItemCount = 0;
	int32 LastLootVisibleItemCount = 0;
	bool bLastLootVisible = false;
	bool bLastLootUMGActive = false;

	TObjectPtr<UImage> PickpocketScrim = nullptr;
	TObjectPtr<UCanvasPanel> PickpocketPanel = nullptr;
	TObjectPtr<UImage> PickpocketPanelBg = nullptr;
	TObjectPtr<UImage> PickpocketHeaderBg = nullptr;
	TObjectPtr<UTextBlock> PickpocketTitle = nullptr;
	TObjectPtr<UButton> PickpocketCloseButton = nullptr;
	TObjectPtr<UTextBlock> PickpocketCloseButtonText = nullptr;
	TObjectPtr<UImage> PickpocketStatsBg = nullptr;
	TObjectPtr<UTextBlock> PickpocketStatsText = nullptr;
	TObjectPtr<UButton> PickpocketStealTabButton = nullptr;
	TObjectPtr<UTextBlock> PickpocketStealTabText = nullptr;
	TObjectPtr<UButton> PickpocketPlantTabButton = nullptr;
	TObjectPtr<UTextBlock> PickpocketPlantTabText = nullptr;
	TObjectPtr<UImage> PickpocketListBg = nullptr;
	TObjectPtr<UTextBlock> PickpocketEmpty = nullptr;
	TObjectPtr<UImage> PickpocketWarningBg = nullptr;
	TObjectPtr<UTextBlock> PickpocketWarningText = nullptr;
	TObjectPtr<UTextBlock> PickpocketFooter = nullptr;

	struct FPickpocketRowWidgets
	{
		TObjectPtr<UButton> Button = nullptr;
		TObjectPtr<UCanvasPanel> Canvas = nullptr;
		TObjectPtr<UImage> Icon = nullptr;
		TObjectPtr<UTextBlock> Name = nullptr;
		TObjectPtr<UTextBlock> Detail = nullptr;
		TObjectPtr<UTextBlock> Action = nullptr;
		int32 SourceIndex = INDEX_NONE;
	};
	TArray<FPickpocketRowWidgets> PickpocketStealRows;
	TArray<FPickpocketRowWidgets> PickpocketPlantRows;
	FString LastPickpocketTitle;
	int32 LastPickpocketStealCount = 0;
	int32 LastPickpocketVisibleStealCount = 0;
	int32 LastPickpocketPlantCount = 0;
	bool bLastPickpocketVisible = false;
	bool bLastPickpocketUMGActive = false;
	bool bLastPickpocketPlantTab = false;

	// ---- 暂停 / 存档 / 读档模态（Phase 3 批次 B4）----
	TObjectPtr<UImage> PauseScrim = nullptr;
	TObjectPtr<UCanvasPanel> PausePanel = nullptr;
	TObjectPtr<UImage> PausePanelBg = nullptr;
	TObjectPtr<UImage> PauseHeaderBg = nullptr;
	TObjectPtr<UImage> PauseCrest = nullptr;
	TObjectPtr<UTextBlock> PauseTitle = nullptr;
	TObjectPtr<UTextBlock> PauseSummary = nullptr;
	TObjectPtr<UTextBlock> PauseFooter = nullptr;
	TArray<TObjectPtr<UButton>> PauseButtons;
	TArray<TObjectPtr<UTextBlock>> PauseButtonTexts;

	TObjectPtr<UImage> SaveScrim = nullptr;
	TObjectPtr<UCanvasPanel> SavePanel = nullptr;
	TObjectPtr<UImage> SavePanelBg = nullptr;
	TObjectPtr<UImage> SaveHeaderBg = nullptr;
	TObjectPtr<UTextBlock> SaveTitle = nullptr;
	TObjectPtr<UTextBlock> SaveSubtitle = nullptr;
	TObjectPtr<UButton> SaveNewButton = nullptr;
	TObjectPtr<UTextBlock> SaveNewButtonText = nullptr;
	TObjectPtr<UTextBlock> SaveEmpty = nullptr;
	TObjectPtr<UButton> SaveBackButton = nullptr;
	TObjectPtr<UTextBlock> SaveBackButtonText = nullptr;

	struct FSaveRowWidgets
	{
		TObjectPtr<UButton> Button = nullptr;
		TObjectPtr<UCanvasPanel> Canvas = nullptr;
		TObjectPtr<UImage> Icon = nullptr;
		TObjectPtr<UTextBlock> Badge = nullptr;
		TObjectPtr<UTextBlock> Name = nullptr;
		TObjectPtr<UTextBlock> Detail = nullptr;
		TObjectPtr<UTextBlock> Time = nullptr;
		TObjectPtr<UTextBlock> Action = nullptr;
		int32 SourceIndex = INDEX_NONE;
	};
	TArray<FSaveRowWidgets> SaveRows;

	TObjectPtr<UImage> LoadScrim = nullptr;
	TObjectPtr<UCanvasPanel> LoadPanel = nullptr;
	TObjectPtr<UImage> LoadPanelBg = nullptr;
	TObjectPtr<UImage> LoadHeaderBg = nullptr;
	TObjectPtr<UTextBlock> LoadTitle = nullptr;
	TObjectPtr<UTextBlock> LoadSubtitle = nullptr;
	TObjectPtr<UTextBlock> LoadEmpty = nullptr;
	TObjectPtr<UButton> LoadBackButton = nullptr;
	TObjectPtr<UTextBlock> LoadBackButtonText = nullptr;

	struct FLoadRowWidgets
	{
		TObjectPtr<UButton> LoadButton = nullptr;
		TObjectPtr<UCanvasPanel> Canvas = nullptr;
		TObjectPtr<UImage> Icon = nullptr;
		TObjectPtr<UTextBlock> Badge = nullptr;
		TObjectPtr<UTextBlock> Name = nullptr;
		TObjectPtr<UTextBlock> Detail = nullptr;
		TObjectPtr<UTextBlock> Time = nullptr;
		TObjectPtr<UTextBlock> Action = nullptr;
		TObjectPtr<UButton> DeleteButton = nullptr;
		TObjectPtr<UTextBlock> DeleteButtonText = nullptr;
		int32 SourceIndex = INDEX_NONE;
	};
	TArray<FLoadRowWidgets> LoadRows;

	FString LastPauseMode;
	FString LastPauseSummary;
	int32 LastPauseButtonCount = 0;
	bool bLastPauseVisible = false;
	bool bLastPauseUMGActive = false;
	bool bLastSaveBrowserVisible = false;
	int32 LastSaveSlotCount = 0;
	int32 LastSaveVisibleSlotCount = 0;
	bool bLastLoadBrowserVisible = false;
	int32 LastLoadSlotCount = 0;
	int32 LastLoadVisibleSlotCount = 0;

	// ---- 背包 / 文书模态（Phase 3 批次 B5）----
	TObjectPtr<UImage> InventoryScrim = nullptr;
	TObjectPtr<UCanvasPanel> InventoryPanel = nullptr;
	TObjectPtr<UImage> InventoryPanelBg = nullptr;
	TObjectPtr<UImage> InventoryHeaderBg = nullptr;
	TObjectPtr<UButton> InventoryCharTabButton = nullptr;
	TObjectPtr<UTextBlock> InventoryCharTabText = nullptr;
	TObjectPtr<UImage> InventoryActiveTabBg = nullptr;
	TObjectPtr<UTextBlock> InventoryActiveTabText = nullptr;
	TObjectPtr<UButton> InventoryCloseButton = nullptr;
	TObjectPtr<UTextBlock> InventoryCloseButtonText = nullptr;
	TObjectPtr<UTextBlock> InventoryWealthText = nullptr;
	TObjectPtr<UImage> InventoryFilterBg = nullptr;
	TArray<TObjectPtr<UButton>> InventoryFilterButtons;
	TArray<TObjectPtr<UTextBlock>> InventoryFilterTexts;
	TObjectPtr<UImage> InventoryGridBg = nullptr;
	TObjectPtr<UImage> InventoryInspectorBg = nullptr;

	struct FInventorySlotWidgets
	{
		TObjectPtr<UButton> Button = nullptr;
		TObjectPtr<UCanvasPanel> Canvas = nullptr;
		TObjectPtr<UImage> Icon = nullptr;
		TObjectPtr<UTextBlock> Name = nullptr;
		TObjectPtr<UTextBlock> Count = nullptr;
		TObjectPtr<UTextBlock> Stolen = nullptr;
		int32 SourceIndex = INDEX_NONE;
	};
	TArray<FInventorySlotWidgets> InventorySlots;

	TObjectPtr<UImage> InventoryInspectorIcon = nullptr;
	TObjectPtr<UTextBlock> InventoryInspectorName = nullptr;
	TObjectPtr<UTextBlock> InventoryInspectorMeta = nullptr;
	TObjectPtr<UTextBlock> InventoryInspectorStolen = nullptr;
	TObjectPtr<UTextBlock> InventoryInspectorStats = nullptr;
	TObjectPtr<UTextBlock> InventoryInspectorDescriptionTitle = nullptr;
	TObjectPtr<UTextBlock> InventoryInspectorDescription = nullptr;
	TObjectPtr<UButton> InventoryUseButton = nullptr;
	TObjectPtr<UTextBlock> InventoryUseButtonText = nullptr;
	TObjectPtr<UButton> InventoryDropButton = nullptr;
	TObjectPtr<UTextBlock> InventoryDropButtonText = nullptr;
	TObjectPtr<UTextBlock> InventoryFooter = nullptr;

	TObjectPtr<UImage> DocumentScrim = nullptr;
	TObjectPtr<UCanvasPanel> DocumentPanel = nullptr;
	TObjectPtr<UImage> DocumentFrame = nullptr;
	TObjectPtr<UImage> DocumentParchment = nullptr;
	TObjectPtr<UTextBlock> DocumentTitle = nullptr;
	TObjectPtr<UTextBlock> DocumentWarning = nullptr;
	TObjectPtr<UScrollBox> DocumentScroll = nullptr;
	TObjectPtr<UTextBlock> DocumentBody = nullptr;
	TObjectPtr<UButton> DocumentCloseButton = nullptr;
	TObjectPtr<UTextBlock> DocumentCloseButtonText = nullptr;

	FString LastInventorySelectedName;
	int32 LastInventoryTotalCount = 0;
	int32 LastInventoryFilteredCount = 0;
	int32 LastInventoryVisibleSlotCount = 0;
	int32 LastInventoryFilterIndex = 0;
	bool bLastInventoryVisible = false;
	bool bLastInventoryUMGActive = false;
	FString LastDocumentTitle;
	FString LastDocumentBodyPreview;
	bool bLastDocumentVisible = false;
	bool bLastDocumentUMGActive = false;
	bool bLastDocumentThreat = false;

	// ---- 角色档案模态（Phase 3 批次 B6）----
	TObjectPtr<UImage> CharacterSheetScrim = nullptr;
	TObjectPtr<UCanvasPanel> CharacterSheetPanel = nullptr;
	TObjectPtr<UImage> CharacterSheetPanelBg = nullptr;
	TObjectPtr<UImage> CharacterSheetHeaderBg = nullptr;
	TObjectPtr<UImage> CharacterSheetActiveTabBg = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetActiveTabText = nullptr;
	TObjectPtr<UButton> CharacterSheetInventoryTabButton = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetInventoryTabText = nullptr;
	TObjectPtr<UButton> CharacterSheetCloseButton = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetCloseButtonText = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetLevelText = nullptr;
	TObjectPtr<UImage> CharacterSheetXpTrack = nullptr;
	TObjectPtr<UImage> CharacterSheetXpFill = nullptr;
	TObjectPtr<UImage> CharacterSheetLeftPanelBg = nullptr;
	TObjectPtr<UImage> CharacterSheetCrestBg = nullptr;
	TObjectPtr<UImage> CharacterSheetPortrait = nullptr;
	TObjectPtr<UImage> CharacterSheetPortraitFrame = nullptr;
	TObjectPtr<UImage> CharacterSheetFactionIcon = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetNameText = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetClassText = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetCoinsText = nullptr;
	TArray<TObjectPtr<UImage>> CharacterSheetVitalIcons;
	TArray<TObjectPtr<UTextBlock>> CharacterSheetVitalLabels;
	TArray<TObjectPtr<UTextBlock>> CharacterSheetVitalValues;
	TArray<TObjectPtr<UImage>> CharacterSheetVitalTracks;
	TArray<TObjectPtr<UImage>> CharacterSheetVitalFills;
	TObjectPtr<UTextBlock> CharacterSheetCombatTitle = nullptr;
	TArray<TObjectPtr<UTextBlock>> CharacterSheetCombatLines;
	TObjectPtr<UImage> CharacterSheetReputationBg = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetReputationTitle = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetReputationBody = nullptr;
	TObjectPtr<UImage> CharacterSheetMiddlePanelBg = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetMiddleTitle = nullptr;
	TObjectPtr<UImage> CharacterSheetStatPointBg = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetStatPointText = nullptr;

	struct FCharacterStatRowWidgets
	{
		TObjectPtr<UImage> RowBg = nullptr;
		TObjectPtr<UImage> Icon = nullptr;
		TObjectPtr<UTextBlock> Name = nullptr;
		TObjectPtr<UTextBlock> Value = nullptr;
		TArray<TObjectPtr<UImage>> Pips;
		TObjectPtr<UTextBlock> Effect = nullptr;
		TObjectPtr<UButton> PlusButton = nullptr;
		TObjectPtr<UTextBlock> PlusText = nullptr;
		FName StatKey = NAME_None;
	};
	TArray<FCharacterStatRowWidgets> CharacterStatRows;

	TObjectPtr<UImage> CharacterSheetRightPanelBg = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetRightTitle = nullptr;
	TObjectPtr<UImage> CharacterSheetSkillPointBg = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetSkillPointText = nullptr;

	struct FCharacterSkillRowWidgets
	{
		TObjectPtr<UImage> RowBg = nullptr;
		TObjectPtr<UImage> Icon = nullptr;
		TObjectPtr<UTextBlock> Title = nullptr;
		TObjectPtr<UTextBlock> Value = nullptr;
		TObjectPtr<UTextBlock> Formula = nullptr;
		TObjectPtr<UImage> BarTrack = nullptr;
		TObjectPtr<UImage> BarFill = nullptr;
		TObjectPtr<UButton> PlusButton = nullptr;
		TObjectPtr<UTextBlock> PlusText = nullptr;
		FName SkillKey = NAME_None;
	};
	TArray<FCharacterSkillRowWidgets> CharacterSkillRows;

	TObjectPtr<UImage> CharacterSheetTraitBg = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetTraitTitle = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetTraitLine = nullptr;
	TObjectPtr<UTextBlock> CharacterSheetFooter = nullptr;
	FString LastCharacterSheetName;
	int32 LastCharacterSheetLevel = 0;
	int32 LastCharacterSheetStatCount = 0;
	int32 LastCharacterSheetSkillCount = 0;
	int32 LastCharacterSheetUnassignedStatPoints = 0;
	int32 LastCharacterSheetUnassignedSkillPoints = 0;
	int32 LastCharacterSheetBounty = 0;
	bool bLastCharacterSheetVisible = false;
	bool bLastCharacterSheetUMGActive = false;

	TArray<TObjectPtr<UTextBlock>> CompassTickLabels;
	TArray<TObjectPtr<UImage>> CompassTickMarks;
	TArray<TObjectPtr<UTextBlock>> CompassPoiLabels;

	TArray<TObjectPtr<UImage>> CrosshairLines;

	TArray<TObjectPtr<UTextBlock>> SituationLines;

	TObjectPtr<UBorder> LegendBorder = nullptr;
	TObjectPtr<UTextBlock> LegendTitle = nullptr;
	TArray<TObjectPtr<UTextBlock>> LegendLines;

	struct FStatRowWidgets
	{
		TObjectPtr<UCanvasPanel> Root = nullptr;
		TObjectPtr<UImage> Icon = nullptr;
		TObjectPtr<UTextBlock> Label = nullptr;
		TObjectPtr<UImage> BarBg = nullptr;
		TObjectPtr<UImage> BarFill = nullptr;
		TObjectPtr<UTextBlock> Value = nullptr;
		float DesignFillMaxWidth = 182.0f;
	};
	TArray<FStatRowWidgets> CombatRows;

	TObjectPtr<UCanvasPanel> EnemyCanvas = nullptr;
	float DesignEnemyHpWidth = 280.0f;
	float DesignEnemyPoiseWidth = 280.0f;

	TArray<TObjectPtr<UTextBlock>> FloatingDamageTexts;

	struct FOverheadBarkWidgets
	{
		TObjectPtr<UBorder> Root = nullptr;
		TObjectPtr<USizeBox> StripBox = nullptr;
		TObjectPtr<UImage> Strip = nullptr;
		TObjectPtr<USizeBox> ContentBox = nullptr;
		TObjectPtr<UTextBlock> SpeakerText = nullptr;
		TObjectPtr<UTextBlock> BodyText = nullptr;
		TObjectPtr<UTextBlock> TailGlyph = nullptr;
	};
	TArray<FOverheadBarkWidgets> OverheadBarkWidgets;

	/** @brief Stage 2 试点：头顶 Bark 蓝图壳实例池（配置 OverheadBarkWidgetClass 后启用，否则回退 OverheadBarkWidgets） */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UCWOverheadBarkWidget>> CustomOverheadBarkWidgets;

	struct FNotificationWidgets
	{
		TObjectPtr<UBorder> Root = nullptr;
		TObjectPtr<USizeBox> StripBox = nullptr;
		TObjectPtr<UImage> Strip = nullptr;
		TObjectPtr<USizeBox> TextBox = nullptr;
		TObjectPtr<UTextBlock> Text = nullptr;
	};
	TArray<FNotificationWidgets> NotificationWidgets;

	TObjectPtr<UBorder> ControlsBorder = nullptr;
	TArray<TObjectPtr<UTextBlock>> ControlLines;

	// ---- 探针缓存 ----
	bool bDesignerTreeBound = false;
	bool bProgrammaticTreeBuilt = false;
	bool bStaticBrushesApplied = false;
	bool bExplicitThemeRefreshRequested = false;
	FName LastStealthIconAssetId = NAME_None;
	int32 LastInventoryCategoryFilter = INDEX_NONE;
	float LastUIScale = 1.0f;
	FVector2D LastViewSize = FVector2D::ZeroVector;
	int32 LastVisibleTickCount = 0;
	int32 LastNotificationCount = 0;
	bool bLastEnemyVisible = false;
	bool bLastHUDVisible = true;
	FString LastSituationTitle;
	TArray<FString> LastSituationLines;
	FString LastPromptText;
	FString LastCombatState;
};
