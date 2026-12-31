// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "Core/CWTypes.h"
#include "Dialogue/CWDialogueTypes.h"
#include "Dialogue/CWDialogueSession.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "Core/CWSaveManager.h"
#include "CWHUD.generated.h"

class ACWNPCCharacter;
class ACWInteractableActor;
class UTexture2D;
class UCWInventoryWidget;
class UCWCharacterSheetWidget;
class UCWCausalTelemetryWidget;

/**
 * @enum ECWPauseSubMenuMode
 * @brief 暂停菜单二级导航页面状态
 */
UENUM(BlueprintType)
enum class ECWPauseSubMenuMode : uint8
{
	Main            UMETA(DisplayName = "主菜单 (Main)"),
	SaveGameBrowser UMETA(DisplayName = "储存游戏 (Save Game)"),
	LoadGameBrowser UMETA(DisplayName = "读取进度 (Load Game)")
};

/**
 * @struct FCWFloatingDamage
 * @brief 战斗伤害/治疗浮动跳字
 */
USTRUCT(BlueprintType)
struct FCWFloatingDamage
{
	GENERATED_BODY()

	/** @brief 浮动数值（正数为伤害，若为治疗则以绿色展示） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat")
	float Damage = 0.0f;

	/** @brief 是否为暴击（暴击放大字号与金红色高亮） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat")
	bool bCritical = false;

	/** @brief 空间发散世界坐标 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat")
	FVector WorldLocation = FVector::ZeroVector;

	/** @brief 剩余生命周期存活时间（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat")
	float RemainingLife = 0.9f;

	/** @brief 自定义战斗反馈文字（如 弹反! / 破防! / 格挡 -4 / 处决 -110!） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat")
	FString CustomLabel;

	/** @brief 自定义文字颜色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat")
	FLinearColor CustomColor = FLinearColor::White;

	/** @brief 是否使用自定义文案与配色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat")
	bool bHasCustomStyle = false;

	/** @brief 屏幕水平错开偏移（避免连招飘字重叠） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat")
	float HorizontalOffset = 0.0f;
};

/**
 * @struct FCWCompassPOI
 * @brief 顶部罗盘地标兴趣点追踪数据
 */
USTRUCT(BlueprintType)
struct FCWCompassPOI
{
	GENERATED_BODY()

	/** @brief 兴趣点标识名 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Compass")
	FName Name;

	/** @brief 兴趣点世界坐标 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Compass")
	FVector WorldLocation = FVector::ZeroVector;

	/** @brief 罗盘图钉标记颜色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Compass")
	FLinearColor MarkerColor = FLinearColor(1.0f, 0.8f, 0.2f);
};

/**
 * @struct FCWOverheadBark
 * @brief NPC 实体头顶世界空间投影对白气泡数据结构
 */
USTRUCT(BlueprintType)
struct FCWOverheadBark
{
	GENERATED_BODY()

	/** @brief 发言 NPC Actor（弱引用，销毁后自动失效） */
	UPROPERTY()
	TWeakObjectPtr<AActor> SpeakerActor;

	/** @brief 发言者显示名 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bark")
	FString SpeakerName;

	/** @brief 气泡台词正文 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bark")
	FString Message;

	/** @brief 气泡边框与强调条颜色（随警戒态变化） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bark")
	FLinearColor AccentColor = FLinearColor(0.95f, 0.88f, 0.65f, 1.0f);

	/** @brief 剩余显示时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bark")
	float RemainingTime = 3.4f;

	/** @brief 总显示时长（秒，用于平滑淡入淡出） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bark")
	float TotalDuration = 3.4f;
};

/**
 * @struct FCWHUDNotification
 * @brief 屏幕中央横幅通知结构体
 */
USTRUCT(BlueprintType)
struct FCWHUDNotification
{
	GENERATED_BODY()

