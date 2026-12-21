# 黑盐修道院（MirehavenAbbey）关卡归档

- 归档日期：2026-12-21
- 归档前主线提交：`6e5e69d`（`master`）
- 归档原因：当前可玩与开发主线只保留 **黑河商路（BlackRiverTrade）**；黑盐修道院关卡冻结，不再参与主线启动、构建与回归测试。

本目录按**原仓库相对路径**保存了修道院关卡本体、相关配置与专属脚本/基准源码。归档文件仍留在 Git 仓库中（仅移动到 `docs/Z_历史归档/` 下），需要时可原样恢复。

## 一、已移出主线的内容（文件）

| 原路径 | 说明 |
|---|---|
| `Content/World/Maps/L_MirehavenAbbey.umap` | 修道院关卡地图 |
| `Content/World/Materials/Instances/Abbey/MI_Abbey_*.uasset`（11 个） | 修道院专属材质实例（仅修道院内容包/烘焙脚本引用） |
| `Content/Data/ContentPacks/MirehavenAbbey.json` | 修道院内容包（NPC、任务、对话规则、存档地标等全部配置） |
| `Content/Data/Narrative/CWDialogueRuleDB.csv` | 修道院对话规则表（运行时缺失会自动跳过） |
| `Content/Data/Narrative/DT_Dialogue_L1_Hero.csv` | 修道院 L1 高光台词表 |
| `Content/Data/Narrative/DT_EntityDisplayNames.csv` | 修道院实体显示名表（仅修道院 NPC/道具/区域） |
| `Scripts/launch/Run_Mirehaven_Abbey.bat` | 修道院独立启动脚本 |
| `Scripts/launch/Run_Mirehaven_Probe.bat` | 修道院视觉探针脚本 |
| `Scripts/bake/bake_mirehaven_abbey.py` | 修道院关卡烘焙脚本 |
| `Scripts/audit/lint_mirehaven_dialogue.py` | 修道院三表与台词 Linter |
| `Scripts/audit/probe_cognitive_planner.py` | 修道院 20 场景离线认知规划探针 |
| `Scripts/assets/generate_topic_variants.py` | 修道院话题卡扩写脚本（其目标 `Mirehaven_Topics.csv` 早已不存在） |
| `docs/C_工具脚本/check_slot_enums.py` | Step 2 五槽/七槽文档符号检查器（枚举含 `Q3_EscapeAbbey`） |
| `Source/TheCovertWeb/Private/Core/Benchmark/CWBenchmarkMirehavenSuite.cpp/.h` | Step 2 修道院专项基准套件（TC-01~TC-15） |
| `Source/TheCovertWeb/Private/Core/Benchmark/CWBenchmarkStep2Dispatcher.h` | `step2_mirehaven` 场景分发器 |
| `Source/TheCovertWeb/Private/Core/Benchmark/CWBenchmarkCognitiveSuite.cpp/.h` | `step3_cognitive` 基准套件（Suites A/B/C 装配修道院 NPC 与规则表） |

## 二、从主线配置/代码中撤下的修道院条目

1. **GameplayTags**：`Config/DefaultGameplayTags.ini` 与 `Config/Tags/GameplayTags.ini` 各删除 20 条修道院专属标签（10 条 `Act.Mirehaven.*`、`Fact.Abbot.Arrested`、`Fact.Milestone.MirehavenEscaped`、`Truth.CipherBox.Destroyed`、`Truth.Corpse.Examined`、`Truth.Culprit`、`Truth.DecoyTimer.NPC_CaravanMasterDorn`、`Truth.GateUnlocked.Gate_StudyDoor`、`Truth.Ledger.Destroyed`、`Truth.MessengerCause`、`Truth.Vael.InCellar`）。被删原始行完整保存于：
   - `Config/DefaultGameplayTags.ini.removed-mirehaven-lines.txt`
   - `Config/Tags_GameplayTags.ini.removed-mirehaven-lines.txt`
   - 注：`Truth.Vent.Unlocked`、`Truth.Player.Exonerated` 等仍被通用运行时代码按名引用，**保留未删**；`Faction.Guard` 等城镇叠加包也在用，保留。
