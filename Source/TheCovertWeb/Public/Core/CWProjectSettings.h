// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "CWProjectSettings.generated.h"

class APawn;
class AHUD;
class UAnimInstance;
class UDataAsset;
class UStaticMesh;
class UStringTable;
class UCWCharacterAnimSetDataAsset;
class UCWUIKitRegistryDataAsset;
class UCWHUDRootWidget;
class UCWDialogueWidget;
class UCWOverheadBarkWidget;
class UCWInventoryScreenWidget;
class UCWDocumentReaderWidget;
class UCWQuestLogWidget;
class UCWMapWidget;
class UCWPauseMenuWidget;
class UCWLootingWidget;
class UCWTradeWidget;
class UCWCharacterSheetPanelWidget;
class UCWCausalTelemetryWidget;
class UCWInputConfigDataAsset;
class UCWInteractableVisualDataAsset;
class UCWItemVisualDataAsset;
class UCWGestureLibraryDataAsset;
class UCWCognitiveActionCatalogDataAsset;
class UCWActionPresentationDataAsset;
class UCWNPCVisualProfileDataAsset;
class UCWWeaponDataAsset;
class UCWSceneDefinitionDataAsset;
class ACWNPCCharacter;
class UCameraShakeBase;

/** @brief 白盒占位几何类型（替代散落在各处的 `/Engine/BasicShapes/*` 硬编码路径） */
UENUM(BlueprintType)
enum class ECWWhiteboxShape : uint8
{
	Cube UMETA(DisplayName = "立方体"),
	Cylinder UMETA(DisplayName = "圆柱体"),
	Plane UMETA(DisplayName = "平面"),
	Sphere UMETA(DisplayName = "球体")
};

/**
 * @class UCWProjectSettings
 * @brief L1 全局项目配置层（Project Settings -> Game -> TheCovertWeb）
 *
 * 设计目标（对应《TheCovertWeb 项目架构审计与工程化改造实施方案》§3.2 L1）：
 *   1. 成为 Runtime 业务代码唯一的"默认类 / 默认资产"入口，杜绝 ConstructorHelpers 与
 *      `/Game/`、`/Engine/` 硬编码路径散落在构造函数中；
 *   2. 全部资产引用使用软引用（TSoftClassPtr / TSoftObjectPtr），支持编辑器下拉选择、
 *      跨设备兼容下发与按需同步解析，不参与 CDO 构造期同步加载；
 *   3. 配置持久化到 Config/DefaultGame.ini 的 `[/Script/TheCovertWeb.CWProjectSettings]` 段，
 *      替换默认资产 **0 行 C++ 改动、0 次重编译**。
 *
 * 约定：C++ 默认值一律为空（nullptr），实际资产路径只写在 ini / 编辑器面板中。
 * 任何消费方都必须写成 `Settings->ResolveXxx(原生兜底类)` 的空指针安全形式。
 */