	/** @brief 通知内容文本 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Notification")
	FString Message;

	/** @brief 横幅主色调 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Notification")
	FLinearColor Color = FLinearColor(0.2f, 1.0f, 0.4f);

	/** @brief 剩余展示时间（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Notification")
	float RemainingTime = 3.5f;

	/** @brief 总持续时间（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Notification")
	float TotalDuration = 3.5f;
};

/**
 * @class ACWHUD
 * @brief 客户端原生 Canvas 视口交互与渲染 HUD
 *
 * 遵循《系统架构总纲》与《UE5_客户端架构规约》§2.2：
 * 1. 顶部 8 方位 420px 沉浸式罗盘 (Compass Bar)；
 * 2. 准星与空间动态三通道交互提示框 (Reticle & Prompt)；
 * 3. 右上角世界情势战报与目标简讯 (Situation Briefing)；
 * 4. 三通道对话与博弈悬浮模态窗 (Dialogue & Negotiation Modal)，支持鼠标悬停与点击判定；
 * 5. 全要素角色面板与背包 (Inventory Sheet)，支持消耗品 [使用 (Use)] 与 [丢弃 (Drop)]；
 * 6. 老滚式尸体搜刮面板 (Corpse Looting) 与 [R] 全部拿走功能；
 * 7. 暂停主菜单与工业级存档/读档浏览器 (Save/Load Browser)。
 */
UCLASS()
class THECOVERTWEB_API ACWHUD : public AHUD
{
	GENERATED_BODY()
public:
	ACWHUD();

	virtual void BeginPlay() override;
	virtual void DrawHUD() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ==========================================
	// 顶部罗盘参数配置
	// ==========================================

	/** @brief 罗盘主横条宽度（默认 420px） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Compass")
	float CompassWidth = 420.0f;

	/** @brief 罗盘主横条高度（默认 32px） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Compass")
	float CompassHeight = 32.0f;

	/** @brief 罗盘距视口顶部间距（默认 22px） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Compass")
	float CompassTopOffset = 22.0f;

	/** @brief 罗盘可视半视场角（默认 45 度） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Compass")
	float CompassHalfFOV = 45.0f;

	/** @brief 罗盘追踪的地标兴趣点集合 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Compass")
	TArray<FCWCompassPOI> TrackedPOIs;

	// ==========================================
	// 对话与交涉模态状态
	// ==========================================

	/** @brief 对话模态窗口是否激活 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Dialogue")
	bool bIsDialogueActive = false;

	/** @brief 当前帧对话面板是否由 UMG 接管（HUD::DrawHUD 每帧刷新） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Dialogue")
	bool bDialogueUMGActive = false;

	/** @brief 当前帧搜刮面板是否由 UMG 接管 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Looting")
	bool bLootingUMGActive = false;

	/** @brief 当前帧扒窃面板是否由 UMG 接管 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Pickpocket")
	bool bPickpocketUMGActive = false;

	/** @brief 当前帧暂停/存档/读档面板是否由 UMG 接管 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|PauseMenu")
	bool bPauseUMGActive = false;

	/** @brief 当前帧背包面板是否由 UMG 接管 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Inventory")
	bool bInventoryUMGActive = false;

	/** @brief 当前帧文书阅读面板是否由 UMG 接管 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Inventory")
	bool bDocumentUMGActive = false;

	/** @brief 当前帧角色档案面板是否由 UMG 接管 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|CharacterSheet")
	bool bCharacterSheetUMGActive = false;

	/** @brief 最近一次 UI 关闭的时间戳（用于 250ms 防抖动） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Dialogue")
	double LastUIClosedTime = 0.0;

	/** @brief 获取最近一次 UI 关闭时间戳 */
	UFUNCTION(BlueprintPure, Category = "CW|HUD")
	double GetLastUIClosedTime() const { return LastUIClosedTime; }

	/** @brief 当前正在对话的目标 NPC 指针 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Dialogue")
	TObjectPtr<ACWNPCCharacter> CurrentDialogueNPC = nullptr;

	/** @brief 当前正在进行场景检查/探索对话的交互实体（宝箱/尸体/壁炉） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Dialogue")
	TObjectPtr<ACWInteractableActor> CurrentDialogueInteractable = nullptr;

	/** @brief 场景探索对话当前显示正文 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Dialogue")
	FString SceneDialogueBodyText;

	/** @brief 场景探索对话可选舞台提示 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Dialogue")
	FString SceneDialogueCueText;

	/** @brief 场景探索对话动态选项动作 ID 列表 */
	TArray<FName> SceneDialogueActionIDs;

	/** @brief 场景探索对话动态选项文案列表 */
	TArray<FString> SceneDialogueActionLabels;

	/** @brief 场景探索对话动态选项右侧标签列表 */
	TArray<FString> SceneDialogueActionTags;

	// ==========================================
	// 随身行囊与独立角色面板状态
	// ==========================================

