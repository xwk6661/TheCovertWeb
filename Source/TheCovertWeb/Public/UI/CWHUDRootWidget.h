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
#include "UI/CWUIManagerSubsystem.h"
#include "UI/CWUserWidget.h"
#include "CWHUDRootWidget.generated.h"

class ACWHUD;
class FJsonObject;
class UCanvasPanel;
class UTexture2D;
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
class UCWTradeController;
class UCWTradeWidget;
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

/**
 * @class UCWHUDRootWidget
 * @brief WBP_CWHUDRoot 的纯前后端分离 C++ 逻辑基类。
 *
 * 架构约束（全量 WBP 切管完成态）：
 *   - 仅绑定 WBP_CWHUDRoot 设计器树中的模块化子控件（Compass / CenterReticle / InteractionPrompt /
 *     Situation / Vitals / CombatOverlay / NotificationStack）与 ModalLayer 模态 WBP 宿主；
 *   - 不再保留 C++ 程序化控件回退树；
 *   - 通过 SyncFromUIManager 接收 UCWUIManagerSubsystem 的状态快照与脏标记，按需驱动各模态控制器刷新。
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

	/** @brief 绑定 WBP_CWHUDRoot 设计器树并挂载模态子控件（幂等；纯设计器单路径，无程序化回退） */
	void EnsureDesignerWidgetTree();

	/** @brief 绑定 WBP_CWHUDRoot 设计器控件树（成功返回 true） */
	bool BindDesignerWidgetTree();

	/** @brief 是否已绑定 WBP_CWHUDRoot 设计器控件树 */
	bool IsDesignerTreeBound() const { return bDesignerTreeBound; }

	/** @brief WidgetTree 是否已就绪 */
	bool IsTreeBuilt() const { return bDesignerTreeBound; }

	/** @brief 按状态快照与脏标记同步 HUD 常驻层与模态面板（取代 20 参数全量轮询） */
	void SyncFromUIManager(ACWHUD* HUD, const FCWUIModalVisibilityState& ModalState, ECWUIDirtyFlags DirtyFlags);

	// ------------------------------------------------------------------
	// UE 编辑器可视化定制接口（保留在 WBP_CWHUDRoot 蓝图子类 Details 面板）
	// ------------------------------------------------------------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI Theme")
	TMap<FName, TObjectPtr<UTexture2D>> TextureOverrides;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI Theme")
	TMap<FName, FVector4> NineSliceMarginOverrides;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI Theme", meta = (ClampMin = "4.0", ClampMax = "64.0"))
	float ModalMaxCornerPxOverride = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI Theme", meta = (ClampMin = "4.0", ClampMax = "64.0"))
	float CardMaxCornerPxOverride = 16.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI Theme", meta = (ClampMin = "4.0", ClampMax = "48.0"))
	float BtnMaxCornerPxOverride = 14.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI Layout", meta = (ClampMin = "0.5", ClampMax = "2.0"))
	float UIScaleMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI Layout")
	FMargin SideCardPadding = FMargin(40.0f, 14.0f, 18.0f, 14.0f);

	UFUNCTION(BlueprintCallable, Category = "CW|UI Theme")
	void RefreshThemeBrushes();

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
	void EnsureControllersInitialized();
	void EnsureModalSubWidgetsMounted();

	// ---- 模态 WBP 挂载 ----
	void BuildQuestLog();
	void BuildMap();
	void BuildDialogue();
	void BuildLooting();
	void BuildTrade();
	void BuildPauseMenu();
	void BuildInventory();
	void BuildDocument();
	void BuildCharacterSheet();

	// ---- 模态视图模型同步 ----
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

	// ---- 模态交互回调 ----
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

	// ---- 根节点 ----
	TObjectPtr<UCanvasPanel> RootCanvas = nullptr;

	// ---- 模态 WBP 宿主与 MVVM 控制器 ----
	UPROPERTY()
	TObjectPtr<UCWInventoryScreenWidget> CustomInventoryScreenWidget = nullptr;

	UPROPERTY()
	TObjectPtr<UCWInventoryController> InventoryController = nullptr;

	UPROPERTY()
	TObjectPtr<UCWDocumentReaderWidget> CustomDocumentReaderWidget = nullptr;

	UPROPERTY()
	TObjectPtr<UCWQuestLogWidget> CustomQuestLogWidget = nullptr;

	UPROPERTY()
	TObjectPtr<UCWMapWidget> CustomMapWidget = nullptr;

	UPROPERTY()
	TObjectPtr<UCWPauseMenuWidget> CustomPauseMenuWidget = nullptr;

	UPROPERTY()
	TObjectPtr<UCWLootingWidget> CustomLootingWidget = nullptr;

	UPROPERTY()
	TObjectPtr<UCWCharacterSheetPanelWidget> CustomCharacterSheetWidget = nullptr;

	UPROPERTY()
	TObjectPtr<UCWDialogueWidget> CustomDialogueWidget = nullptr;

	UPROPERTY()
	TObjectPtr<UCWDialogueController> CustomDialogueController = nullptr;

	UPROPERTY()
	TObjectPtr<UCWHUDCharacterSheetController> CharacterSheetController = nullptr;

	UPROPERTY()
	TObjectPtr<UCWHUDStatusController> StatusController = nullptr;

	UPROPERTY()
	TObjectPtr<UCWQuestLogController> QuestLogController = nullptr;

	UPROPERTY()
	TObjectPtr<UCWMapController> MapController = nullptr;

	UPROPERTY()
	TObjectPtr<UCWLootingController> LootingController = nullptr;

	UPROPERTY()
	TObjectPtr<UCWTradeController> TradeController = nullptr;

	UPROPERTY()
	TObjectPtr<UCWTradeWidget> CustomTradeWidget = nullptr;

	UPROPERTY()
	TObjectPtr<UCWPauseMenuController> PauseMenuController = nullptr;

	UPROPERTY()
	TObjectPtr<UCWDocumentController> DocumentController = nullptr;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UCWOverheadBarkWidget>> CustomOverheadBarkWidgets;

	// ---- 模态探针状态缓存 ----
	bool bLastTradeVisible = false;
	bool bLastQuestLogVisible = false;
	bool bLastQuestLogUMGActive = false;
	int32 LastQuestLogQuestCount = 0;
	int32 LastQuestLogObjectiveCount = 0;

	bool bLastMapVisible = false;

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

	FString LastLootTitle;
	FString LastLootEmpty;
	int32 LastLootItemCount = 0;
	int32 LastLootVisibleItemCount = 0;
	bool bLastLootVisible = false;
	bool bLastLootUMGActive = false;

	FString LastPickpocketTitle;
	int32 LastPickpocketStealCount = 0;
	int32 LastPickpocketVisibleStealCount = 0;
	int32 LastPickpocketPlantCount = 0;
	bool bLastPickpocketVisible = false;
	bool bLastPickpocketUMGActive = false;
	bool bLastPickpocketPlantTab = false;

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

	FString LastCharacterSheetName;
	int32 LastCharacterSheetLevel = 0;
	int32 LastCharacterSheetStatCount = 0;
	int32 LastCharacterSheetSkillCount = 0;
	int32 LastCharacterSheetUnassignedStatPoints = 0;
	int32 LastCharacterSheetUnassignedSkillPoints = 0;
	int32 LastCharacterSheetBounty = 0;
	bool bLastCharacterSheetVisible = false;
	bool bLastCharacterSheetUMGActive = false;

	// ---- 探针与视口缓存 ----
	bool bDesignerTreeBound = false;
	bool bThemeAppliedOnce = false;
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
