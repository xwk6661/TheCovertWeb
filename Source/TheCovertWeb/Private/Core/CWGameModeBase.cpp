// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/CWGameModeBase.h"
#include "Core/CWProjectSettings.h"
#include "Core/CWAssetStreamingSubsystem.h"
#include "Core/Scene/CWSceneSetupSubsystem.h"
#include "Core/Scene/CWSceneDefinitionDataAsset.h"
#include "Core/Scene/CWVisualProbeSubsystem.h"
#include "Core/CWBenchmarkRunner.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWWeaponDataAsset.h"
#include "Combat/CWTargetingComponent.h"
#include "Combat/ICWCombatEntityInterface.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWTagMatcher.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Dialogue/CWSemanticProvider.h"
#include "Dialogue/CWHttpSemanticProvider.h"
#include "Dialogue/CWTextAssembler.h"
#include "Interaction/CWActionRuleSetDataAsset.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Interaction/CWSmartObjectComponent.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Dialogue/CWDialogueTypes.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacter.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCAIDataAsset.h"
#include "AI/CWKnowledgePropagationSubsystem.h"
#include "AI/CWNPCStrategyService.h"
#include "Core/CWSaveManager.h"
#include "Core/CWHUD.h"
#include "Inventory/CWItemActor.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Interaction/CWInteractionComponent.h"
#include "Interaction/CWInteractableActor.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMeshActor.h"
#include "Camera/CameraActor.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/MessageDialog.h"
#include "UnrealClient.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/Pawn.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "Core/CWLog.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/App.h"

ACWGameModeBase::ACWGameModeBase()
{
	WorldState = nullptr;
	WorldSimulation = nullptr;
	TagMatcher = nullptr;
	SaveManager = nullptr;
	BenchmarkRunner = nullptr;

	// 构造函数只设原生兜底类；蓝图类路径统一由 L1 全局配置层 UCWProjectSettings
	// （Config/DefaultGame.ini -> [/Script/TheCovertWeb.CWProjectSettings]）以软引用提供，
	// 构造函数内不再出现任何 ConstructorHelpers 与 `/Game/`、`/Engine/` 硬编码路径。
	DefaultPawnClass = ACWCharacter::StaticClass();
	HUDClass = ACWHUD::StaticClass();
}

void ACWGameModeBase::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	// 启动异步资源流式预加载（FStreamableManager），消除运行期热路径同步 IO 卡顿
	if (UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(this))
	{
		Streaming->PreloadCoreGameplayAssets();
	}

	// 0. 应用 L1 全局配置层（Project Settings -> Game -> TheCovertWeb）的软引用默认类。
	//    软引用解析失败时自动回退构造函数里的原生兜底类，保证任何存档/关卡都能起局。
	if (const UCWProjectSettings* ProjectSettings = UCWProjectSettings::Get())
	{
		DefaultPawnClass = ProjectSettings->ResolveDefaultPawnClass(DefaultPawnClass);
		HUDClass = ProjectSettings->ResolveDefaultHUDClass(HUDClass);
	}
	UE_LOG(LogCW, Log, TEXT("[CWGameModeBase] 默认类解析结果：Pawn=%s HUD=%s（来源 Project Settings -> Game -> TheCovertWeb）"),
		*GetNameSafe(DefaultPawnClass.Get()), *GetNameSafe(HUDClass.Get()));

	// 1. 初始化单一真理源状态仓库 (WorldState SSOT)
	WorldState = NewObject<UCWWorldState>(this, TEXT("WorldState"));

	// 2. 初始化权威单写者世界模拟器 (WorldSimulation)
	WorldSimulation = NewObject<UCWWorldSimulation>(this, TEXT("WorldSimulation"));
	WorldSimulation->Initialize(WorldState);
	if (UWorld* World = GetWorld())
	{
		if (UCWKnowledgePropagationSubsystem* KnowledgeBus = World->GetSubsystem<UCWKnowledgePropagationSubsystem>())
		{
			KnowledgeBus->BindToWorldSimulation(WorldSimulation);
		}
		if (UCWNPCStrategyService* StrategySvc = World->GetSubsystem<UCWNPCStrategyService>())
		{
			StrategySvc->BindToWorldSimulation(WorldSimulation);
		}
		if (UCWQuestWebSubsystem* QuestWeb = World->GetSubsystem<UCWQuestWebSubsystem>())
		{
			QuestWeb->BindToWorldSimulation(WorldSimulation);
		}
	}

	// 3. 初始化语义等价标签匹配器并加载默认同义闭包规则
	TagMatcher = NewObject<UCWTagMatcher>(this, TEXT("TagMatcher"));
	TagMatcher->InitializeDefaultRules();

	// 4. 初始化异步传输与受控文本组装/交互服务
	UCWHttpSemanticProvider* HttpProvider = NewObject<UCWHttpSemanticProvider>(this, TEXT("SemanticProvider"));
	HttpProvider->EnsureConfigLoaded();
	// [P1-4] 成员以接口持有；具体实现只在装配处出现，消费方不再编译耦合 HTTP 层
	SemanticProvider = HttpProvider;
	TextAssembler = NewObject<UCWTextAssembler>(this, TEXT("TextAssembler"));
	InteractionDispatcher = NewObject<UCWInteractionFlowDispatcher>(this, TEXT("InteractionDispatcher"));

	// 6. 初始化工业级存档管理器并绑定当前场景
	SaveManager = NewObject<UCWSaveManager>(this, TEXT("SaveManager"));
	SaveManager->Initialize(GetWorld());

	UE_LOG(LogCW, Log, TEXT("[CWGameModeBase] GameMode 初始化完毕，单写者因果权威与子系统装配就绪。"));
}