	/** @brief 独立背包面板是否激活 (快捷键 I / Tab) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Inventory")
	bool bIsInventoryActive = false;

	/** @brief 独立角色属性面板是否激活 (快捷键 K) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|CharacterSheet")
	bool bIsCharacterSheetActive = false;

	/** @brief 完整因果任务图谱是否激活 (快捷键 J) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Journal")
	bool bIsQuestLogActive = false;

	/** @brief 商路地图面板是否激活 (快捷键 M / 页签) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Journal")
	bool bIsMapActive = false;

	/** @brief 现代化 UMG 背包控件类 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI")
	TSubclassOf<UCWInventoryWidget> InventoryWidgetClass;

	/** @brief 当前处于激活状态的 UMG 背包控件实例 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|UI")
	TObjectPtr<UCWInventoryWidget> ActiveInventoryWidget = nullptr;

	/** @brief 现代化 UMG 独立角色属性面板类 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI")
	TSubclassOf<UCWCharacterSheetWidget> CharacterSheetWidgetClass;

	/** @brief 当前处于激活状态的 UMG 角色属性面板实例 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|UI")
	TObjectPtr<UCWCharacterSheetWidget> ActiveCharacterSheetWidget = nullptr;

	/** @brief v3.0 实时因果遥测诊断面板类（未指定时默认使用 C++ UCWCausalTelemetryWidget） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Telemetry")
	TSubclassOf<UCWCausalTelemetryWidget> CausalTelemetryWidgetClass;

	/** @brief 当前因果遥测诊断面板实例 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Telemetry")
	TObjectPtr<UCWCausalTelemetryWidget> ActiveCausalTelemetryWidget = nullptr;

	/** @brief 遥测诊断面板当前是否可见 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Telemetry")
	bool bIsCausalTelemetryVisible = false;

	/** @brief 切换 v3.0 因果遥测诊断面板 (F8 / cw.Telemetry.Toggle) */
	UFUNCTION(BlueprintCallable, Exec, Category = "CW|Telemetry")
	void ToggleCausalTelemetry();

	UFUNCTION(BlueprintCallable, Category = "CW|Telemetry")
	void SetCausalTelemetryVisible(bool bVisible);

	UFUNCTION(BlueprintPure, Category = "CW|Telemetry")
	bool IsCausalTelemetryVisible() const { return bIsCausalTelemetryVisible; }

	/** @brief 注册罗盘地标兴趣点 */
	UFUNCTION(BlueprintCallable, Category = "CW|Compass")
	void RegisterPOI(FName Name, const FVector& Location, FLinearColor Color = FLinearColor(1.f, 0.8f, 0.2f));

	/** @brief 清空罗盘地标缓存（跨关卡切换防残留） */
	UFUNCTION(BlueprintCallable, Category = "CW|Compass")
	void ClearPOIs() { TrackedPOIs.Empty(); }

	/** @brief 计算罗盘图钉屏幕 X 坐标位置 */
	UFUNCTION(BlueprintPure, Category = "CW|Compass")
	static bool CalculateCompassPosition(
		float CenterX,
		float BarWidth,
		float HalfFOV,
		float CameraYaw,
		float TargetYaw,
		float& OutScreenX);

	// ==========================================
	// 2D 素材接入（CWUIKit）：全部返回 bool，false 表示未接入/未导入 → 调用方走原占位绘制
	// ==========================================

	/** @brief 取素材纹理（懒加载 + 缓存，缺失返回 nullptr） */
	UFUNCTION(BlueprintCallable, Category = "CW|UIKit")
	UTexture2D* UIKitTexture(FName AssetId);

	/** @brief 素材是否可用（纹理已导入且全局开关打开） */
	UFUNCTION(BlueprintPure, Category = "CW|UIKit")
	bool HasUIKitTexture(FName AssetId);

	/** @brief 本次运行已成功解析的素材数量（诊断/日志用） */
	UFUNCTION(BlueprintPure, Category = "CW|UIKit")
	int32 GetUIKitLoadedCount() const;

	/** @brief 打开与指定 NPC 的对话窗口（暂停游戏并呼出鼠标指针） */
	UFUNCTION(BlueprintCallable, Category = "CW|Dialogue")
	void OpenDialogue(ACWNPCCharacter* InNPC);

	/** @brief 打开面向场景交互实体（宝箱/尸体/壁炉）的探索检查对话 */
	UFUNCTION(BlueprintCallable, Category = "CW|Dialogue")
	void OpenInteractableDialogue(ACWInteractableActor* InInteractable);

	/** @brief 关闭对话模态窗口（恢复游戏并隐藏鼠标指针） */
	UFUNCTION(BlueprintCallable, Category = "CW|Dialogue")
	void CloseDialogue();

