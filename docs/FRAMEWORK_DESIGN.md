# TheCovertWeb 框架架构设计总纲（v2.0 正式规范）

> **文档状态**：已定稿的目标架构规范（v2.0，2026-12-26）。当前仓库 `Source/TheCovertWeb/` 运行的是 **v1 基线实现**（单向因果扩散 + Pipeline A/B + 静态 `DialogueRules`/`InteractionHooks`），本文档定义 v2 核心架构契约、与现有 UE 5.9 C++ 代码/WBP 资产/存读档/契约测试的适配性审计结论，以及旧框架的计划性清理与分阶段迁移路线。
> **配套文档**：玩家视角的北极星校准基准见 [PROJECT_GOALS.md](PROJECT_GOALS.md)；带时间记录与完整思路留档的待办清单见 [TODO.md](TODO.md)。

---

## 1. 架构目标、核心不变量与范围边界

### 1.1 架构定位
TheCovertWeb v2 是面向 **Unreal Engine 5.9（Windows 单机 C++）** 的开放世界因果仿真与受控语义交互框架。实机验证聚焦 **1～2 个高密度、多派系交织的区域切片**，并在数据结构、作用域隔离、事件传播与协议层保留向多区域大世界（FNV 尺度）演进的泛用接口，严禁任何关卡级硬编码。

### 1.2 四项不可违背的架构不变量（Invariants）
1. **编译期单写者权威账本（Single-Writer SSOT）**：`UCWWorldState` 所有可变状态私有封装，严格限定 `friend class` 为 `{"UCWWorldSimulation", "UCWWorldStateSerializer"}`；任何 AI 模块、UI 层或对话会话禁止绕过 `UCWWorldSimulation` 写入状态。
2. **物理上下文隔离（Physical Context Separation）**：禁止在单次 LLM 推理上下文中混装「NPC 私有视角开场白生成」与「玩家未公开秘密/隐蔽道具」。安全边界建于上下文输入拓扑而非仅依赖提示词祈祷。
3. **封闭状态原语与结构化强约束（Symbol Grounding & Schema Enforcement）**：所有可改变世界状态的对话效果必须通过通用动作列表绑定至有限引擎状态原语，并依托传输层 `response_format: json_schema` 动态注入当次合法对象 ID 枚举；AI 严禁在输出或台词中引入未授权资产、未持有物品或引擎无法兑现的未来承诺。
4. **任务收敛判定与引导视图解耦（Convergence-Projection Decoupling）**：任务终局由底层世界状态收敛谓词与通用不可达公理决定，不设步骤门禁锁；表层任务栏为底层状态与锚点化线索的确定性视图投影，确保实体死亡或物品损毁时自动同步生命周期。

### 1.3 本阶段范围边界
为控制复杂度并确保求职作品底座高度稳健，**现阶段保持 NPC 行为底座静态可控**；以下能力明确划入下一阶段（完整设计思路留档于 [TODO.md](TODO.md) §1）：通用延迟约定单（Commitment）、NPC 现场行动指令（调虎离山/跟随/撤离）、NPC 间互相敌对与抓捕、大世界宏观公共新闻板、权力动态交接、极限贴脸 1 秒冷启动专项优化与多人群聊。


### 1.4 工程模块边界与代码架构红线（CI 强制守护）
除上述四项玩法框架不变量外，仓库通过 `Scripts/audit/audit_scene_assets.py --strict`（11 门）与 `Tests/test_architecture_contracts.py` 永久锁定以下工程解耦红线，防止上帝类与开发期探针回流：
1. **三模块物理隔离**：`TheCovertWeb`（纯 Runtime）、`TheCovertWebDev`（非 Shipping 独立模块，在 `.uproject` 与 `*.Target.cs` 中对 Shipping 拒绝编译，承载 Benchmark 套件、`UCWLivePlaytestSubsystem`、`UCWVisualProbeSubsystem` 与 `UCWUIProbeSubsystem`）、`TheCovertWebEditor`（纯编辑器工具）。`TheCovertWeb` 严禁反向 `#include` 或链接 `TheCovertWebDev`，运行期钩子仅通过 `Public/Core/CWDevAutomationHooks.h` 回调注册。
2. **`ACWHUD` 轻量壳约束**：禁止任何 `friend class` 声明，禁止恢复 `Private/Core/HUD/*Overlay`；对话与搜刮/扒窃交互归入 `UCWDialogueInteractionService` / `UCWLootingInteractionService`，模态面板生命周期与罗盘归入 `UCWUIManagerSubsystem`。
3. **`UCWHUDRootWidget` 纯 WBP + 脏标记同步**：彻底禁止程序化控件回退树（`EnsureProgrammaticWidgetTree`）与 20 参数轮询（`RefreshFromHUD`），统一使用 `EnsureDesignerWidgetTree` + `ECWUIDirtyFlags` 驱动的 `SyncFromUIManager`。
4. **头文件洁净与大函数拆分**：`CWDialogueSessionInternal.h` 仅保留前向声明与函数签名（零 `inline` 业务实现，实现全部位于 `.cpp`）；`UCWSaveSerializer::LoadGame`、`UCWWorldStateSerializer::ImportDeltaSave`、`UCWNPCStrategyService::HandleWorldEventEmitted` 保持编排器（≤100 行）+ 单一职责辅助函数的结构。

