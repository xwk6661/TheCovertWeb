// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/CWDialogueViewModel.h"
#include "UI/CWUserWidget.h"
#include "CWDialogueChoiceWidget.generated.h"

class UBorder;
class UButton;
class UImage;
class UTextBlock;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FCWOnDialogueChoiceSelectedSignature, int32, SlotIndex);

/**
 * @class UCWDialogueChoiceWidget
 * @brief Stage 2 试点：单条对话选项卡的 C++ 逻辑基类（配合 WBP_CWDialogueChoice 使用）
 *
 * 强制绑定控件（BindWidget）：ChoiceButton、ChoiceText；
 * 可选绑定控件（BindWidgetOptional）：AccentBar、HotkeyBg、HotkeyText、TagPill、TagText。
 */
UCLASS(Abstract, Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWDialogueChoiceWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	/** @brief 将只读呈现模型应用到选项卡控件 */
	void ApplyViewModel(const FCWDialogueChoiceViewModel& ViewModel);

	/** @brief 玩家点击本选项卡时广播槽位索引（0..3） */
	UPROPERTY(BlueprintAssignable, Category = "CW|UI|Dialogue")
	FCWOnDialogueChoiceSelectedSignature OnChoiceSelected;

	/** @brief 蓝图扩展事件：选项卡语义样式刷新后触发 */
	UFUNCTION(BlueprintImplementableEvent, Category = "CW|UI|Dialogue", meta = (DisplayName = "On Choice Visual Updated"))
	void BP_OnChoiceVisualUpdated(int32 InSlotIndex, bool bHasAccent, FLinearColor AccentColor, const FString& TagLabel);

protected:
	UFUNCTION()
	void HandleChoiceButtonClicked();

	UFUNCTION()
	void HandleChoiceHovered();

	UFUNCTION()
	void HandleChoiceUnhovered();

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidget))
	TObjectPtr<UButton> ChoiceButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidget))
	TObjectPtr<UTextBlock> ChoiceText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UImage> AccentBar = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UImage> HotkeyBg = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HotkeyText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UBorder> TagPill = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TagText = nullptr;

private:
	int32 BoundSlotIndex = 0;
	bool bIsHovered = false;
	bool bBaseShowAccent = false;
	float HoverAlpha = 0.0f;
	FLinearColor BaseButtonTint = FLinearColor::White;
};