	/** @brief 键盘数字键快捷执行通道选项 [1], [2], [3], [4] */
	UFUNCTION(BlueprintCallable, Category = "CW|Dialogue")
	void ExecuteChannelOption(int32 OptionIndex);

	/** @brief 处理鼠标左键点击 UI 区域判定 */
	UFUNCTION(BlueprintCallable, Category = "CW|Dialogue")
	void HandleMouseClick();

	/** @brief 获取当前对话窗口是否开启 */
	UFUNCTION(BlueprintPure, Category = "CW|Dialogue")
	bool IsDialogueOpen() const { return bIsDialogueActive; }

	/** @brief 对话选项滚动偏移行数 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Dialogue")
	int32 DialogueScrollOffset = 0;

	/** @brief 单页最大可见对话选项数 (FNV 纵列默认 6) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Dialogue")
	int32 MaxVisibleDialogueChoices = 6;

	/** @brief 是否展示类魂战斗操作指南卡片 (默认关闭，按快捷键切换) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI")
	bool bShowControlsHelp = false;

	/** @brief 切换类魂战斗操作指南展示状态 */
	UFUNCTION(BlueprintCallable, Category = "CW|UI")
	void ToggleControlsHelp() { bShowControlsHelp = !bShowControlsHelp; }

	/** @brief 滚动对话选项列表 */
	UFUNCTION(BlueprintCallable, Category = "CW|Dialogue")
	void ScrollDialogueOptions(int32 Delta);

	/** @brief 切换背包面板开启/关闭状态 */
	UFUNCTION(BlueprintCallable, Category = "CW|Inventory")
	void ToggleInventory();

	/** @brief 打开背包面板 */
	UFUNCTION(BlueprintCallable, Category = "CW|Inventory")
	void OpenInventory();

	/** @brief 关闭背包面板 */
	UFUNCTION(BlueprintCallable, Category = "CW|Inventory")
	void CloseInventory();

	/** @brief 丢弃背包中指定槽位的物品（在玩家脚边生成物理掉落物） */
	UFUNCTION(BlueprintCallable, Category = "CW|Inventory")
	void DropInventoryItem(int32 ItemIndex);

	/** @brief 使用背包中指定槽位的消耗品（金创药水恢复 HP，野战干粮恢复 AP） */
	UFUNCTION(BlueprintCallable, Category = "CW|Inventory")
	void UseInventoryItem(int32 ItemIndex);

	/** @brief 获取背包面板是否开启 */
	UFUNCTION(BlueprintPure, Category = "CW|Inventory")
	bool IsInventoryOpen() const { return bIsInventoryActive; }

	/** @brief 背包分类筛选（0=全部, 1=药剂补给, 2=文书密信, 3=物证钥匙, 4=财货器具） */
	UFUNCTION(BlueprintPure, Category = "CW|Inventory")
	int32 GetInventoryCategoryFilter() const { return InventoryCategoryFilter; }

	/** @brief 设置背包分类筛选并重置选中槽位（背包界面蓝图调用） */
	UFUNCTION(BlueprintCallable, Category = "CW|Inventory")
	void SetInventoryCategoryFilter(int32 FilterIndex)
	{
		InventoryCategoryFilter = FilterIndex;
		SelectedInventorySlotIndex = 0;
	}

	/** @brief 背包当前选中槽位在原始列表中的索引 */
	UFUNCTION(BlueprintPure, Category = "CW|Inventory")
	int32 GetSelectedInventorySlotIndex() const { return SelectedInventorySlotIndex; }

	/** @brief 设置背包选中槽位（背包界面蓝图调用） */
	UFUNCTION(BlueprintCallable, Category = "CW|Inventory")
	void SetSelectedInventorySlotIndex(int32 SlotIndex) { SelectedInventorySlotIndex = SlotIndex; }

	/** @brief 切换独立角色属性面板 (K) */
	UFUNCTION(BlueprintCallable, Category = "CW|CharacterSheet")
	void ToggleCharacterSheet();

	/** @brief 打开独立角色属性面板 */
	UFUNCTION(BlueprintCallable, Category = "CW|CharacterSheet")
	void OpenCharacterSheet();

	/** @brief 关闭独立角色属性面板 */
	UFUNCTION(BlueprintCallable, Category = "CW|CharacterSheet")
	void CloseCharacterSheet();

