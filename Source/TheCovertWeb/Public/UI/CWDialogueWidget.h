// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/CWDialogueViewModel.h"
#include "UI/CWUserWidget.h"
#include "CWDialogueWidget.generated.h"

class UBorder;
class UButton;
class UImage;
class UPanelWidget;
class UTextBlock;
class UWidget;
class UCWDialogueChoiceWidget;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FCWDialogueActionSignature,
	ECWDialogueAction, Action,
	int32, Value);

/**
 * @class UCWDialogueWidget
 * @brief Stage 2 试点：对话/交涉模态面板的 C++ 逻辑基类（配合轻量 WBP_CWDialoguePanel 壳使用）
 *
 * 架构边界：
 * - UCWDialogueController 负责读取后端、推进打字机并生成只读 ViewModel；
 * - 本视图只应用模型、从设计器预置子控件收集选项/历史行并广播交互意图；
 * - 蓝图子类（WBP_CWDialoguePanel）负责控件树排版、4 个 WBP_CWDialogueChoice 选项实例、
 *   6 条历史行、九宫格底图、字体/间距与进出场动效；
 * - 强制绑定控件（BindWidget）：TitleText、SubtitleText、BodyText、CloseButton、ChoicesContainer；
 * - 可选绑定控件（BindWidgetOptional）：PortraitImage、PortraitFrameImage、CrestImage、HeaderBadgeBorder/Text、EmotionIcon、
 *   SpeechAccentBar、CueText、SkipHintText、SpeechSkipButton、HistoryToggleButton/Text、
 *   ScrollUpButton、ScrollDownButton、ScrollHintText、HistoryPanel、HistoryListContainer、
 *   HistoryEmptyText、HistoryUpButton、HistoryDownButton。
 */
UCLASS(Abstract, Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWDialogueWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	/** @brief 将只读呈现模型应用到对话面板 */
	void ApplyViewModel(const FCWDialogueViewModel& ViewModel);

	/** @brief FNV 风格纵列对话列表的最大可见选项槽位上限 */
	static constexpr int32 MaxChoiceSlots = 6;

	/** @brief 读取最近一帧的验收探针快照 */
	const FCWDialogueProbeSnapshot& GetProbeSnapshot() const { return ProbeSnapshot; }

	/** @brief 返回当前设计器预置的选项槽位总数（兼容 4 槽旧资产与 6 槽 FNV 纵列新资产） */
	int32 GetChoiceSlotCount() const { return ChoiceWidgetPool.Num(); }

	UPROPERTY(BlueprintAssignable, Category = "CW|UI|Dialogue")
	FCWDialogueActionSignature OnDialogueAction;

	/** @brief 历史兼容字段：选项已改为 WBP_CWDialoguePanel 设计器内预置的 4 个 WBP_CWDialogueChoice 实例，不再运行时创建 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|UI|Dialogue")
	TSubclassOf<UCWDialogueChoiceWidget> ChoiceWidgetClass;

	/** @brief 蓝图扩展事件：对话面板由隐藏转为显示时触发 */
	UFUNCTION(BlueprintImplementableEvent, Category = "CW|UI|Dialogue", meta = (DisplayName = "On Dialogue Opened"))
	void BP_OnDialogueOpened(const FText& SpeakerName, bool bIsSceneMode);

	/** @brief 蓝图扩展事件：对话面板关闭时触发 */
	UFUNCTION(BlueprintImplementableEvent, Category = "CW|UI|Dialogue", meta = (DisplayName = "On Dialogue Closed"))
	void BP_OnDialogueClosed();

	/** @brief 蓝图扩展事件：当前句打字机全文显示完毕时触发 */
	UFUNCTION(BlueprintImplementableEvent, Category = "CW|UI|Dialogue", meta = (DisplayName = "On Typewriter Completed"))
	void BP_OnTypewriterCompleted();

protected:
	// ---- 必填绑定控件（BindWidget）----
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidget))
	TObjectPtr<UTextBlock> TitleText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidget))
	TObjectPtr<UTextBlock> SubtitleText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidget))
	TObjectPtr<UTextBlock> BodyText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidget))
	TObjectPtr<UButton> CloseButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidget))
	TObjectPtr<UPanelWidget> ChoicesContainer = nullptr;

	// ---- 可选绑定控件（BindWidgetOptional）----
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UImage> PortraitImage = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UImage> PortraitFrameImage = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UImage> CrestImage = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UBorder> HeaderBadgeBorder = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HeaderBadgeText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UImage> EmotionIcon = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UImage> SpeechAccentBar = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CueText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SkipHintText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UButton> SpeechSkipButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UButton> HistoryToggleButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HistoryToggleText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ScrollUpButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ScrollDownButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ScrollHintText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> HistoryPanel = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UPanelWidget> HistoryListContainer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HistoryEmptyText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UButton> HistoryUpButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UButton> HistoryDownButton = nullptr;

private:
	void CollectDesignerChildren();
	bool ApplyUIKitTexture(UImage* TargetImage, FName AssetId, const FLinearColor& FallbackTint) const;

	UFUNCTION()
	void HandleCloseClicked();

	UFUNCTION()
	void HandleHistoryToggleClicked();

	UFUNCTION()
	void HandleSpeechSkipClicked();

	UFUNCTION()
	void HandleScrollUpClicked();

	UFUNCTION()
	void HandleScrollDownClicked();

	UFUNCTION()
	void HandleHistoryUpClicked();

	UFUNCTION()
	void HandleHistoryDownClicked();

	UFUNCTION()
	void HandleChoiceSelected(int32 SlotIndex);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UCWDialogueChoiceWidget>> ChoiceWidgetPool;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> HistoryRowTextPool;

	FCWDialogueProbeSnapshot ProbeSnapshot;
	bool bWasVisible = false;
	bool bWasTypewriterComplete = true;
	bool bChoicesAnimActive = false;
	float PanelOpenElapsed = 1.0f;
	float ChoicesRevealElapsed = 1.0f;
	float SkipPulseTime = 0.0f;
};