---

## 2. 总体架构与模块职责

v2 将现有叠床架屋的多套传播、双管线仲裁与阻塞式实时对话收拢为 **4 个正交核心层**：

```mermaid
flowchart TD
    subgraph L1["1. 权威世界账本与统一传播总线"]
        WS["UCWWorldState (单写者 SSOT)<br/>WorldTruth / IsolatedNPCBeliefs / PlayerKnowledge / Containers / Relations"]
        SIM["UCWWorldSimulation (唯一事务写入入口 + 回滚)"]
        PROP["Unified Propagation Bus<br/>视锥目击采集 + 延迟/离场窗口微观传播队列"]
        SIM --> WS
        SIM --> PROP
        PROP --> SIM
    end

    subgraph L2["2. 任务收敛与锚点投影层"]
        QW["UCWQuestWebSubsystem<br/>Scope + 收敛谓词(含ContainerHasTag) + 通用不可达公理"]
        JRN["Anchored Journal Projection<br/>主目标 + 已发生笔记 + 对象锚点活线索(自动✓/✕)"]
        WS --> QW
        WS --> JRN
    end

    subgraph L3["3. 双通道物理隔离微树引擎"]
        DIRTY["Dirty Flag + 玩家状态指纹比对 + 单NPC冷却"]
        CH1["通道 1: 纯 NPC 视角开场白<br/>(仅 NPC 认知 + 玩家明面可见态)"]
        CH2["通道 2: 玩家视角增量微树<br/>(复用开场白 + 相关道具子集1~4 + 玩家认知)"]
        TRANS["UCWLLMTransportClient<br/>json_schema 动态枚举 + HTTP 429/503 退避重试"]
        GATE["Deterministic Verifier (通用安检门)<br/>指纹时序 / ID泄露 / 权限白名单 / 局部坏叶降级"]
        DIRTY --> CH1
        DIRTY --> CH2
        CH1 --> TRANS
        CH2 --> TRANS
        TRANS --> GATE
    end

    subgraph L4["4. 四抽屉对话会话与既有 WBP 视图层"]
        SESS["UCWDialogueSession (MenuStack 路径栈 + 微树游标)<br/>抽屉1常驻 / 抽屉2话题目录 / 抽屉3打听(ask) / 抽屉4拍板(commit+预烘焙挽回)"]
        UI["Dialogue / QuestLog Controller -> 既有 WBP 蓝图(零改.uasset)"]
        GATE --> SESS
        SESS --> SIM
        SESS --> UI
        JRN --> UI
    end

    SIM -.-> DIRTY
    QW -.-> DIRTY
```

---

## 3. 模块一：权威世界账本、玩家认知与统一传播总线

### 3.1 独立玩家认知切片（`PlayerKnowledge`）
- **现有缺陷**：当前代码将玩家认知临时混挂于 `IsolatedNPCBeliefs[FName("Player")]`（见 `CWDialogueSession.cpp:477`、`CWQuestWebSubsystem_PredicatesAndHooks.cpp:209`），且 `CWDialogueSession_Choices.cpp:416` 存在直接以 `HasGlobalFact || IsWorldTruthTrue` 判定玩家知情的上帝视角漏洞。
- **v2 契约**：
  - 在 `UCWWorldState` 私有域内增设独立 `FCWPlayerKnowledgeSlice PlayerKnowledge`（USTRUCT 封装，遵循 UHT 不可嵌套容器约束），记录玩家亲历事件、阅读文档、对话获知情报的条目集合（含 `FactKey`、`Summary`、`SourceType`、`SourceEntityID`、`AnchorEntityIDs`、`State`、`FirstAcquiredSeqID`）。
  - 玩家侧选项生成、线索投影与知情校验严格仅查询 `PlayerKnowledge` 与玩家背包，彻底禁止回退查询 `WorldTruth`。

### 3.2 统一事件目击与时间差微观传播总线
- **架构收敛**：合并现有三套重叠机制——`UCWKnowledgePropagationSubsystem`、`CWNPCStrategyServiceRipple.cpp::ScheduleOrDispatchCausalRipple` 与 `DispatchRumorWithPolicy`——收口为单一传播总线。
- **目击采集**：`FCWWorldEvent` 新增蓝图兼容字段 `TArray<FName> WitnessNPCIDs`（沿用 `UCWSpatialRegistrySubsystem` 空间网格筛选 + 视线/听觉校验），区分三类事件可见度：
  - `PrivateUnwitnessed`（`WitnessNPCIDs` 为空）：绝不自动向任何不在场 NPC 传播；信息流 100% 由玩家在对话中决定坦白、隐瞒或撒谎。
  - `WitnessedMicro`（存在现场目击者）：立即向在场目击者写入亲见级 `DirectWitness` 信念，同时向传播队列登记一条**延迟通报记录（Pending Witness Report）**，含 `WitnessNPCID`、`TargetFaction`、`EventSeqID`、`ReadyWorldTime = Now + PropagationDelaySeconds`（如 30~60s，且玩家离开事件区域时可加速结算）。
  - `PublicDeclared`（显式公开行动，如公开交涉达成、官方通告）：允许向相关区域/阵营直接广播。