	/** @brief 获取角色属性面板是否开启 */
	UFUNCTION(BlueprintPure, Category = "CW|CharacterSheet")
	bool IsCharacterSheetOpen() const { return bIsCharacterSheetActive; }

	/** @brief 切换完整因果任务图谱面板 (J) */
	UFUNCTION(BlueprintCallable, Category = "CW|Journal")
	void ToggleQuestLog();

	/** @brief 打开完整因果任务图谱面板 */
	UFUNCTION(BlueprintCallable, Category = "CW|Journal")
	void OpenQuestLog();

	/** @brief 关闭完整因果任务图谱面板 */
	UFUNCTION(BlueprintCallable, Category = "CW|Journal")
	void CloseQuestLog();

	/** @brief 获取完整因果任务图谱是否开启 */
	UFUNCTION(BlueprintPure, Category = "CW|Journal")
	bool IsQuestLogOpen() const { return bIsQuestLogActive; }

	/** @brief 切换商路地图面板 (M) */
	UFUNCTION(BlueprintCallable, Category = "CW|Journal")
	void ToggleMap();

	/** @brief 打开商路地图面板 */
	UFUNCTION(BlueprintCallable, Category = "CW|Journal")
	void OpenMap();

	/** @brief 关闭商路地图面板 */
	UFUNCTION(BlueprintCallable, Category = "CW|Journal")
	void CloseMap();

	/** @brief 获取商路地图是否开启 */
	UFUNCTION(BlueprintPure, Category = "CW|Journal")
	bool IsMapOpen() const { return bIsMapActive; }

	/** @brief 获取文书阅读界面是否开启 */
	UFUNCTION(BlueprintPure, Category = "CW|Inventory")
	bool IsReadingDocumentOpen() const { return bIsReadingDocument; }

	/** @brief 打开文书阅读模态 */
	UFUNCTION(BlueprintCallable, Category = "CW|Inventory")
	void OpenDocumentReader(const FText& InTitle, const FText& InBody);

	/** @brief 关闭文书阅读模态 */
	UFUNCTION(BlueprintCallable, Category = "CW|Inventory")
	void CloseDocumentReader();

	// ==========================================
	// 老滚式尸体搜刮面板状态
	// ==========================================

	/** @brief 搜刮面板是否处于激活状态 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Looting")
	bool bIsLootingActive = false;

	/** @brief 商店/以物易物交易面板是否处于激活状态 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Trade")
	bool bIsTradeActive = false;

	/** @brief 当前正在交易的商人 NPC */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Trade")
	TObjectPtr<ACWNPCCharacter> CurrentTradeNPC = nullptr;

	/** @brief 当前正在搜刮的死者 NPC 实例 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Looting")
	TObjectPtr<ACWNPCCharacter> CurrentLootingNPC = nullptr;

	/** @brief 当前正在搜刮的场景容器/遗体实例 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Looting")
	TObjectPtr<ACWInteractableActor> CurrentLootingInteractable = nullptr;

	/** @brief 打开对指定尸体的搜刮界面 */
	UFUNCTION(BlueprintCallable, Category = "CW|Looting")
	void OpenLooting(ACWNPCCharacter* InNPC);

	/** @brief 打开对指定场景箱子/静态尸体的多物品容器面板 */
	UFUNCTION(BlueprintCallable, Category = "CW|Looting")
	void OpenInteractableLooting(ACWInteractableActor* InInteractable);

	/** @brief 关闭搜刮界面 */
	UFUNCTION(BlueprintCallable, Category = "CW|Looting")
	void CloseLooting();

	/** @brief 获取搜刮界面是否处于开启状态 */
	UFUNCTION(BlueprintPure, Category = "CW|Looting")
	bool IsLootingOpen() const { return bIsLootingActive; }

	/** @brief 开启容器驱动的 FNV/Skyrim 风格商店与以物易物面板 */
	UFUNCTION(BlueprintCallable, Category = "CW|Trade")
	bool OpenTrade(ACWNPCCharacter* InMerchantNPC);

	/** @brief 关闭商店/交易面板 */
	UFUNCTION(BlueprintCallable, Category = "CW|Trade")
	void CloseTrade();

	UFUNCTION(BlueprintPure, Category = "CW|Trade")
	bool IsTradeOpen() const { return bIsTradeActive; }

	UFUNCTION(BlueprintPure, Category = "CW|Trade")
	ACWNPCCharacter* GetCurrentTradeNPC() const { return CurrentTradeNPC; }