UCLASS(config = Game, defaultconfig, BlueprintType, meta = (DisplayName = "TheCovertWeb"))
class THECOVERTWEB_API UCWProjectSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UCWProjectSettings();

	/** @brief 全局唯一访问器（返回 CDO，永不返回空指针） */
	static const UCWProjectSettings* Get();

	/** @brief 便捷访问器（可写，仅限编辑器工具/编辑器面板使用） */
	static UCWProjectSettings* GetMutable();

	virtual FName GetCategoryName() const override;
	virtual FName GetSectionName() const override;

	// ------------------------------------------------------------------
	// 核心框架类（P0 已接入 ACWGameModeBase）
	// ------------------------------------------------------------------

	/** @brief 默认玩家 Pawn 蓝图类（建议 BP_CWCharacter）；未配置或加载失败时回退原生 ACWCharacter */
	UPROPERTY(config, EditAnywhere, Category = "Core|Classes", meta = (AllowedClasses = "/Script/Engine.Pawn"))
	TSoftClassPtr<APawn> DefaultPawnClass;

	/** @brief 默认 NPC 蓝图类（场景构建器生成敌人用，建议 BP_CWNPCCharacter） */
	UPROPERTY(config, EditAnywhere, Category = "Core|Classes")
	TSoftClassPtr<ACWNPCCharacter> DefaultNPCClass;

	/** @brief 备用/副手武器数据资产（竞技场生成用，如 DA_SwordCombat） */
	UPROPERTY(config, EditAnywhere, Category = "Core|Classes")
	TSoftObjectPtr<UCWWeaponDataAsset> SecondaryWeaponAsset;

	/** @brief 命中镜头震动类（建议 BP_CameraShake_Hit_Enemy） */
	UPROPERTY(config, EditAnywhere, Category = "Core|Classes")
	TSoftClassPtr<UCameraShakeBase> HitCameraShakeClass;

	/** @brief 最小沙盒关卡定义（建议 DA_MinimalSandbox；缺失时回退读 SceneDefs/MinimalSandbox.json） */
	UPROPERTY(config, EditAnywhere, Category = "Core|Classes")
	TSoftObjectPtr<UCWSceneDefinitionDataAsset> MinimalSandboxDefinition;

	/** @brief 默认 HUD 蓝图类（建议 BP_CWHUD）；未配置或加载失败时回退原生 ACWHUD */
	UPROPERTY(config, EditAnywhere, Category = "Core|Classes", meta = (AllowedClasses = "/Script/Engine.HUD"))
	TSoftClassPtr<AHUD> DefaultHUDClass;

	// ------------------------------------------------------------------
	// L2 数据资产层（Phase 1 落地，当前仅注册槽位，消费方以空指针安全兜底）
	// ------------------------------------------------------------------

	/** @brief 交互物视觉注册表（DA_InteractableVisuals → DT_InteractableVisuals） */
	UPROPERTY(config, EditAnywhere, Category = "Data|Visuals")
	TSoftObjectPtr<UCWInteractableVisualDataAsset> InteractableVisualRegistry;

	/** @brief 道具视觉注册表（DA_ItemVisuals → DT_ItemVisuals） */
	UPROPERTY(config, EditAnywhere, Category = "Data|Visuals")
	TSoftObjectPtr<UCWItemVisualDataAsset> ItemVisualRegistry;

	/** @brief UIKit 语义注册表（Phase 1：DA_UIKitRegistry，DT_UIKitAliases 承载业务语义→素材 ID） */
	UPROPERTY(config, EditAnywhere, Category = "Data|UI")
	TSoftObjectPtr<UCWUIKitRegistryDataAsset> UIKitRegistry;

	/** @brief 2D 素材包根路径（ini 配 /Game/UI/BlackRiver；多内容包或迁包时只改此处，零代码改动） */
	UPROPERTY(config, EditAnywhere, Category = "Data|UI")
	FString UIKitRootPackagePath;

	/** @brief 通用 UI 控件素材包根路径（Stage 1 拆分后指向 /Game/UI/Common；留空时全部回落 UIKitRootPackagePath） */
	UPROPERTY(config, EditAnywhere, Category = "Data|UI")
	FString UIKitCommonPackagePath;

	/** @brief 归属通用 UI 目录的子文件夹白名单（如 Chrome/Controls/Composites/Attributes/Emotions/HUD/Status） */
	UPROPERTY(config, EditAnywhere, Category = "Data|UI")
	TArray<FName> UIKitCommonFolders;

	/** @brief UI 主题数据资产（Phase 3：DA_CW_UITheme，取代 CWUITheme.h 静态常量） */
	UPROPERTY(config, EditAnywhere, Category = "Data|UI")
	TSoftObjectPtr<UDataAsset> UITheme;

	/** @brief 战斗数值配置（Phase 1：DA_CombatTuning，取代 CWCombatComponent 构造函数常量） */
	UPROPERTY(config, EditAnywhere, Category = "Data|Tuning")
	TSoftObjectPtr<UDataAsset> CombatTuning;

	/** @brief 移动与胶囊体配置（Phase 1：DA_LocomotionConfig） */
	UPROPERTY(config, EditAnywhere, Category = "Data|Tuning")
	TSoftObjectPtr<UDataAsset> LocomotionConfig;

	/** @brief 角色基础动作集（Phase 2：DA_CharacterAnimSet） */
	UPROPERTY(config, EditAnywhere, Category = "Data|Animation")
	TSoftObjectPtr<UCWCharacterAnimSetDataAsset> CharacterAnimSet;

	/** @brief 手势库（DA_GestureLibrary → DT_Gestures） */
	/** @brief 认知动作目录（Phase 2：DA_CognitiveActions -> DT_CognitiveActions） */
	UPROPERTY(config, EditAnywhere, Category = "Data|AI")
	TSoftObjectPtr<UCWCognitiveActionCatalogDataAsset> CognitiveActionCatalog;

	UPROPERTY(config, EditAnywhere, Category = "Data|Animation")
	TSoftObjectPtr<UCWGestureLibraryDataAsset> GestureLibrary;

	/** @brief 动作语义演出库（Phase 3：DA_ActionPresentations -> DT_ActionPresentations） */
	UPROPERTY(config, EditAnywhere, Category = "Data|Animation")
	TSoftObjectPtr<UCWActionPresentationDataAsset> ActionPresentationLibrary;

	/** @brief NPC 视觉档案（DA_NPCVisualProfiles → DT_NPCVisualProfiles） */
	UPROPERTY(config, EditAnywhere, Category = "Data|Animation")
	TSoftObjectPtr<UCWNPCVisualProfileDataAsset> NPCVisualProfile;

	/** @brief 全局 UI 文案 StringTable（Phase 1：ST_TheCovertWeb_UI） */
	UPROPERTY(config, EditAnywhere, Category = "Data|Localization")
	TSoftObjectPtr<UStringTable> GlobalUIStringTable;

	/** @brief 全局系统提示 StringTable（Phase 1：ST_TheCovertWeb_System） */
	UPROPERTY(config, EditAnywhere, Category = "Data|Localization")
	TSoftObjectPtr<UStringTable> GlobalSystemStringTable;

	// ------------------------------------------------------------------
	// 白盒占位几何（统一入口，杜绝 `/Engine/BasicShapes/*` 散落硬编码）
	// ------------------------------------------------------------------

	/** @brief 立方体白盒网格（默认 /Engine/BasicShapes/Cube） */
	UPROPERTY(config, EditAnywhere, Category = "Data|Whitebox")
	TSoftObjectPtr<UStaticMesh> WhiteboxCubeMesh;

	/** @brief 圆柱体白盒网格（默认 /Engine/BasicShapes/Cylinder） */
	UPROPERTY(config, EditAnywhere, Category = "Data|Whitebox")
	TSoftObjectPtr<UStaticMesh> WhiteboxCylinderMesh;

	/** @brief 平面白盒网格（默认 /Engine/BasicShapes/Plane） */
	UPROPERTY(config, EditAnywhere, Category = "Data|Whitebox")
	TSoftObjectPtr<UStaticMesh> WhiteboxPlaneMesh;

	/** @brief 球体白盒网格（默认 /Engine/BasicShapes/Sphere） */
	UPROPERTY(config, EditAnywhere, Category = "Data|Whitebox")
	TSoftObjectPtr<UStaticMesh> WhiteboxSphereMesh; 

	/** @brief 白盒动态材质基材（默认 /Engine/BasicShapes/BasicShapeMaterial，色值由 Color/BaseColor 参数驱动） */
	UPROPERTY(config, EditAnywhere, Category = "Data|Whitebox")
	TSoftObjectPtr<class UMaterialInterface> WhiteboxBaseMaterial;

	// ------------------------------------------------------------------
	// 灰度开关（回滚/对照验证用，默认关闭新路径）
	// ------------------------------------------------------------------

	/** @brief 编辑器启动时是否自动执行动画资产修复（原 ACWGameModeBase 内联行为，默认关闭，改由 TheCovertWebEditor 显式命令触发） */
	UPROPERTY(config, EditAnywhere, Category = "Switches|Runtime")
	bool bEnableEditorAssetFixupsOnStartup = false;

	/** @brief UMG 界面灰度开关（Phase 3：0=沿用 Canvas HUD，1=使用 UMG 层级；逐面板验证后切换） */
	UPROPERTY(config, EditAnywhere, Category = "Switches|Runtime")
	bool bUseUMGUI = true;

	/** @brief NPC 原地待机开关（保留 Idle 呼吸动画与 Combat/Flee 交战反应，关闭日常巡逻/游走/报信跑腿） */
	UPROPERTY(config, EditAnywhere, Category = "Switches|Runtime")
	bool bEnableStationaryNPCIdle = true;

	/** @brief 可选：在 UE 编辑器中创建的 UCWHUDRootWidget 蓝图子类（如 WBP_CWHUDRoot），用于可视化替换贴图、调整九宫格边距与主题参数；留空时使用原生 C++ 类 */
	UPROPERTY(config, EditAnywhere, Category = "UI|UMG")
	TSoftClassPtr<UCWHUDRootWidget> HUDRootWidgetClass;

	/** @brief Stage 2 试点：对话面板蓝图子类（建议 WBP_CWDialoguePanel，继承 UCWDialogueWidget）；留空时回退旧程序化构建 */
	UPROPERTY(config, EditAnywhere, Category = "UI|UMG")
	TSoftClassPtr<UCWDialogueWidget> DialogueWidgetClass;

	/** @brief Stage 2 试点：头顶 Bark 气泡蓝图子类（建议 WBP_CWOverheadBark，继承 UCWOverheadBarkWidget）；留空时回退旧程序化构建 */
	UPROPERTY(config, EditAnywhere, Category = "UI|UMG")
	TSoftClassPtr<UCWOverheadBarkWidget> OverheadBarkWidgetClass;

	/** @brief Stage 4：背包主界面蓝图子类（建议 WBP_CWInventoryScreen，继承 UCWInventoryScreenWidget）；留空时回退旧程序化背包树 */
	UPROPERTY(config, EditAnywhere, Category = "UI|UMG")
	TSoftClassPtr<UCWInventoryScreenWidget> InventoryScreenClass;

	/** @brief 文书阅读器蓝图子类（建议 WBP_CWDocumentReader，继承 UCWDocumentReaderWidget）；留空时回退程序化阅读器 */
	UPROPERTY(config, EditAnywhere, Category = "UI|UMG")
	TSoftClassPtr<UCWDocumentReaderWidget> DocumentReaderClass;

	/** @brief 实时因果遥测诊断面板蓝图子类（建议 WBP_CWCausalTelemetry，继承 UCWCausalTelemetryWidget）；留空时回退程序化诊断树 */
	UPROPERTY(config, EditAnywhere, Category = "UI|UMG")
	TSoftClassPtr<UCWCausalTelemetryWidget> CausalTelemetryWidgetClass;

	/** @brief 任务日志蓝图子类（建议 WBP_CWQuestLog，继承 UCWQuestLogWidget）；留空时回退程序化日志 */
	UPROPERTY(Config, EditAnywhere, Category = "UI", meta = (DisplayName = "任务日志蓝图类"))
	TSoftClassPtr<UCWQuestLogWidget> QuestLogWidgetClass;

	/** @brief 商路地图蓝图子类（建议 WBP_CWMap，继承 UCWMapWidget）；留空时不显示地图页 */
	UPROPERTY(Config, EditAnywhere, Category = "UI", meta = (DisplayName = "商路地图蓝图类"))
	TSoftClassPtr<UCWMapWidget> MapWidgetClass;

	/** @brief 暂停菜单蓝图子类（建议 WBP_CWPauseMenu，继承 UCWPauseMenuWidget）；留空时回退程序化暂停菜单 */
	UPROPERTY(Config, EditAnywhere, Category = "UI", meta = (DisplayName = "暂停菜单蓝图类"))
	TSoftClassPtr<UCWPauseMenuWidget> PauseMenuWidgetClass;

	/** @brief 搜刮/扒窃蓝图子类（建议 WBP_CWLooting，继承 UCWLootingWidget）；留空时回退程序化面板 */
	UPROPERTY(Config, EditAnywhere, Category = "UI", meta = (DisplayName = "搜刮与扒窃蓝图类"))
	TSoftClassPtr<UCWLootingWidget> LootingWidgetClass;

	/** @brief 商店/交易/以物易物蓝图子类（建议 WBP_CWTrade，继承 UCWTradeWidget） */
	UPROPERTY(Config, EditAnywhere, Category = "UI", meta = (DisplayName = "商店与以物易物蓝图类"))
	TSoftClassPtr<UCWTradeWidget> TradeWidgetClass;

	/** @brief 角色档案蓝图子类（建议 WBP_CWCharacterSheet，继承 UCWCharacterSheetPanelWidget）；留空时回退程序化档案 */
	UPROPERTY(Config, EditAnywhere, Category = "UI", meta = (DisplayName = "角色档案蓝图类"))
	TSoftClassPtr<UCWCharacterSheetPanelWidget> CharacterSheetWidgetClass;

	/** @brief Enhanced Input 灰度开关（Phase 4：0=旧式输入绑定，1=IMC/IA 资产驱动） */
	UPROPERTY(config, EditAnywhere, Category = "Switches|Runtime")
	bool bUseEnhancedInput = false;

	/** @brief Stage 3（P2）：Enhanced Input 统一映射资产（DA_CW_InputConfig）；仅在 bUseEnhancedInput=true 时生效 */
	UPROPERTY(config, EditAnywhere, Category = "Data|Input")
	TSoftObjectPtr<UCWInputConfigDataAsset> InputConfig;

	// ------------------------------------------------------------------
	// 空指针安全的解析入口（软引用 -> 硬引用，失败即回退原生类）
	// ------------------------------------------------------------------

	/** @brief 解析默认 Pawn 类；未配置/加载失败时返回 Fallback 并打 Warning */
	TSubclassOf<APawn> ResolveDefaultPawnClass(TSubclassOf<APawn> Fallback) const;

	/** @brief 解析默认 HUD 类；未配置/加载失败时返回 Fallback 并打 Warning */
	TSubclassOf<AHUD> ResolveDefaultHUDClass(TSubclassOf<AHUD> Fallback) const;

	/** @brief 解析 UMG HUD 根控件类（优先使用项目设置中配置的蓝图子类，未配置或加载失败时回退 Fallback） */
	TSubclassOf<UCWHUDRootWidget> ResolveHUDRootWidgetClass(TSubclassOf<UCWHUDRootWidget> Fallback) const;

	/** @brief 解析对话面板 WBP 蓝图子类（未配置或加载失败返回 nullptr，调用方回退程序化构建） */
	TSubclassOf<UCWDialogueWidget> ResolveDialogueWidgetClass() const;

	/** @brief 解析头顶 Bark WBP 蓝图子类（未配置或加载失败返回 nullptr，调用方回退程序化构建） */
	TSubclassOf<UCWOverheadBarkWidget> ResolveOverheadBarkWidgetClass() const;

	/** @brief 解析背包主界面 WBP 蓝图子类（未配置或加载失败返回 nullptr，调用方回退程序化背包树） */
	TSubclassOf<UCWInventoryScreenWidget> ResolveInventoryScreenWidgetClass() const;

	/** @brief 解析文书阅读器 WBP 蓝图子类（未配置或加载失败返回 nullptr，调用方回退程序化阅读器） */
	TSubclassOf<UCWDocumentReaderWidget> ResolveDocumentReaderWidgetClass() const;

	/** @brief 解析实时因果遥测诊断面板 WBP 蓝图子类（未配置或加载失败返回 nullptr，调用方回退程序化诊断树） */
	TSubclassOf<UCWCausalTelemetryWidget> ResolveCausalTelemetryWidgetClass() const;

	/** @brief 解析任务日志 WBP 类；未配置时返回空，由 CWHUDRootWidget 回退程序化树 */
	TSubclassOf<UCWQuestLogWidget> ResolveQuestLogWidgetClass() const;

	/** @brief 解析商路地图 WBP 类；未配置时返回空 */
	TSubclassOf<UCWMapWidget> ResolveMapWidgetClass() const;

	/** @brief 解析暂停菜单 WBP 类；未配置时返回空，由 CWHUDRootWidget 回退程序化树 */
	TSubclassOf<UCWPauseMenuWidget> ResolvePauseMenuWidgetClass() const;

	/** @brief 解析搜刮/扒窃 WBP 类；未配置时返回空，由 CWHUDRootWidget 回退程序化树 */
	TSubclassOf<UCWLootingWidget> ResolveLootingWidgetClass() const;

	/** @brief 解析商店/交易/以物易物 WBP 类 */
	TSubclassOf<UCWTradeWidget> ResolveTradeWidgetClass() const;

	/** @brief 解析角色档案 WBP 类；未配置时返回空，由 CWHUDRootWidget 回退程序化树 */
	TSubclassOf<UCWCharacterSheetPanelWidget> ResolveCharacterSheetWidgetClass() const;

	/** @brief 解析 Enhanced Input 映射配置资产（未配置或加载失败返回 nullptr，调用方回退旧版输入） */
	const UCWInputConfigDataAsset* ResolveInputConfig() const;

	/** @brief 同步解析任意数据资产槽位；空值返回 nullptr（不告警，允许功能未启用） */
	UDataAsset* ResolveDataAsset(const TSoftObjectPtr<UDataAsset>& Slot, const TCHAR* SlotName) const;

	/** @brief 解析角色基础动作集（未配置/加载失败返回 nullptr，调用方保持原状） */
	const UCWCharacterAnimSetDataAsset* ResolveCharacterAnimSet() const;

	/** @brief 解析白盒占位网格；未配置或加载失败返回 nullptr（调用方跳过赋值即可） */
	UStaticMesh* ResolveWhiteboxMesh(ECWWhiteboxShape Shape) const;

	/** @brief 解析白盒动态材质基材（未配置返回 nullptr，调用方回退引擎默认材质） */
	class UMaterialInterface* ResolveWhiteboxBaseMaterial() const;

	/** @brief 解析 UI 素材语义注册表（未配置/加载失败返回 nullptr，调用方退回内置兜底） */
	const UCWUIKitRegistryDataAsset* ResolveUIKitRegistry() const;

	/** @brief 解析交互物视觉注册表（未配置/加载失败返回 nullptr → 极简通用占位） */
	const UCWInteractableVisualDataAsset* ResolveInteractableVisual() const;

	/** @brief 解析道具视觉注册表（未配置/加载失败返回 nullptr → 极简通用占位） */
	const UCWItemVisualDataAsset* ResolveItemVisual() const;

	/** @brief 解析手势库（未配置/加载失败返回 nullptr → 手势播放直接失败，不崩） */
	const UCWGestureLibraryDataAsset* ResolveGestureLibrary() const;

	/** @brief 解析认知动作目录（未配置时调用方自动回落内置 10 项动作目录） */
	const UCWCognitiveActionCatalogDataAsset* ResolveCognitiveActionCatalog() const;

	/** @brief 解析动作语义演出库（未配置时调用方自动回落现有 DT_Gestures） */
	const UCWActionPresentationDataAsset* ResolveActionPresentationLibrary() const;

	/** @brief 解析 NPC 视觉档案（未配置/加载失败返回 nullptr → 保留构造期白盒占位） */
	const UCWNPCVisualProfileDataAsset* ResolveNPCVisualProfile() const;

	/** @brief 解析默认 NPC 类（未配置返回 Fallback） */
	TSubclassOf<ACWNPCCharacter> ResolveDefaultNPCClass(TSubclassOf<ACWNPCCharacter> Fallback) const;

	/** @brief 解析备用武器资产（未配置返回 nullptr） */
	UCWWeaponDataAsset* ResolveSecondaryWeaponAsset() const;

	/** @brief 解析命中镜头震动类（未配置返回 nullptr） */
	TSubclassOf<UCameraShakeBase> ResolveHitCameraShake() const;

	/** @brief 解析最小沙盒关卡定义（未配置返回 nullptr，调用方回退 JSON） */
	UCWSceneDefinitionDataAsset* ResolveMinimalSandboxDefinition() const;

	/** @brief 取 2D 素材包根路径（保证非空，末尾无斜杠） */
	FString GetUIKitRootPackagePath() const;

	/** @brief 按素材子目录解析对应的 2D 素材包根路径（命中 UIKitCommonFolders 时返回 UIKitCommonPackagePath） */
	FString GetUIKitPackageRootForFolder(FName Folder) const;
};