void ACWGameModeBase::StartPlay()
{
	Super::StartPlay();

	// Suppress on-screen debug warnings like 'NAVMESH NEEDS TO BE REBUILT'
	if (GEngine && GetWorld())
	{
		GEngine->Exec(GetWorld(), TEXT("DisableAllScreenMessages"));
	}

	// 注：原 `#if WITH_EDITOR` 的 -cwfixupblendspaces 开关与"首次进关卡自动修 BlendSpace"
	// 已在 Phase 0 迁出 Runtime 模块；需要修复时在编辑器执行 cw.FixupBlendSpaces
	// 或 unreal.CWEditorAnimationTools.fixup_locomotion_blend_spaces()（TheCovertWebEditor 模块）。

#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), TEXT("cwbench")) || FParse::Param(FCommandLine::Get(), TEXT("aiwbench")))
	{
		FString Scenario = TEXT("tes_features");
		if (!FParse::Value(FCommandLine::Get(), TEXT("cwscenario="), Scenario))
		{
			FParse::Value(FCommandLine::Get(), TEXT("aiwscenario="), Scenario);
		}

		UE_LOG(LogCW, Display, TEXT("================================================================"));
		UE_LOG(LogCW, Display, TEXT("   STARTING THECOVERTWEB AUTOMATED HEADLESS BENCHMARK (%s)"), *Scenario);
		UE_LOG(LogCW, Display, TEXT("================================================================"));

		RunHeadlessBenchmark(Scenario);
	}
	else
#endif
	{
		// [v2] 启动前强制 LLM API Key 门禁：未配置有效 Key 时直接说明并阻断进入游戏（仅自动化无头命令/非 Shipping 视觉探针豁免）
		bool bIsAutomatedProbe = IsRunningCommandlet()
			|| GIsAutomationTesting
			|| FApp::IsUnattended();
		const TCHAR* StartupCmd = FCommandLine::Get();
#if !UE_BUILD_SHIPPING
		if (FParse::Param(StartupCmd, TEXT("cwsceneprobe")) || FParse::Param(StartupCmd, TEXT("cwcombatprobe"))) { bIsAutomatedProbe = true; }
#endif
#if !UE_BUILD_SHIPPING
		if (FParse::Param(StartupCmd, TEXT("cwsandboxprobe")) || FParse::Param(StartupCmd, TEXT("cwminimalprobe"))) { bIsAutomatedProbe = true; }
#endif

		UCWLLMTransportClient* StartupTransport = SemanticProvider ? SemanticProvider->GetOrCreateTransportClient() : nullptr;
		if (StartupTransport)
		{
			StartupTransport->EnsureConfigLoaded();
		}
		const bool bHasConfiguredLLMKey = StartupTransport && StartupTransport->HasConfiguredApiKey();
		FString KeyBlockNotice;
		if (!EvaluatePreGameLLMKeyGate(bHasConfiguredLLMKey, bIsAutomatedProbe, KeyBlockNotice))
		{
			UE_LOG(LogCW, Error, TEXT("[PreGameGate] %s"), *KeyBlockNotice);
			FMessageDialog::Open(
				EAppMsgType::Ok,
				FText::FromString(KeyBlockNotice),
				FText::FromString(TEXT("TheCovertWeb — 启动前需要配置 LLM API Key")));

			if (UWorld* BlockWorld = GetWorld())
			{
				if (BlockWorld->WorldType == EWorldType::PIE)
				{
					TWeakObjectPtr<UWorld> WeakBlockWorld(BlockWorld);
					BlockWorld->GetTimerManager().SetTimerForNextTick([WeakBlockWorld]()
					{
						if (UWorld* W = WeakBlockWorld.Get())
						{
							UKismetSystemLibrary::QuitGame(W, W->GetFirstPlayerController(), EQuitPreference::Quit, false);
						}
					});
				}
				else
				{
					FPlatformMisc::RequestExit(false);
				}
			}
			else
			{
				FPlatformMisc::RequestExit(false);
			}
			return;
		}

		UWorld* World = GetWorld();
		FString MapName = World ? World->GetMapName() : TEXT("");
		if (World)
		{
			MapName.RemoveFromStart(World->StreamingLevelsPrefix);
		}
		if (MapName.Contains(TEXT("CombatArena")))
		{
			SetupCombatArenaScene();

			// 启动自检：玩家 Pawn 的实际控制权与战斗装配状态（3 秒后输出，覆盖登录/占控完成时点）
			if (World)
			{
				FTimerHandle StartupProbeHandle;
				TWeakObjectPtr<ACWGameModeBase> WeakGM(this);
				World->GetTimerManager().SetTimer(StartupProbeHandle, [WeakGM]()
				{
					ACWGameModeBase* SelfGM = WeakGM.Get();
					UWorld* ProbeWorld = SelfGM ? SelfGM->GetWorld() : nullptr;
					if (!SelfGM || !ProbeWorld)
					{
						return;
					}
					APlayerController* PC = ProbeWorld->GetFirstPlayerController();
					APawn* PlayerPawn = PC ? PC->GetPawn() : nullptr;

					UE_LOG(LogCW, Log, TEXT("[StartupProbe] 玩家控制器=%s 受控 Pawn=%s 类=%s"),
						PC ? TEXT("已创建") : TEXT("缺失"),
						PlayerPawn ? *PlayerPawn->GetName() : TEXT("缺失"),
						PlayerPawn ? *PlayerPawn->GetClass()->GetName() : TEXT("无"));

					if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(PlayerPawn))
					{
						UCWCombatComponent* Combat = PlayerChar->GetCombatComponent();

						UE_LOG(LogCW, Log, TEXT("[StartupProbe] 战斗组件=%s 武器=%s 轻击招式=%d 段 重击蒙太奇=%s 战技蒙太奇=%s"),
							Combat ? TEXT("有效") : TEXT("缺失"),
							(Combat && Combat->GetCurrentWeapon()) ? *Combat->GetCurrentWeapon()->GetName() : TEXT("NONE"),
							Combat ? Combat->LightAttackCombo.Num() : 0,
							(Combat && Combat->HeavyAttack.Montage) ? *Combat->HeavyAttack.Montage->GetName() : TEXT("NONE"),
							(Combat && Combat->GetCurrentWeapon() && Combat->GetCurrentWeapon()->WeaponArt.Montage)
								? *Combat->GetCurrentWeapon()->WeaponArt.Montage->GetName() : TEXT("NONE"));

						// 可选端到端战斗探针：命令行加 -cwcombatprobe 时自动模拟一次完整三段连招，
						// 并沿途抓取引擎截图 + 记录位移，用于无人值守验证"跟手度 / 滑步 / 飞踢姿态"。
#if !UE_BUILD_SHIPPING
						if (FParse::Param(FCommandLine::Get(), TEXT("cwcombatprobe")) && Combat)
						{
							SelfGM->RunCombatVisualProbe();
						}
#endif

					// 确保 ArenaEnemy 已与玩家完成战斗锁定与战术 AI 激活
	// 注：本处 TActorIterator 仅服务于调试探针/调试可视化，按迁移策略豁免（非运行时业务路径）。
					for (TActorIterator<ACWNPCCharacter> It(ProbeWorld); It; ++It)
					{
						ACWNPCCharacter* Enemy = *It;
						if (Enemy && Enemy->NPCID == FName(TEXT("Arena_Enemy")))
						{
							if (ACWAIController* AICon = Enemy->GetCWAIController())
							{
								if (!AICon->GetThreatActor() || AICon->GetAlertLevel() != ECWAlertLevel::Hostile)
								{
									Enemy->bIsTrainingDummy = false;
									Enemy->CombatTarget = PlayerPawn;
									AICon->TriggerHostileCombat(PlayerPawn);
									UE_LOG(LogCW, Log, TEXT("[StartupProbe] 重新为竞技场对手绑定玩家目标并激活战斗"));
								}
							}
							break;
						}
					}
				}
				else if (!PlayerPawn && PC)
				{
					UE_LOG(LogCW, Error, TEXT("[StartupProbe] 玩家控制器存在但没有任何受控 Pawn —— 输入将无处投递，攻击必然无响应！"));
				}
			}, 3.0f, false);
			}
		}
		else
		{
		FString CleanMapName = MapName;
		CleanMapName.RemoveFromStart(TEXT("L_"));
		const FString ContentPackPath = FPaths::ProjectContentDir() / TEXT("Data/ContentPacks") / (CleanMapName + TEXT(".json"));
		if (FPaths::FileExists(ContentPackPath))
		{
			const bool bSceneReady = SetupContentPackScene(TEXT("Data/ContentPacks/") + CleanMapName + TEXT(".json"));
			const bool bSkipInitialAutoSave = bIsAutomatedProbe
				|| FParse::Param(StartupCmd, TEXT("cwliveplaytest_noautosave"));
			if (bSceneReady && !bSkipInitialAutoSave && SaveManager)
			{
				const FString InitReason = CleanMapName.IsEmpty()
					? TEXT("初入关卡")
					: FString::Printf(TEXT("开局·%s"), *CleanMapName);
				TWeakObjectPtr<ACWGameModeBase> WeakSelf(this);
				if (UWorld* InitWorld = GetWorld())
				{
					InitWorld->GetTimerManager().SetTimerForNextTick([WeakSelf, InitReason]()
					{
						if (ACWGameModeBase* Self = WeakSelf.Get(); Self && Self->SaveManager)
						{
							Self->SaveManager->TriggerAutoSave(InitReason);
						}
					});
				}
			}
#if !UE_BUILD_SHIPPING
			if (FParse::Param(FCommandLine::Get(), TEXT("cwsceneprobe")))
			{
				RunScenarioVisualProbe(CleanMapName);
			}
#endif
		}
		else if (MapName.Contains(TEXT("MinimalSandbox")))
		{
			SetupMinimalSandboxScene();
#if !UE_BUILD_SHIPPING
			if (FParse::Param(FCommandLine::Get(), TEXT("cwminimalprobe")))
			{
				RunMinimalVisualProbe();
			}
#endif
		}
		else
		{
			SetupPlayableDemoScene();
#if !UE_BUILD_SHIPPING
			if (FParse::Param(FCommandLine::Get(), TEXT("cwsandboxprobe")))
			{
				RunSandboxVisualProbe();
			}
#endif
		}
		}
	}
}