	/** @brief 搜刮指定索引的单一战利品进入玩家背包 */
	UFUNCTION(BlueprintCallable, Category = "CW|Looting")
	void LootItem(int32 ItemIndex);

	/** @brief 一键搜刮所有战利品 [R] */
	UFUNCTION(BlueprintCallable, Category = "CW|Looting")
	void LootAllItems();

	// ==========================================
	// 活体顺手牵羊面板状态 (Pickpocketing Modal)
	// ==========================================

	/** @brief 活体顺手牵羊/扒窃面板是否处于激活状态 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Pickpocket")
	bool bIsPickpocketActive = false;

	/** @brief 当前正在扒窃的生者 NPC 实例 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Pickpocket")
	TObjectPtr<ACWNPCCharacter> CurrentPickpocketNPC = nullptr;

	/** @brief 打开对指定生者的顺手牵羊界面 */
	UFUNCTION(BlueprintCallable, Category = "CW|Pickpocket")
	void OpenPickpocketing(ACWNPCCharacter* InNPC);

	/** @brief 关闭顺手牵羊界面 */
	UFUNCTION(BlueprintCallable, Category = "CW|Pickpocket")
	void ClosePickpocketing();

	/** @brief 获取顺手牵羊界面是否开启 */
	UFUNCTION(BlueprintPure, Category = "CW|Pickpocket")
	bool IsPickpocketOpen() const { return bIsPickpocketActive; }

	/** @brief 执行顺手牵羊偷窃指定槽位的道具 */
	UFUNCTION(BlueprintCallable, Category = "CW|Pickpocket")
	void StealItem(int32 ItemIndex);

	/** @brief Step 2 双向反扒窃：潜行状态下将背包可栽赃物品暗中塞入目标口袋 */
	UFUNCTION(BlueprintCallable, Category = "CW|Pickpocket")
	void PlantItem(int32 PlayerInvIndex);

	/** @brief 切换扒窃弹窗的窃取/栽赃标签页 */
	UFUNCTION(BlueprintCallable, Category = "CW|Pickpocket")
	void SetPickpocketPlantMode(bool bEnable) { bPickpocketPlantTab = bEnable; }

	// ==========================================
	// 暂停菜单与存档浏览器状态
	// ==========================================

	/** @brief 暂停菜单是否开启 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|PauseMenu")
	bool bIsPauseMenuActive = false;

	/** @brief 是否处于阵亡恢复模式（复用暂停菜单，禁止关闭回尸体或保存） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|PauseMenu")
	bool bDeathScreenMode = false;

	/** @brief 暂停菜单当前子页面模式 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|PauseMenu")
	ECWPauseSubMenuMode PauseSubMenuMode = ECWPauseSubMenuMode::Main;

	/** @brief 打开暂停主菜单 */
	UFUNCTION(BlueprintCallable, Category = "CW|PauseMenu")
	void OpenPauseMenu();

	/** @brief 打开阵亡恢复菜单 */
	UFUNCTION(BlueprintCallable, Category = "CW|PauseMenu")
	void OpenDeathMenu();

	/** @brief 关闭暂停主菜单 */
	UFUNCTION(BlueprintCallable, Category = "CW|PauseMenu")
	void ClosePauseMenu();

	/** @brief 切换暂停主菜单 */
	UFUNCTION(BlueprintCallable, Category = "CW|PauseMenu")
	void TogglePauseMenu();

	/** @brief 导航至保存游戏浏览器 */
	UFUNCTION(BlueprintCallable, Category = "CW|PauseMenu")
	void OpenSaveGameBrowser();

	/** @brief 导航至读取游戏浏览器 */
	UFUNCTION(BlueprintCallable, Category = "CW|PauseMenu")
	void OpenLoadGameBrowser();

	/** @brief 返回暂停菜单一级主界面 */
	UFUNCTION(BlueprintCallable, Category = "CW|PauseMenu")
	void BackToPauseMainMenu();

	/** @brief 刷新存档槽位元数据列表 */
	UFUNCTION(BlueprintCallable, Category = "CW|PauseMenu")
	void RefreshSaveSlotList();

	/** @brief 获取暂停菜单是否开启 */
	UFUNCTION(BlueprintPure, Category = "CW|PauseMenu")
	bool IsPauseMenuOpen() const { return bIsPauseMenuActive; }