- **消除“瞬时通灵”与“灭口时间倒流”**：
  - 在 `ReadyWorldTime` 到期前，若 `WitnessNPCID` 被玩家击杀或制服，该条延迟通报作废，消息真正被截断；
  - 一旦到期（或玩家离区后目击者安全归队）正式提交至目标阵营/关联 NPC 的认知账本，记录即固化为历史事实，后续再击杀目击者**不会**抹除已送达的情报；
  - 玩家撒谎被拆穿时，可精确追溯到已入账的 `SourceActorID` 目击证人，给出可解释台词。

### 3.3 原子状态变更原语与独立判定层
剥离原草案中混层的 `SkillCheck`，严格拆分为 **前置判定/分支算子** 与 **5 类通用世界状态变更原语**（全游戏固定，不随关卡扩张）：

| 类别 | 算子 / 原语 | 语义与硬约束 |
| :--- | :--- | :--- |
| **判定与控制流** | `SkillCheck` / `GuardCheck` | 前置检定（属性 + DC）或客户端 0ms 本地重验断言（持币/持物/实体存活）；决定分支走向，自身不直接写账本。 |
| **状态原语 1** | `TransferItem` | 物品与货币（`Coins`）的原子转移或消耗，支持在单个动作列表中组合 2 条构成双向交换；执行前备份容器，任一步失败全量回滚。 |
| **状态原语 2** | `WriteBelief` | 向指定 `TargetNPC` 或 `PlayerKnowledge` 写入事实条目（附 `Source` 与 `Confidence`）；严禁写入客观 `WorldTruth`。 |
| **状态原语 3** | `ModifyTrust` | 调整个体关系值，单次变动硬钳制在 `[-20, +20]`，禁止纯嘴炮无限刷满关系。 |
| **状态原语 4** | `SetEntityOrGateState` | 泛化替代单一“开关门禁”，涵盖门锁/通道开关、机关/容器状态标志更新，严格校验操作者权限。 |
| **状态原语 5** | `SetHostilityOrBounty` | 触发派系/个体敌对或调整通缉赏金（严格校验阵营 `ProtectedClass` 与 `AssaultBounty` 规则）。 |

---

## 4. 模块二：物理隔离双通道微树与四抽屉对话系统

### 4.1 四抽屉对话管理模型（系统化选项治理）
全游戏对话选项严格归入 4 个正交抽屉，由 `UCWDialogueSession` 维护通用路径栈 `TArray<FName> MenuStack` 驱动（取代原二态枚举 `ECWDialogueMenuLevel`）：

1. **抽屉 1：常驻基础项与常规商店（静态策划配置，零 AI 开销）**
   - 范围：不随短期任务过时的角色背景问答、**固定标价的常规商品买卖（`ItemOrServiceCoinCost`）**、销案兜底与结束对话；
   - 职责边界铁律：**常规零售商品 100% 归抽屉 1 确定性执行，严禁 LLM 微树重复造假商店或擅自编造价格**；玩家从某 NPC/阵营合法购得的常规零售品也不得再回流作为交还给同一方的微树筹码；
   - 门控：受 NPC 当前敌对/通缉状态门控（翻脸或高敌对时自动屏蔽买卖与友好闲聊）；与特定任务绑定的静态锚点沿用 `RelatedQuestID`，任务收敛后自动隐藏。
2. **抽屉 2：话题目录（确定性自动生成，零 AI 开销）**
   - 触发条件：当 NPC 同时关联 ≥2 个活跃任务作用域或并存通缉/主线议题时，根菜单自动生成确定性话题入口（如 `[关于药荒]`、`[关于通缉]`），避免多任务在有限根槽位中互相挤占；选中后入栈展开对应议题微树。
3. **抽屉 3：当场打听项（`kind = "ask"`，AI 微树产出）**
   - 语义：纯信息问询，**强制无技能检定、无银币消耗、`effects` 强制为空 `[]`**（避免假技能徽章），且回答必须基于该 NPC 的真实局势诉求/局部认知/区域态给出**有信息量的实情**，严禁“你想打听什么我都告诉你”类空心套话；
   - 生命周期：单次会话内点击后标记 `bIsVisited = true` 并置灰（标注 `[已问]`），**不销毁当前微树**，允许玩家依次问完同轮所有打听项后再决定拍板；仅揭示实质可行动线索时才写入 `PlayerKnowledge`，杜绝普通寒暄污染任务栏。
