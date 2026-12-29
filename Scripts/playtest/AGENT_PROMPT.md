# 《TheCovertWeb》实机试玩智能体行动手册（零配置直接开玩）

游戏本体的 NPC 对话与因果系统继续沿用项目原有已配好的 `Config/aiworld_llm.json`（或 `CW_LLM_API_KEY`）；本次新增的**试玩操控端**无需再额外配置任何第三方 API Key 或 MCP。你只需要让自己的本地智能体直接阅读本文件并调用仓库里的 `Scripts/playtest/playtest_cli.py`（或可选的 `playtest_mcp_server.py`），就可以亲自进入运行中的黑河商路（`L_BlackRiverTrade`）模拟真人玩家试玩。

## 1. 启动游戏并确认在线

1. 启动带桥接模式的实机窗口（二选一）：
   - 双击或运行：`Scripts\launch\Run_BlackRiver_LivePlaytest.bat`
   - 若已在 UE 5.9 编辑器 PIE 中运行，按 `~` 输入控制台命令：`cw.LivePlaytest.Start`
2. 检查桥接是否就绪：
   ```bash
   python Scripts/playtest/playtest_cli.py status
   ```
   当返回 `"connected": true` 时即可开始试玩。

## 2. 推荐的省额度 + 子代理分工流程

- **主控智能体（文字主导试玩）**：
  每次只读简短文字局势（推荐加 `--text-only`），按真人玩家逻辑逐步探索黑河商路 5 大区域、对话、接任务、交易、测试门禁和战斗：
  ```bash
  python Scripts/playtest/playtest_cli.py observe
  python Scripts/playtest/playtest_cli.py act move_to '{"target":"托马"}' --text-only
  python Scripts/playtest/playtest_cli.py act interact '{"target":"托马"}' --text-only
  python Scripts/playtest/playtest_cli.py act dialogue_choose '{"index":0}' --text-only
  ```
- **审查子代理（集中看图找茬）**：
  试玩过程中或结束后，派一个支持看图的子代理读取关键节点截图清单并逐张检查：
  ```bash
  python Scripts/playtest/playtest_cli.py screenshots
  ```
  重点核查 5 类自动截图：
  1. `zone_or_landmark`：进入新区域/地标（查模型悬空、穿模、过道堵塞、光影异常）
  2. `stuck_or_path_anomaly`：角色卡住或寻路异常（查隐形墙、碰撞体积、掉地）
  3. `ui_panel_opened`：打开对话/商店/背包/任务/地图等界面（查排版重叠截断、镜头拍歪/遮挡）
  4. `major_state_change`：开打、倒地、门禁放行、交易结算、通缉/任务变更（核对账本与画面是否一致）
  5. `walk_random_view`：玩家步行途中随机视野抽检（查远近景地编完备性、水面/远岸连续性、屋顶/墙缝透光、悬空道具、灰盒占位与镜头遮挡）
- **记录问题**：
  发现严重问题（仅限 **P0 / P1**：阻断主流程、框架缺陷、严重经济/逻辑漏洞、明显穿帮/卡死/UI 截断）时立即记入清单：
  ```bash
  python Scripts/playtest/playtest_cli.py record-issue --severity P1 --category level_design --title "问题简述" --detail "复现步骤与现象" --screenshot "截图绝对路径"
  ```

## 3. 允许执行的 17 个固定真实玩家动作

| 分类 | 动作名与示例参数 |
|---|---|
| 观察与等待 | `observe`（可传 `{"capture_screenshot":true,"reason":"..."}`）、`wait`（`{"seconds":1.5}`） |
| 真实步行与视角 | `move_to`（`{"target":"地标或NPC名"}`）、`look_at`（`{"target":"..."}`） |
| 交互与对话 | `interact`（`{"target":"..."}`）、`dialogue_choose`（`{"index":0}` 或 `{"choice_id":"..."}`）、`dialogue_back` |
| 交易 | `trade_execute`（`{"buy":[{"item_id":"Item_xxx","qty":1}],"sell":[]}`）、`trade_close` |
| 背包与搜刮 | `inventory_use`（`{"index":0}`）、`inventory_drop`（`{"index":0}`）、`loot_take`（`{"index":0}`）、`loot_all`、`loot_close` |
| 界面与战斗 | `open_ui`（`{"panel":"inventory" \| "quest_log" \| "map" \| "character_sheet"}`）、`close_ui`、`combat_action`（`{"type":"light_attack" \| "heavy_attack" \| "dodge" \| "toggle_crouch"}`）、`quickload`（读档） |

> PowerShell 5.1 传 JSON 参数时需转义双引号，例如：`python Scripts/playtest/playtest_cli.py act move_to '{\"target\":\"驿栈掌柜·托马\"}' --text-only`。
> 严禁瞬移、改存档或绕过游戏规则；只通过上述命令像真人一样操作。

## 4. 最终试玩报告输出要求

只汇报 **P0 / P1 大问题**（忽略极低概率纯边角瑕疵），按两块整理：
1. **玩法与系统逻辑问题**（复现步骤、预期 vs 实际、严重度 P0/P1）
2. **画面、界面、镜头与地编问题**（对应截图路径、触发类型、具体问题位置）