	/** @brief 判定是否开启了任意模态窗口（用于移动与输入阻断） */
	UFUNCTION(BlueprintPure, Category = "CW|HUD")
	bool IsAnyModalOpen() const { return bIsDialogueActive || bIsInventoryActive || bIsCharacterSheetActive || bIsQuestLogActive || bIsMapActive || bIsLootingActive || bIsTradeActive || bIsPauseMenuActive || bIsPickpocketActive || bIsReadingDocument; }

	/** @brief 关闭所有模态界面状态，保障状态机单模态互斥 (P1-4) */
	UFUNCTION(BlueprintCallable, Category = "CW|HUD")
	void CloseAllModalStates();

	// ==========================================
	// 战斗反馈与通知横幅
	// ==========================================

	/** @brief 触发近战命中准心反馈（持续 0.25 秒） */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	void ShowHitMarker() { HitMarkerTimer = 0.25f; }

	/** @brief 获取当前命中准心反馈剩余时间（秒） */
	UFUNCTION(BlueprintPure, Category = "CW|Combat")
	float GetHitMarkerTimer() const { return HitMarkerTimer; }

	/** @brief 记录最近交战的敌对 NPC，令敌方血条/架势条在战斗中持续可见 */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	void RecordCombatTarget(AActor* TargetActor, float Duration = 6.0f);

	/** @brief 获取最近交战且仍有效的敌对 NPC */
	UFUNCTION(BlueprintPure, Category = "CW|Combat")
	ACWNPCCharacter* GetLastCombatTarget() const { return LastCombatTarget.Get(); }

	/** @brief 递减最近交战目标保活计时 */
	void TickCombatTarget(float DeltaSeconds);

	/** @brief 抛洒浮动跳字 */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	void AddFloatingDamage(float InDamage, bool bInCrit, const FVector& InWorldLoc);

	/** @brief 抛洒语义战斗反馈飘字（弹反/破防/格挡/处决/弹刀等） */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	void AddCombatCallout(const FString& Label, FLinearColor Color, const FVector& InWorldLoc, bool bEmphasize = false);

	/** @brief 弹出屏幕通知横幅 */
	UFUNCTION(BlueprintCallable, Category = "CW|HUD")
	void ShowNotification(const FString& Message, FLinearColor Color = FLinearColor(0.2f, 1.0f, 0.4f), float Duration = 3.5f);

	/** @brief 当前活跃的屏幕通知队列 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|HUD")
	TArray<FCWHUDNotification> ActiveNotifications;

	/** @brief 在 NPC 实体头顶弹出世界投影对白气泡（同说话人就地刷新，不占用屏幕顶部通知栏） */
	UFUNCTION(BlueprintCallable, Category = "CW|HUD")
	void ShowOverheadBark(
		AActor* SpeakerActor,
		const FString& SpeakerName,
		const FString& Message,
		FLinearColor AccentColor = FLinearColor(0.95f, 0.88f, 0.65f, 1.0f),
		float Duration = 3.4f);

	/** @brief 当前活跃的 NPC 头顶对白气泡队列 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|HUD")
	TArray<FCWOverheadBark> ActiveOverheadBarks;

	/**
	 * @brief 多行文本智能自动折行绘制辅助函数
	 * @return 绘制的总行数
	 */
	/** @brief 统一的亮/暗场景高可读文本、精准居中与右对齐绘制 */


	/** @brief 清空打字机状态并为下一条回复重新开始逐字播放 */
	void ResetDialogueTypewriterForNextReply()
	{
		DialogueTypewriterFullText.Empty();
		DialogueTypewriterVisibleCount = 0;
		DialogueTypewriterLastTickTime = FPlatformTime::Seconds();
		DialogueTypewriterCharBudget = 0.0f;
		DialogueTypewriterPauseTimer = 0.0f;
		bDialogueTypewriterComplete = false;
	}

public:
	// ==========================================
	// 封装后的 UI/反馈状态访问器（无友元直访）
	// ==========================================

	float GetHitMarkerTimer() const { return HitMarkerTimer; }
	void SetHitMarkerTimer(float Value) { HitMarkerTimer = Value; }
	void DecayHitMarkerTimer(float DeltaSeconds) { HitMarkerTimer = FMath::Max(0.0f, HitMarkerTimer - DeltaSeconds); }

	ACWNPCCharacter* GetLastCombatTarget() const { return LastCombatTarget.Get(); }
	float GetLastCombatTargetTimer() const { return LastCombatTargetTimer; }

	TArray<FCWFloatingDamage>& GetActiveFloatingDamages() { return ActiveFloatingDamages; }
	const TArray<FCWFloatingDamage>& GetActiveFloatingDamages() const { return ActiveFloatingDamages; }