4. **抽屉 4：当场拍板项（`kind = "commit"`，AI 微树产出，宁缺毋滥 `0~2` 条）**
   - 语义：**仅在存在真实叙事筹码/矛盾/检定价值时才生成**（交付急需物、揭露秘密、贿赂/施压/说服、非零售特权/门禁交涉），绝不为凑数硬编空气买卖；
   - **显式检定与原子结算回执**：执行技能检定时必须按游戏真实 SPECIAL 标尺（技能 15~45、基础属性 1~10）在标签上展示当前值/DC，并在结果正文与 HUD 通知中明示检定成败与每一项银币/道具/关系/门禁变动；
   - **零等待防快手失败挽回**：微树内至多允许 1 个高风险 `SkillCheck` / 交涉拍板节点在其 `on_fail` 分支下**直接预烘焙 2 个极短挽回子选项**（如妥协 / 亮出另一筹码 / 离开）。无论玩家是否快速点击跳过演出，挽回分支均为 **0ms 响应**，且总深度硬封顶（主节点 + 至多 1 层预烘焙子分支），杜绝无限套娃。

### 4.2 物理隔离双通道生成协议（经实测验证）
基于 2026-12-26 对项目实配 `gemini-3.5-flash-lite` 的真实 API 对照实验（单 Prompt 混装双视角在 3 次测试中 2 次出现隐晦读心穿帮，拆分后开场白 0.84s 且零穿帮、强 Schema 微树 2.06~2.13s 且 100% 字段合规），确定双通道物理隔离架构：

- **通道 1：纯 NPC 视角开场白生成（`Channel_NPCOpening`）**
  - **输入白名单**：NPC 永恒人设/价值观/底线 + **可读的 NPC 局部认知切片（含真值布尔信念语义投影与近期记忆摘要）** + **该 NPC 角色视角的当前局势诉求（`NPCActiveStakes`）与所在区域公开态（`ZoneSituation`）** + 玩家**明面可见状态**（通缉、显眼血迹、公开携带物——剔除玩家刚从己方合法购入的常规零售品）。**物理禁止注入**任何玩家隐蔽道具（`Concealed`）与未公开 `PlayerKnowledge`。
  - **触发时机**：仅在 NPC 自身认知切片或公开世界态变动时标脏刷新；若玩家仅发生无人目击私密行为（如偷窃隐蔽清单），NPC 自身认知未变，**直接复用缓存的干净开场白，不触发通道 1 请求**。
- **通道 2：玩家视角增量微树生成（`Channel_PlayerMicroTree`）**
  - **输入构成**：通道 1 已固化的 `npc_already_said_opening`（只读不可改写）+ NPC 永恒人设/关系/当前局势诉求（`NPCActiveStakes`）/可读局部认知/`ZoneSituation`（消除通道 2 上下文失明）+ **非零售特权与授权门禁边界**（严格剔除常规商店 `ItemOrServiceCoinCost` 零售品与 NPC 私有未授权口袋秘物）+ **相关性过滤后的玩家筹码子集**（仅传玩家银币数 + 与当前 NPC/任务作用域相关的 1～4 件关键物，剔除己方刚售出的常规零售品防回流）+ `PlayerKnowledge` 切片 + **SPECIAL 技能标尺提示**（技能 15~45、属性 1~10）。
  - **强结构化输出与动态白名单枚举（`response_format: json_schema`）**：
    - 传输层在发包前，按本次输入涉及的真实实体动态组装 `json_schema`：将通用动作列表中所有 `item_id` / `target_id` / `anchor_ids` 栏位锁死为**本次合法 ID 的 `enum` 集合**（跨关卡完全通用、零道具特化），在解码层面杜绝 ID 拼写错误、别名幻觉与捏造空气道具（如实测中捕获的无约束模型瞎编“皮水袋/鱼干”现象）；
    - 对面向玩家的中文 `player_text` 硬控长度建议 ≤ 24~26 汉字（适配现有 `WBP_CWDialogueChoice` 40px 固定行高）；
    - 严禁模型生成常规商店买卖、严禁空心套话答复、严禁在台词中承诺任何无法映射至 5 类原子原语的未来好处。

### 4.3 防抖、状态指纹去重、并发控流与存读档持久化
1. **三道防刷屏防线（防原地反复拿放道具触发请求风暴）**：
   - **惰性标脏**：物品入包/丢弃或事实变动瞬间仅对关联 NPC 置 `bDialogueDirty = true`，**绝不立即发 HTTP 请求**；
   - **状态指纹比对（`RelevantStateHash`）**：待玩家关闭背包并进入 NPC 预热触发条件（如进入交互外围半径或视线朝向）时，实时计算当前相关筹码与认知哈希；若与缓存微树生成时的 `SourceStateHash` 一致（例如原地捡起又丢回同一道具 100 次），直接清脏并复用旧缓存，**发出 LLM 请求数为 0**；
   - **单 NPC 冷却锁 + 传输层并发池**：同一 NPC 8~10 秒冷静期；全局并发上限 ≤ 4，按距离与交互意图优先级调度，避免集市多 NPC 同时标脏引发队列拥堵。
