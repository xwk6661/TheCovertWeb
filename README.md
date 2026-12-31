# TheCovertWeb

> 本仓库是私有工程，不是开源项目；托管到 GitHub 仅用于让 Gemini 网页版能够访问仓库并协助完成任务，无须按开源项目的标准来规范。

Unreal Engine 5.9 C++ single-player prototype（仓库/项目名、内部 Unreal 工程与 C++ 模块名统一为 **`TheCovertWeb`**）。Use `Run_BlackRiver_Trade.bat` as the primary playable entry point; additional scene launchers, visual probes, and headless benchmarks live under `Scripts/launch/`.

> **启动前 LLM API Key 强要求**：本作以大模型（LLM）深度结合为核心玩法，**已抛弃无 LLM 游玩通道**。启动前必须先配置有效 API Key（复制 `Config/aiworld_llm.json.example` 为本地已忽略的 `Config/aiworld_llm.json` 并填写真实 `api_key`，或设置环境变量 `CW_LLM_API_KEY`）；未配置有效 Key（含未替换占位符）时，`Run_BlackRiver_Trade.bat` 与引擎入口 `ACWGameModeBase::StartPlay()` 均会在游戏开始前弹出说明并阻止进入游戏（仅自动化无头测试与视觉探针豁免）。

## Validate

```powershell
python -m pip install -r Scripts/requirements-test.txt
python Scripts/audit/audit_content_policy.py
python Scripts/audit/validate_content_packs.py
python Scripts/audit/audit_scene_assets.py --strict
python Scripts/audit/eval_live_llm_contracts.py
python -m pytest -c Scripts/pytest.ini -q Tests
```

`Scripts/ci.ps1` and `.github/workflows/validate.yml` run this executable contract suite; pytest and test dependencies are configured under `Scripts/`.

## 自动化测试与探针

- `Tests/test_architecture_contracts.py` 与 `Scripts/audit/audit_scene_assets.py --strict`（11 门）强制守护 C++ 架构红线：`ACWHUD` 零 `friend class` / 零遗留 Overlay、`UCWHUDRootWidget` 纯 WBP + 脏标记 `SyncFromUIManager`、`CWDialogueSessionInternal.h` 头文件洁净、`TheCovertWeb`（Runtime）与 `TheCovertWebDev`（非 Shipping 基准/探针/实机桥）单向物理隔离，以及 `LoadGame` / `ImportDeltaSave` / `HandleWorldEventEmitted` 领域子函数拆分约束。
- `Tests/test_content_contracts.py` 与 `Tests/test_v2_phase1_contracts.py` ~ `test_v2_phase4_contracts.py` 锁定黑河商路 Schema v3 数据契约与 v2 全链路架构红线（12 NPC / 10 道具 / 5 区域 / 4 主线 / 120 银币 / 6 个初始真相开关、三条买卖规则、永恒短文案防过时、双通道物理隔离微树、四抽屉对话与去步骤锁任务收敛）；`Scripts/audit/validate_content_packs.py` 交叉校验说话人、任务物品、`ContainerHasTag`、`WatchedFacts`、`RelatedQuestID`、`TimelessPersona` 与效果道具引用；`Tests/test_source_contracts.py` 锁定运行时零关卡硬编码、零区域物价倍率、`UCWWorldState` 双友元边界及 `DefaultGameplayTags.ini` `+GameplayTagList=` 契约。
- `Scripts/launch/Run_BlackRiver_Benchmark.bat`：无头执行 `blackriver_trade` 八组用例（含半破坏转替代药、统一传播总线单向扩散与主动赠礼、全破坏自动失败与负向扩散，以及反漏洞/隐蔽密件/把柄要挟/敌对过滤 `BR-08`），输出 `Saved/TheCovertWeb/Regression_Summary_BlackRiver.json`；另内置 v2 专项无头回归场景 `phase1_foundation`、`phase2_dialogue_v2`、`phase3_quests_v3`（与 `Scripts/launch/Run_Immersion_Benchmark.bat` 的 Step 1 + WP-05~WP-10 协同验收）。
- `Scripts/launch/Run_BlackRiver_Probe.bat`：抓取 14 机位截图（01–07 场景、08–13 UI、14 贴地战斗校验），写出 `Saved/TheCovertWeb/Probe_BlackRiver_Summary.json`，并按当前内容包动态校验全部 NPC 无缺位、无掉出地面；另支持 `-cwprobejson=<path>` 加载自定义多机位 JSON 进行定向场景审查。
- `Scripts/launch/Run_BlackRiver_LivePlaytest.bat`：以实机桥接模式（`-cwliveplaytest`）启动游戏，配合 `Scripts/playtest/playtest_cli.py` 与 `Scripts/playtest/AGENT_PROMPT.md` 进行真人视角模拟试玩与关键节点自动截图核验。

