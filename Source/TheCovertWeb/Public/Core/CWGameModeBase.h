// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Core/CWTypes.h"
#include "Dialogue/CWSemanticProvider.h"
#include "CWGameModeBase.generated.h"

class UCWWorldState;
class UCWWorldSimulation;
class UCWTagMatcher;
class UCWSaveManager;
class UCWBenchmarkRunner;
class UCWHttpSemanticProvider;
class UCWTextAssembler;
class UCWInteractionFlowDispatcher;

/**
 * @class ACWGameModeBase
 * @brief 因果世界主 GameMode 架构核心
 *
 * 承担因果世界生命周期初始化、单写真理源维护与自动化回归测试调度职责：
 * 1. 真理源与模拟器管理：初始化 UCWWorldState（SSOT 单一真理源）与 UCWWorldSimulation（权威单写者）；
 * 2. 子系统装配：实例化 UCWTagMatcher、UCWSaveManager、UCWTextAssembler、UCWInteractionFlowDispatcher 与 UCWHttpSemanticProvider（任务由 UWorldSubsystem UCWQuestWebSubsystem 承担）；
 * 3. 内容包装配与关卡实体初始化：对接 UCWSceneSetupSubsystem；
 * 4. 自动化无头基准测试调度。
 */
UCLASS()
class THECOVERTWEB_API ACWGameModeBase : public AGameModeBase
{
	GENERATED_BODY()

public:
	ACWGameModeBase();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void StartPlay() override;

	/** @brief 单一真理源只读状态仓库 (Single Source of Truth) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Simulation")
	UCWWorldState* WorldState;

	/** @brief 权威单写者因果世界模拟器 (Single-Writer Simulator) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Simulation")
	UCWWorldSimulation* WorldSimulation;

	/** @brief 语义标签闭包匹配器 (0 AI 成本快速门控) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Simulation")
	UCWTagMatcher* TagMatcher;

	/** @brief 异步大模型传输与认知规划提供器（[P1-4] 接口持有，切断对 HTTP 实现的编译耦合） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Simulation")
	TScriptInterface<ICWSemanticProvider> SemanticProvider;

	/** @brief Step 2 门禁后置受控台词组装器 (L1/L2/L3 + 4 条反疲劳裁剪) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Simulation")
	UCWTextAssembler* TextAssembler;

	/** @brief Step 2 通用交互与异步两拍仲裁调度器 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Simulation")
	UCWInteractionFlowDispatcher* InteractionDispatcher;

	/** @brief 工业级存档与读档管理子系统 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|SaveSystem")
	UCWSaveManager* SaveManager;

	/** @brief 无头自动化回归基准执行器（按需懒加载） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Testing")
	UCWBenchmarkRunner* BenchmarkRunner;

	/** @brief 通过相对路径加载数据驱动内容包场景 */
	UFUNCTION(BlueprintCallable, Category = "CW|Demo")
	bool SetupContentPackScene(const FString& PackRelativePath);

	/**
	 * @brief 执行自动化无头回归基准测试矩阵 (-aiwbench -aiwscenario=...)
	 * @param Scenario 测试场景代号
	 */
	void RunHeadlessBenchmark(const FString& Scenario);

	/**
	 * @brief 动态初始化搭建可试玩演示场景（生成地面网格、地标、障碍物、物理道具与城镇生态 NPC）
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Demo")
	void SetupPlayableDemoScene();

	/**
	 * @brief 动态初始化搭建独立战斗竞技场（纯净单地面、单敌人、单玩家）
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	void SetupCombatArenaScene();

	/**
	 * @brief 战斗视觉探针（仅 -cwcombatprobe 命令行开关下启用）
	 *
	 * 将玩家传送到假人正前方，自动打出完整三段连招，并在沿途播放引擎截图 + 记录位移/速度，
	 * 用于无人值守核验"连招跟手度 / 滑步漂移 / 第三段飞踢姿态"。
	 */
	void RunCombatVisualProbe();

	/**
	 * @brief 微型系统沙盒视觉与交互多角度校准探针（仅 -cwsandboxprobe 命令行开关下启用）
	 *
	 * 依次遍历出生点全景、北门告示牌聚焦、0.35s 过肩特写运镜、暗巷宝箱聚焦、UMG 背包面板与大门开启，
	 * 抓取视口渲染截图供自动化核验与肉眼精准校准。
	 */
	void RunSandboxVisualProbe();

	/** @brief 通用多机位视觉与机制校准探针 */
	void RunScenarioVisualProbe(const FString& ProbeTag);

	/**
	 * @brief 通用数据驱动最小接入示例场景装配
	 *
	 * 优先加载 /Game/Data/SceneDefs/DA_MinimalSandbox 资产，缺失时回退读取
	 * Content/Data/SceneDefs/MinimalSandbox.json 构建瞬态定义，全程不依赖每关 C++ SceneBuilder。
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Demo")
	bool SetupMinimalSandboxScene();

	/** @brief 最小接入示例三机位视觉探针 (-cwminimalprobe) */
	void RunMinimalVisualProbe();

	/**
	 * @brief [v2] 游戏启动前 LLM API Key 强门禁判定
	 * @details 本作强依赖大模型结合，未配置有效 Key 时禁止进入正常游玩并在启动前向玩家说明配置方式；
	 *          仅自动化无头测试与视觉探针豁免。
	 */
	static bool EvaluatePreGameLLMKeyGate(bool bHasConfiguredKey, bool bIsAutomatedSession, FString& OutBlockNotice);
};