2. **传输层健壮性与启动前 Key 强门禁**：
   - **LLM 强准入策略（抛弃无 LLM 游玩通道）**：本作聚焦大模型原生玩法，不再维护或测试无 LLM 离线游玩通道；`Run_BlackRiver_Trade.bat` 启动器与 `ACWGameModeBase::StartPlay()` 引擎入口均执行**启动前强制 LLM API Key 门禁**（校验 `CW_LLM_API_KEY` > `Config/aiworld_llm.json` > `OPENAI_API_KEY` 且拒绝占位符），未配置有效 Key 时直接弹出启动前配置说明并阻止进入游戏（仅自动化无头回归与视觉探针豁免）；
   - **运行期抖动自动恢复**：针对云端 API 偶发 `HTTP 429 / 500 / 502 / 503 / 504`（实测 AI Studio 轻享通道存在明显临时 503 抖动），传输层通过 `FTSTicker` 内置 **2~3 次指数退避静默重试**（支持解析 `Retry-After`），避免单次网络波动打断会话。
3. **客户端 0ms 前置重验与 S/L 持久化**：
   - 每个预生成拍板选项携带客户端可 0ms 本地重验的确定性前置条件（持币 ≥ N、仍持有物品 X、目标存活）；执行前重验失败时置灰并明示原因（不静默吞选项、不盲目整包雪崩）；
   - 当前已编译的活跃微树缓存随存档序列化于独立段 `Payload.DialogueMicroTrees`（不进入 `WorldDelta` 顶层平铺），确保检定前存档读档（S/L）后选项完全一致。

---

## 5. 模块三：任务收敛模型与锚点化任务栏投影

### 5.1 去步骤锁的任务收敛模型
- **取消步骤门禁锁**：移除 `ECWJumpablePolicy::Forbidden` 对终局收敛的阻断以及依赖 `InteractionHooks` 挂在具体步骤上才能触发交付的脆弱耦合（根治如“拿账本后指证钩子随前置步骤完成而消失”类结构性缺陷）。
- **任务帧声明契约**：每个任务仅需声明：
  - `Scope`：`ScopeNPCs`、`ScopeFactions`、`ScopeZones`、`ScopeItemTags`（用于提示词上下文筛选与跨区域事件路由）；
  - `MainObjectiveText`：清晰稳定的主目标一句话；
  - `ResolveConditionGroups`：析取范式（组内 AND、组间 OR），优先采用基于因果标签的泛用谓词（如 `ContainerHasTag` / `EntityReceivedItemTag`），支持 FNV 尺度跨区域获得等价物自然完结；同时区分交付意图/物品品质标签（如 `Contaminated` / `Fake`），防止误交劣质/伪造物品草率截胡；
  - `FailConditionGroups` + **引擎通用不可达公理**：除显式失败条件外，引擎内置通用不可达检查（如唯一指定受益人死亡、满足必需标签的存活物品全图归零且无再生源），避免策划逐任务漏配；
  - `HardInvariants`：不可违背的物理/逻辑红线；
  - `OnConvergeWorldFacts`：任务收敛后自动沉淀的标准世界级事实，供后续或远方其他任务自然承接。

### 5.2 锚点化实时任务栏投影（兼顾表达自由度与 100% 生命周期准确）
彻底禁止 AI 写入无锚点的自由文本待办。任务栏严格投影自三类受控对象：

1. **主目标（1 条）**：直接读取任务 `MainObjectiveText`，随任务收敛自动标记完成/失败。
2. **已发生笔记（History Notes）**：仅记录**首次**取得关键物品、关键情报或不可逆重大事件（烧毁、身亡、达成交易）。同一物品反复拿放仅刷新既有条目的持握状态，绝不新增重复条目。
3. **活线索 / 待查方向（Anchored Leads）**：
   - **文案自由度归 AI**：允许微树节点附带 1 句自然简体中文 `journal_summary`（支持记录玩家任何未预料操作），但**强制标注来源**（`[亲见]` vs `[听XX说]`，避免 NPC 撒谎误导被玩家误判为任务栏 Bug）；
   - **生命周期归引擎**：该条目在 `json_schema` 中强制绑定 1~2 个当次合法的 `anchor_ids`（真实 NPC ID 或 Item ID）及预期存续/获取语义；引擎通过 `EntityToQuestIndex` 反向索引监听事件，一旦锚点人物身亡、锚点物品被毁或进入玩家背包，**确定性自动将该活线索打勾（`✓`）或划叉（`✕`）**，无需二次询问 AI，彻底消灭僵尸条目。

---

## 6. 模块四：策划双轨配置规范（Schema v3）与通用安检门

### 6.1 策划双轨配置与“短文案去腐化”铁律
当前 `Content/Data/ContentPacks/BlackRiverTrade.json`（205,499 B）中超过 **50%** 体积属于旧框架手工包袱（`DialogueRules` 18.8%、`KeyAnchors` 9.1%、`Objectives/Hooks/Predicates/BeliefUpdates` 11.6%、`HTNMethods/AllowedVerbs/Targets` 7.4%、`InteractionRules` 3.1%）。Schema v3 严格实行双轨精简：