void ACWGameModeBase::RunHeadlessBenchmark(const FString& Scenario)
{
#if !UE_BUILD_SHIPPING
	if (!BenchmarkRunner)
	{
		BenchmarkRunner = NewObject<UCWBenchmarkRunner>(this, TEXT("CWBenchmarkRunner"));
		BenchmarkRunner->Initialize(this);
	}
	BenchmarkRunner->RunHeadlessBenchmark(Scenario);
#else
	(void)Scenario;
#endif
}


void ACWGameModeBase::SetupPlayableDemoScene()
{
	if (UWorld* W = GetWorld()) { if (auto* Sub = W->GetSubsystem<UCWSceneSetupSubsystem>()) { Sub->SetupTownSandbox(this); } }
}
void ACWGameModeBase::SetupCombatArenaScene()
{
	if (UWorld* W = GetWorld()) { if (auto* Sub = W->GetSubsystem<UCWSceneSetupSubsystem>()) { Sub->SetupCombatArena(this); } }
}
bool ACWGameModeBase::SetupContentPackScene(const FString& PackRelativePath)
{
	if (UWorld* W = GetWorld())
	{
		if (auto* Sub = W->GetSubsystem<UCWSceneSetupSubsystem>()) { return Sub->SetupContentPackScene(this, PackRelativePath); }
	}
	return false;
}
void ACWGameModeBase::RunCombatVisualProbe()
{
#if !UE_BUILD_SHIPPING
	if (UWorld* W = GetWorld()) { if (auto* Sub = W->GetSubsystem<UCWVisualProbeSubsystem>()) { Sub->RunCombatVisualProbe(this); } }
#endif
}
void ACWGameModeBase::RunSandboxVisualProbe()
{
#if !UE_BUILD_SHIPPING
	if (UWorld* W = GetWorld()) { if (auto* Sub = W->GetSubsystem<UCWVisualProbeSubsystem>()) { Sub->RunSandboxVisualProbe(this); } }
#endif
}
void ACWGameModeBase::RunScenarioVisualProbe(const FString& ProbeTag)
{
#if !UE_BUILD_SHIPPING
	if (UWorld* W = GetWorld()) { if (auto* Sub = W->GetSubsystem<UCWVisualProbeSubsystem>()) { Sub->RunScenarioVisualProbe(this, ProbeTag); } }
#else
	(void)ProbeTag;
#endif
}
bool ACWGameModeBase::SetupMinimalSandboxScene()
{
	UWorld* W = GetWorld();
	if (!W)
	{
		return false;
	}

	// 通道一：优先使用编辑器烘焙 / 策划配置的 DataAsset
	UCWSceneDefinitionDataAsset* Definition = UCWProjectSettings::Get()
		? UCWProjectSettings::Get()->ResolveMinimalSandboxDefinition()
		: nullptr;

	// 通道二：资产缺失时回退读取 Content/Data/SceneDefs/*.json（纯命令行 / CI 可复现）
	if (!Definition)
	{
		FString LoadError;
		Definition = UCWSceneDefinitionDataAsset::LoadFromJsonFile(this, TEXT("Data/SceneDefs/MinimalSandbox.json"), LoadError);
		if (!Definition)
		{
			UE_LOG(LogCW, Error, TEXT("[MinimalSandbox] 场景定义加载失败: %s"), *LoadError);
			return false;
		}
	}

	if (UCWSceneSetupSubsystem* Sub = W->GetSubsystem<UCWSceneSetupSubsystem>())
	{
		return Sub->SetupFromDefinition(this, Definition);
	}
	return false;
}
void ACWGameModeBase::RunMinimalVisualProbe()
{
#if !UE_BUILD_SHIPPING
	if (UWorld* W = GetWorld()) { if (auto* Sub = W->GetSubsystem<UCWVisualProbeSubsystem>()) { Sub->RunMinimalVisualProbe(this); } }
#endif
}

bool ACWGameModeBase::EvaluatePreGameLLMKeyGate(bool bHasConfiguredKey, bool bIsAutomatedSession, FString& OutBlockNotice)
{
	OutBlockNotice.Reset();
	if (bHasConfiguredKey || bIsAutomatedSession)
	{
		return true;
	}
	OutBlockNotice = TEXT(
		"未检测到有效的大模型（LLM）API Key，无法进入游戏。\n\n"
		"《TheCovertWeb》以大模型深度结合为核心玩法，不再提供无 LLM 离线游玩通道。\n"
		"请在启动游戏前任选以下一种方式完成配置：\n"
		"1. 复制 Config/aiworld_llm.json.example 为 Config/aiworld_llm.json，填入真实 api_key、endpoint 与 model；\n"
		"2. 或设置系统环境变量 CW_LLM_API_KEY（优先级高于配置文件）。\n\n"
		"配置完成后请重新启动游戏。");
	return false;
}