2. **基准场景**：`UCWBenchmarkRunner` 移除 `step2_mirehaven` 与 `step3_cognitive` 两个场景分支；`Scripts/launch/Run_Immersion_Benchmark.bat` 从 9 个场景改为 7 个（Step 1 + WP-05~WP-10）。
3. **WP-10**：`CWBenchmarkI18nSuite` 移除原 Part B（修道院内容包切换/地标解析），保留 BlackRiverTrade 与 TownSandbox 两部分。
4. **WP-05**：`CWBenchmarkQuestWebSuite` 的 Part C（NEG-1~NEG-7）原先切换到修道院内容包并依赖 `Q3_EscapeAbbey`、`NPC_InquisitorVael`、`NPC_ApothecaryNera` 等修道院数据；现改用黑河商路内容包（`Q4_Obj_LeaveOrStabilize` Forbidden 节点、`Q1_TradeDispute`、`NPC_ClerkHale`、`NPC_HerbalistSera`、`NPC_ApprenticeLina`），断言含义不变。
5. **测试**：`Tests/test_content_contracts.py` 的活跃内容包列表与循环移除 `MirehavenAbbey.json`；`Tests/test_source_contracts.py` 移除对已归档 `CWBenchmarkMirehavenSuite.cpp` 的断言。
6. **启动提示**：`Scripts/launch/Run_Playable_Demo.bat` 移除“Step 2 修道院请用 Run_Mirehaven_Abbey.bat”提示。

## 三、说明与未改动项

- `Source/TheCovertWeb/Private/Dialogue/CWTextAssembler.cpp` 仍保留 `Data/Narrative/CWDialogueRuleDB.csv` 的读取路径（文件缺失时 `FPaths::FileExists` 判断会安全跳过，不影响黑河商路对话）；`Tests/test_source_contracts.py` 也仍锁定该路径字符串。
- `Content/World/Maps/` 下 `L_BlackRiverTrade.umap`、`L_Town.umap`、`L_CombatArena.umap`、`L_MinimalSandbox.umap` 与其余活跃内容均未改动；`Content/Data/SceneDefs/MinimalSandbox.json`、`Content/Data/ContentPacks/TownSandbox.json`、`Content/Data/Narrative/DT_Dialogue_L2_Micro.csv` 保留。
- `Config/DefaultEngine.ini` 的默认地图本来就是 `L_BlackRiverTrade`，未受影响。
- 本目录下的 `Config/` 为被删配置行快照，其余目录为原文件移动后的归档副本（保留原相对路径）。

## 四、恢复方法

- 整体恢复：`git checkout 6e5e69d -- <上表原路径>`（或把本目录对应文件复制回原路径），并执行 `git checkout 6e5e69d -- Config Source Scripts Tests README.md` 还原当次对主线代码/配置的改动，再删除本归档目录。
- 仅恢复标签行：把 `Config/*.removed-mirehaven-lines.txt` 的内容分别追加回两个 GameplayTags 配置文件对应位置（或直接 `git checkout 6e5e69d -- Config/DefaultGameplayTags.ini Config/Tags/GameplayTags.ini`）。
- 恢复后请按 `README.md` 重新编译 UE 工程并运行 `Scripts/ci.ps1` 与相关无头基准。

## 五、归档后验证（2026-12-21）

- `Scripts/ci.ps1`：全部通过（`123 passed`；`audit_content_policy`、`validate_content_packs`、`audit_scene_assets --strict` 均 PASS）。
- UE 5.9 Editor 全量编译：Succeeded。
- 无头基准：`blackriver_trade` 6/6 ALL_PASS；`wp10_i18n` PASS；`wp05_questweb` PASS（Part C 改用黑河商路数据后，NEG-7 的预算上限断言改为按当前场景动态计算，避免写死旧的 4 NPC `/24` 口径）。