- **程序硬字段（Deterministic Hard Fields）**：角色坐标/派系/`ProtectedClass`/初始随身容器/授权资产与服务价格、物品因果标签（`CausalProperties`含 `Concealed`/`Currency`/`FeverCure` 等）、机关门锁归属、任务 `Scope` 与收敛谓词组。
- **AI 永恒短文案（Timeless Semantic Prose）**：仅允许填写**不会随短期局势过时的内容**——角色性格口吻、核心价值观与长期诉求、硬底线文字描述、人物基础关系定位（`RelationNotes`）。
- **严禁写入动态局势文本**：诸如“船主正捂盘扣着药”“药仓目前被封”等易腐化现状**严禁**写死在静态简介中，全部由运行期权威账本（`WorldTruth` / `IsolatedNPCBeliefs` / `ZoneStates`）动态投影拼装进 Prompt，根治新旧信息打架导致 AI 精神分裂。

### 6.2 通用安检门（Deterministic Verifier）
所有微树回包在挂载至 NPC 缓存前须串行通过 4 关确定性校验：
1. **时序与指纹校验**：核对 `SnapshotEpoch` 与 `RelevantStateHash`，若异步期间关键实体身亡或相关状态漂移，整包丢弃；
2. **文本洁净度与视角校验**：扫描内部英文标识符（`NPC_`/`Item_`/`Fact.` 等）与协议残留符号；校验通道 1 未包含任何非公开实体名；
3. **原语合法性、经济方向与语义洁净校验**：逐条核验通用动作列表中的 `op`、目标 ID 在本次动态白名单内、NPC 确有对应非零售特权或门锁权限、`ModifyTrust` 归一目标且钳制在 `[-20, 20]` 内、唯一非消耗道具防重复赠予；**强制执行经济与交互铁律**：① `ask` 强制清零技能检定/费用/原语；② `commit` 严禁空原语列表；③ `RequiredMinCoins > 0` 必须伴随等额以上的 `Player->NPC` 扣币原语；④ 严禁微树售卖抽屉 1 常规商店品、严禁买后原样回流交还、严禁声称买物却无物品交付（空气买货）、严禁玩家未交物时 NPC 反向给玩家打钱；⑤ 拦截空心元答复与流水账式垃圾日记；
4. **局部坏叶降级与保底兜底**：单条选项原语校验失败时，仅剥离/降级该坏节点（若为主交互核心项缺失，保留抽屉 1 静态兜底交物/交易入口可操作），其余合法节点照常上线；整包异常时无缝退回抽屉 1 与 `UCWTextAssembler` 保底回复。

---

## 7. 现有 UE 5.9 C++ 代码适配性审计与硬性兼容红线

基于 2026-12-26 对 `Source/TheCovertWeb/`、二进制 `WBP_*.uasset` 与 `Tests/` 的全量实测核查，整理以下精确适配结论与工程防线：

### 7.1 现有模块处置矩阵

| 现有模块 / 文件 | 处置策略 | 精确适配与改造说明 |
| :--- | :--- | :--- |
| `UCWWorldState` / `UCWWorldSimulation` / `UCWWorldStateSerializer` (`Simulation/`) | **保留底座 + 扩展** | 严守 `friend class` 仅含 `UCWWorldSimulation` 与 `UCWWorldStateSerializer`（受 `test_source_contracts.py` 强锁）；新增 `PlayerKnowledge` 与延迟目击队列 USTRUCT；将原混挂在 `IsolatedNPCBeliefs["Player"]` 的逻辑统一迁入 `PlayerKnowledge`。 |
| `UCWLLMTransportClient` / `UCWHttpSemanticProvider` (`Dialogue/`) | **改造升级** | 现有传输层 `ActiveRequests` 取消与生命周期安全可完整复用；**须新增**：① `FCWLLMCompletionOptions` 支持 `response_format: json_schema`；② 基于 `FTSTicker` 的 HTTP 429/500/502/503/504 指数退避重试与 `PendingRetryHandles` 析构清理；③ 统一并发池与优先级队列。 |
| `UCWKnowledgePropagationSubsystem` + `CWNPCStrategyServiceRipple.cpp` + `DispatchRumorWithPolicy` | **合并收口** | 三套重叠传播合并为唯一权威传播总线：保留空间网格 + 视锥目击（`CanSeeLocation`）与派系归因，替换为带延迟/离场窗口的微观传播队列，废弃 `ScheduleOrDispatchCausalRipple` 的受众抢名额与多路覆盖补丁。 |
| `UCWNPCStrategyService` (`Core`/`Pipeline`/`Snapshot`) + `UCWNPCCognitiveComponent` | **重构升级** | 复用零 `WorldTruth` 快照构建、Epoch+SeqID 校验、熔断器与软预算机制；将 `PrebakeDialogueForNPC` 与组件上零散的 `CachedGreetingBrief`/`CachedDynamicOptions`/`CachedVisibleItem*` 升级为双通道物理隔离微树生成器 + 结构化微树缓存 + `RelevantStateHash` 防抖。 |
| `UCWDialogueSession*` + `CWDialogueController` + `CWDialogueHandoffHelper.h` | **改造升级** | 将 `ECWDialogueMenuLevel` 升级为路径栈 `MenuStack` 以承载四抽屉与预烘焙挽回子分支；删除阻塞式 `RequestLiveDialogueResponse`/`AIDyn_*` 及硬编码 `Dyn_ClaimCandidate`/`Truth.ItemPlanted.*` 扫描（保留底层潜行物理 `PlantItem` 接口）；保留 `CWDialogueHandoffHelper.h` 的脱敏、通缉、隐蔽物判断并去除对 `InteractionHooks` 的强依赖。 |
| `UCWQuestWebSubsystem` + `CWQuestLogController` | **改造升级** | 原生已实现 `ECWPredicateOp::ContainerHasTag` 与 `EntityToQuestIndex` 反向索引，直接承接标签收敛与锚点活线索自动打勾/划叉；移除 `JumpablePolicy::Forbidden` 步骤锁与 `PendingEscalations` 仲裁升级队列。 |
| `UCWNPCMemoryComponent` / `UCWNPCPlannerComponent` / `UCWTextAssembler` / 战斗与潜行子系统 | **保留复用** | 三层记忆与纯确定性 HTN 规划器零 LLM 耦合完整保留；`UCWTextAssembler` 保留作为离线/熔断/0ms 确定性兜底台词库。 |
| `UCWQuestArbiterService` + `CWActionValidatorQuest.cpp` | **计划性退役删除** | 取消 Pipeline A 动态任务补丁分支；退役时同步解绑 `CWGameModeBase`、`CWSaveSerializer`、`CWSceneSetupSubsystem`、`CWCausalTelemetryController`、`CWNPCStrategyService` 的引用。 |