	bool IsPickpocketPlantTab() const { return bPickpocketPlantTab; }
	void SetPickpocketPlantTab(bool bInPlantTab) { bPickpocketPlantTab = bInPlantTab; }

	// 对话打字机与历史状态访问器
	const FString& GetDialogueTypewriterFullText() const { return DialogueTypewriterFullText; }
	void SetDialogueTypewriterFullText(const FString& InText) { DialogueTypewriterFullText = InText; }
	int32 GetDialogueTypewriterVisibleCount() const { return DialogueTypewriterVisibleCount; }
	void SetDialogueTypewriterVisibleCount(int32 Count) { DialogueTypewriterVisibleCount = Count; }
	double GetDialogueTypewriterLastTickTime() const { return DialogueTypewriterLastTickTime; }
	void SetDialogueTypewriterLastTickTime(double Time) { DialogueTypewriterLastTickTime = Time; }
	float GetDialogueTypewriterCharBudget() const { return DialogueTypewriterCharBudget; }
	void SetDialogueTypewriterCharBudget(float Budget) { DialogueTypewriterCharBudget = Budget; }
	float GetDialogueTypewriterPauseTimer() const { return DialogueTypewriterPauseTimer; }
	void SetDialogueTypewriterPauseTimer(float Timer) { DialogueTypewriterPauseTimer = Timer; }
	bool IsDialogueTypewriterComplete() const { return bDialogueTypewriterComplete; }
	void SetDialogueTypewriterComplete(bool bComplete) { bDialogueTypewriterComplete = bComplete; }
	bool IsDialogueHistoryVisible() const { return bShowDialogueHistory; }
	void SetDialogueHistoryVisible(bool bShow) { bShowDialogueHistory = bShow; }
	int32 GetDialogueHistoryScrollOffset() const { return DialogueHistoryScrollOffset; }
	void SetDialogueHistoryScrollOffset(int32 Offset) { DialogueHistoryScrollOffset = Offset; }
	TArray<FCWDialogueHistoryEntry>& GetFallbackDialogueHistory() { return FallbackDialogueHistory; }
	const TArray<FCWDialogueHistoryEntry>& GetFallbackDialogueHistory() const { return FallbackDialogueHistory; }

	void SkipDialogueTypewriter()
	{
		DialogueTypewriterVisibleCount = DialogueTypewriterFullText.Len();
		DialogueTypewriterCharBudget = 0.0f;
		DialogueTypewriterPauseTimer = 0.0f;
		bDialogueTypewriterComplete = true;
	}

	// 文书阅读模态状态访问器
	bool IsReadingDocument() const { return bIsReadingDocument; }
	void SetReadingDocument(bool bReading) { bIsReadingDocument = bReading; }
	const FText& GetActiveDocumentTitle() const { return ActiveDocumentTitle; }
	void SetActiveDocumentTitle(const FText& InTitle) { ActiveDocumentTitle = InTitle; }
	const FText& GetActiveDocumentBody() const { return ActiveDocumentBody; }
	void SetActiveDocumentBody(const FText& InBody) { ActiveDocumentBody = InBody; }

	// 存档槽位缓存访问器
	TArray<FCWSaveSlotMetadata>& GetCachedSaveSlots() { return CachedSaveSlots; }
	const TArray<FCWSaveSlotMetadata>& GetCachedSaveSlots() const { return CachedSaveSlots; }

private:
	float HitMarkerTimer = 0.0f;
	TWeakObjectPtr<ACWNPCCharacter> LastCombatTarget;
	float LastCombatTargetTimer = 0.0f;
	TArray<FCWFloatingDamage> ActiveFloatingDamages;

	bool bPickpocketPlantTab = false;

	FString DialogueTypewriterFullText;
	int32 DialogueTypewriterVisibleCount = 0;
	double DialogueTypewriterLastTickTime = 0.0;
	float DialogueTypewriterCharBudget = 0.0f;
	float DialogueTypewriterPauseTimer = 0.0f;
	bool bDialogueTypewriterComplete = true;
	bool bShowDialogueHistory = false;
	int32 DialogueHistoryScrollOffset = 0;
	TArray<FCWDialogueHistoryEntry> FallbackDialogueHistory;

	bool bIsReadingDocument = false;
	FText ActiveDocumentTitle;
	FText ActiveDocumentBody;

	TArray<FCWSaveSlotMetadata> CachedSaveSlots;
};