## 关卡归档

当前可玩与开发主线只保留黑河商路（`L_BlackRiverTrade`）。黑盐修道院（`L_MirehavenAbbey`）及其内容包、旧对话表、专属 GameplayTags、烘焙/启动/探针脚本与 Step 2 / Step 3 基准已归档到 `docs/Z_历史归档/MirehavenAbbey_2026-12-21/`，不再参与主线启动、构建与回归（`Scripts/launch/Run_Immersion_Benchmark.bat` 现在只运行 Step 1 与 WP-05~WP-10）；归档清单与恢复方法见该目录 `README.md`。

## Content 与导入规范（强制）

顶层按「资产性质」统一为 6 个目录（`Scripts/audit/audit_content_policy.py` 强制校验）：

| 顶层目录 | 用途 | 固定二级目录 |
|---|---|---|
| `Gameplay/` | 运行期蓝图 | `Core / Camera / Interaction / Inventory` |
| `Characters/` | 角色美术（模型/骨骼/动画/材质/贴图） | `Mannequins` |
| `Combat/` | 战斗美术 | `Animations / Meshes` |
| `World/` | 场景美术与关卡 | `Environments / Materials / Maps` |
| `UI/` | 界面贴图与 WBP | `BlackRiver / Common / Widgets` |
| `Data/` | 全部数据资产与非资产源 | `AI / Characters / Combat / Input / Interaction / Inventory / Narrative / ContentPacks / SceneDefs / UI` |

- **命名**：资产文件名必须带类别前缀（`BP_ / WBP_ / DA_ / DT_ / MI_ / M_ / T_ / UI_ / SM_ / SKM_ / AM_ / MM_ / ABP_ / BS_ / IA_ / IMC_ / L_` 等）；全库禁止同名资产。
- **非资产源数据**：只允许 `Data/ContentPacks/*.json`、`Data/SceneDefs/*.json`、`Data/Narrative/*.csv`；不得残留导入临时文件或空目录。
- **UI 蓝图优先**：界面一律通过 `WBP_*` 蓝图资产与 C++ 逻辑基类（`BindWidget` / 事件）分离，入口类在 `Config/DefaultGame.ini` 的 `HUDRootWidgetClass` / `DialogueWidgetClass` / `OverheadBarkWidgetClass` / `InventoryScreenClass` 配置为 `WBP_*_C`；新增界面禁止在 C++ 中运行时构造控件树。
- **按需导入**：用到什么导入什么——新增资产必须先有实际引用方（配置 / C++ / 数据表 / 其他资产 / 关卡），禁止一次性整包导入未使用资源或第三方素材；`Scripts/audit/audit_content_policy.py` 在 CI 拦截违规布局与残留。

## 编译与 Live Coding

- 改动 `.h`、`UCLASS / USTRUCT / UENUM / UPROPERTY / UFUNCTION` 或新增反射类型后，**关闭编辑器**执行全量编译（`Scripts/rename_dll_and_build.bat` 或 `Build.bat TheCovertWebEditor Win64 Development <uproject> -WaitMutex -NoHotReload`），再重新打开编辑器。
- Live Coding 只用于纯 `.cpp` 函数体改动。不要用它热重载 UHT 生成的反射代码：新增/改动反射类型会在 `UPackage /Script/TheCovertWeb Reload` 阶段触发空指针崩溃（`EXCEPTION_ACCESS_VIOLATION`，栈顶 `Z_Construct_UPackage__Script_TheCovertWeb`）。
- 热重载崩溃后的恢复：关闭 Crash Reporter；删除 `Binaries/Win64/UnrealEditor-TheCovertWeb.patch_*`；用上面的命令全量编译；启动编辑器。

## Sources

- Behavior and types (Runtime UE 5.9 C++ module): `Source/TheCovertWeb/`
- Non-Shipping dev/benchmark/probe/playtest module (excluded from Shipping): `Source/TheCovertWebDev/`
- Editor-only tooling module: `Source/TheCovertWebEditor/`
- Content and acceptance fixtures: `Content/`, `Tests/`
- Parser and protocol specification: `Scripts/audit/validate_content_packs.py`
- Non-mechanical judgment calls: [AGENTS.md](AGENTS.md)
- Project goals, v2 framework spec (with legacy cleanup & migration plan), and unified backlog: [docs/PROJECT_GOALS.md](docs/PROJECT_GOALS.md), [docs/FRAMEWORK_DESIGN.md](docs/FRAMEWORK_DESIGN.md), [docs/TODO.md](docs/TODO.md)
- Context audit and blind scorecard: [docs/AGENT_CONTEXT_AUDIT.md](docs/AGENT_CONTEXT_AUDIT.md)