### 7.2 必须规避的 5 条真实工程兼容红线
1. **存读档三连坑防线**：
   - `CWWorldStateSerializer::ImportDeltaSave` 缺键时不清空旧内存值 → 新增 `PlayerKnowledge`、延迟目击队列与微树缓存解析前**必须显式 `Reset()`**，防读取旧 v2 存档残留脏数据；
   - `CWSaveSerializer.cpp:369` 会将 `WorldDelta` 顶层字段双份平铺到根节点 → 微树缓存须独立写入 `Payload.DialogueMicroTrees`，严禁直塞 `WorldDelta` 导致双倍存档膨胀；
   - `CWSaveSerializer.cpp:667` 在 `ImportDeltaSave` 之后才执行 `CogComp->ResetRuntimeStateForLoad()` → 读档回灌微树缓存**必须排在 `ResetRuntimeStateForLoad()` 之后**。
2. **WBP 蓝图零改动 `.uasset` 适配约束（已实测二进制资产结构）**：
   - **`WBP_CWDialoguePanel.uasset` & `WBP_CWDialogueChoice.uasset`**：已具备 6 个纵向槽位（`ChoiceSlot0..5`）、`bIsVisited` 置灰、`TagPill` 徽章、`AccentBar` 彩条与 `bIsSubmenuNavigation` 静默切层，**可零改 `.uasset` 实现四抽屉与微树**。限制点：① 无横向 Tab 栏，四抽屉以「话题目录入栈 + `TagPill` 分组」呈现；② 选项行固定 `HeightOverride = 40.0px`，`json_schema` 须控选项长度 ≤24~26 汉字；③ 须在 `CWCharacter_Input.cpp` 补齐数字键 `5/6` 绑定并将 `ESC` 由直跳 Root 改为逐级 `PopMenuLevel()`。
   - **`WBP_CWQuestLog.uasset`**：每张任务卡固定 4 个 `Obj0..3` `UTextBlock` 槽位（且 pytest 禁代码动态 `ConstructWidget`），无独立行图标/原生删除线。零改 `.uasset` 方案：在 `CollectCardWidgets()` 运行时对 `Epoch` 开启 `SetAutoWrapText(true)` 显示主目标；`Obj0..Obj3` 按「活线索 `•` / 已达成 `✓` / 已失效 `✕` / 已发生笔记」4 组同色归并换行显示（后期如需每条独立着色 >4 行，再于本地运行 `Scripts/ui/generate_quest_log_wbp.py` 扩容）。
3. **UHT 反射与蓝图安全**：改动任何 `.h` 中反射结构（`FCWWorldEvent`、ViewModel、`UCWWorldState`、`UCWNPCCognitiveComponent`）**严禁使用 Live Coding**，必须关闭编辑器全量冷编译；对绑定 WBP 的 ViewModel 只允许追加字段，禁止重命名或删除既有 `BindWidget` 属性与枚举序数。
4. **GameplayTags 注册契约**：新增运行时事件/状态 Tag 必须同步写入 `Config/DefaultGameplayTags.ini` 的 `+GameplayTagList=(Tag="...")`，否则运行时静默退化为空 Tag 并被源码测试拦截。
5. **契约测试与基准协同演进**：`Tests/test_source_contracts.py`、`test_content_contracts.py`、`test_llm_protocol_contracts.py`、`test_protocol_regressions.py` 及 `CWBenchmarkBlackRiverSuite` / `wp05` / `wp06` / `wp08` / `wp09` 强锁定了旧框架字面量符号与行为，须严格按第 8 节分阶段切换，杜绝半途删类导致编不过或 CI 红灯。

---

## 8. 旧框架计划性清理与分阶段迁移路线

采用 **“先建新底座 → 并行切换内容包与基准 → 最后统一退役旧代码与旧测试”** 的渐进切换策略，保证每个阶段结束后本地 UE 5.9 编译与 CI 门禁全绿：

| 阶段 | 核心交付 | 同步清理与测试演进 | 验收门禁 |
| :--- | :--- | :--- | :--- |
| **Phase 0：文档基线与历史残留清理（已完成）** | 落盘 `docs/PROJECT_GOALS.md`、`docs/FRAMEWORK_DESIGN.md`、`docs/TODO.md`；同步 `INTERVIEW_GUIDE.md` 滞后数字并标注其为 v1 基线；归档 `docs/C_工具脚本/` 0 引用旧 POC 脚本、删除已合入的 `Patches/` 残留补丁。 | 更新 `Tests/test_repository_policy.py` 活跃文档白名单；修正 `GEMINI.md` 过时口径；不动受 SHA256 保护的 41 份归档文件。 | `Scripts/ci.ps1` 与全量 `pytest` 100% 通过。 |
| **Phase 1：传输层与权威账本底座升级（已完成）** | ① `CWLLMTransportClient` 增加 `json_schema` 支持与 `FTSTicker` 429/503 退避重试 + 并发池；② `UCWWorldState` 新增 `PlayerKnowledge`、`FCWWorldEvent::WitnessNPCIDs` 与延迟目击传播队列；③ 修正 `ImportDeltaSave` 缺键 `Reset()` 并预留 `Payload.DialogueMicroTrees`。 | 保持 `UCWWorldState` 双友元红线；新增 `phase1_foundation` 与 `Tests/test_v2_phase1_contracts.py`。 | UE 5.9 冷编译通过 + `phase1_foundation` / `blackriver_trade` / `tes_features` 回归零破损（已通过）。 |
| **Phase 2：双通道微树引擎与四抽屉对话切换（已完成）** | ① 落地通道 1（纯 NPC 开场白）与通道 2（动态 `json_schema` 枚举增量微树 + 失败挽回预烘焙 + `RelevantStateHash` 防抖）；② `UCWDialogueSession` 切至 `MenuStack` 四抽屉与 0ms 前置断言；③ `CWCharacter_Input.cpp` 补数字键 5/6 与逐级 `ESC`；④ 接入 `Payload.DialogueMicroTrees` 存读档回灌。 | **退役删除**阻塞式 `RequestLiveDialogueResponse`/`AIDyn_*` 及硬编码 `Dyn_ClaimCandidate`/`Truth.ItemPlanted.*` 对话扫描；收口 `DispatchRumorWithPolicy` 与时间差目击队列至 `UCWKnowledgePropagationSubsystem`；更新 `eval_live_llm_contracts.py` 与 `Tests/test_v2_phase2_contracts.py`。 | `phase2_dialogue_v2` 4/4 + 双通道防读心 0 穿帮 + 0ms 挽回 + S/L 微树一致性全部通过。 |
| **Phase 3：任务收敛、锚点任务栏与内容包 Schema v3 迁移（已完成）** | ① `UCWQuestWebSubsystem` 移除 `JumpablePolicy::Forbidden` 步骤锁并启用通用不可达公理与 `OnConvergeWorldFacts`；② 落地锚点化任务栏投影（`WBP_CWQuestLog` 零改资产 4 槽归并 + 自动换行）；③ `BlackRiverTrade.json` 升级至 Schema v3（含 `TimelessPersona`、`MainObjectiveText`、`ContainerHasTag(FeverCure)`、`FailConditionGroups` 与清理脏键）。 | 升级 `Scripts/audit/validate_content_packs.py` 支持 Schema v2/v3、防过时短文案与因果标签检查；新增 `phase3_quests_v3` 与 `Tests/test_v2_phase3_contracts.py`。 | `phase3_quests_v3` 4/4 + `blackriver_trade` 8/8 + `wp07_htn` + `wp10_i18n` 全通。 |
| **Phase 4：旧框架彻底退场与文档收口（已完成）** | 彻底删除 `UCWQuestArbiterService`、`CWActionValidatorQuest.cpp`、`CWNPCStrategyServiceRipple.cpp` 遗留代码及旧 `PendingEscalations` 通道；收口统一里程碑传播总线至 `CWKnowledgePropagationSubsystem_Milestones.cpp`；同步清理 `NPCVisualProfileRegistry` 占位槽与 `CWVisualProbeSubsystem.cpp` 弃用 `InputKey`。 | 重写 `CWBenchmarkQuestWebSuite.cpp`（`wp05`）、`wp08`/`wp09` 对齐 v2 架构；清理 `Tests/test_source_contracts.py` 与 `test_llm_protocol_contracts.py` 旧类锁并新增 `Tests/test_v2_phase4_contracts.py`；同步刷新 `README.md`、`INTERVIEW_GUIDE.md`、`docs/TODO.md` 与 `docs/BLACKBOX_SIM_TEST_GUIDE.md`。 | 全量 UE 5.9 冷编译、`Scripts/ci.ps1`、无头回归与 14 机位探针全绿。 |
