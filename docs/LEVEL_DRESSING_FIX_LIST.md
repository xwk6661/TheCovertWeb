# 关卡布置与地编修复清单（第 7 轮实机试玩收录 · 地编项已落盘复验）

> **状态更新（2026-12-30）**：以下 **P0 #1、P1 #2–#5 及 P2 #6** 全部地编、碰撞、门体与视觉项已通过 `fb57e9d`、`b37e9f8`（[bake_blackriver_trade.py](../Scripts/bake/bake_blackriver_trade.py)、[BlackRiverTrade.json](../Content/Data/ContentPacks/BlackRiverTrade.json)、[CWInteractableActor.cpp](../Source/TheCovertWeb/Private/Interaction/CWInteractableActor.cpp) 与 14 件新模块化低模资产）同步落地至 `L_BlackRiverTrade.umap`，并经三项 UE 几何体检（`npc_clearance_violations=0`、`roof_slope_sign_violations=0`、`coplanar_pairs=0`）、20 机位终检探针及 `LivePlaytest` 实机子代理全线步行核验 **6/6 PASS（0 次 `stuck_or_path_anomaly`）**。
>
> 当前仅 **P2 #7–#9**（角色外观、动作蓝图、掉落物网格、大地图底图）仍为后续角色/UI 阶段待办项。

---

## 一、P0 阻塞级：寻路卡死与碰撞布局

### 1. [已修复] 黑河商队营地货棚 / 账台 / 货箱夹角必现悬空卡死（4/5 玩家复现）
- **现象**：
  - 前往 `货栈账台`（`Desk_CheckLedger`）或 `渡口货栈管事·罗尔夫`（`NPC_SmugglerRolf`）时，角色直线冲入木棚横梁、`封扣货箱`（`Chest_SmugglerCrate`）与 `货栈账台` 夹角，Z 轴从 `103.7` 抬升至 `157.0` 呈坠落悬空姿态并完全卡死，无法抵达 `罗尔夫`（玩家 1 `seq 40/49`、玩家 2 `seq 40/49`、玩家 3 `seq 69`、玩家 5 `seq 34/44/45/52/60/69`）。
  - 交互提示 `翻找【货栈账台】` 会直接穿透前方的 `封扣货箱` 浮出。
- **涉及坐标（源自 `BlackRiverTrade.json`，已更新）**：
  - `NPC_MerchantOrin`：`[2120, 320, 96]`
  - `Chest_SmugglerCrate`：原 `[2240, 460, 0]` → **已外移至 `[2320, 560, 0]`**（与奥林净宽 >210 cm）
  - `Desk_CheckLedger`：`[2360, 200, 0]`（已换装 `SM_Desk_CheckLedger` 并隐藏原白盒箱体）
  - `NPC_SmugglerRolf`：`[2260, 40, 96]`
  - `NPC_CaravanGuard`：`[1980, 470, 96]`
- **已实装修复与复验（`fb57e9d` + `b37e9f8`）**：
  1. `CWInteractableActor.cpp` 构造期统一设置 `MeshComponent->CanCharacterStepUpOn = ECB_No`，框架级禁止角色踩踏/爬上任何交互箱体与台面；
  2. `CheckDesk_Post_0..3` 外扩至 `(1995/2460, -15/405)` 清出 >220 cm 无柱过道，`Chest_SmugglerCrate` 外移至 `[2320, 560, 0]`，营地火盆外围 10 颗 `Campfire_Stone` 关闭阻挡碰撞；
  3. `LivePlaytest` 实机子代理复测（`20261230_080213_VRSPUE`）：`奥林 → 封扣货箱 → 货栈账台交互 → 罗尔夫 → 托比 → 折返账台` 全程贴地（`Z = 103.59 ~ 103.70`），**0 次 `stuck_or_path_anomaly`**。

---

## 二、P1 重要级：通道堵塞、交互遮挡与场景门体几何

### 2. [已修复] 北岸领主哨卡凉亭背墙与万斯站位堵塞吊桥通道
- **现象**：
  - 从北岸领主哨卡走往 `黑河吊桥铁闸`（`Gate_RiverBridge`）时，常被 `守备队长·万斯`（`[0, 2240, 96]`）堵死在窄道中（玩家 1 `seq 80`、玩家 2 `seq 77`）。
  - 寻路至 `税关书吏·黑尔`（`[220, 2080, 96]`）时卡在凉亭背墙，且隔整堵实心墙仍可发起对话（玩家 5 `seq 123/124`）。
- **已实装修复与复验（`fb57e9d`）**：
  1. `NPC_CaptainVance` 默认坐标由 `[0, 2240, 96]` 微调至 **`[-145, 2240, 96]`**，彻底清出 `X=0` 吊桥中轴通道；
  2. 敞开北岸税关凉亭（`TaxPavilion`）西侧入口并微北移背墙至 `y=2235`，同时移除空白未贴图矩形板 `TaxPavilion_Notice`；
  3. `LivePlaytest` 实机复测（`20261230_075312_dA5PdU`）：广场直走吊桥铁闸（4.5s）及经西口直入黑尔/税关书案（1.0s）均 **0 次卡顿**。

### 3. [已修复] 黑水暗渡码头 `码头暗箱` 与 `玛伦` 站位过紧 + `暗渡水门` 窄口
- **现象**：
  - `Chest_DockBribeBox`（`[760, -2240, 0]`）紧贴木墙与 `NPC_DockBossMaren`（`[620, -2140, 96]`），既难以绕到盲区撬锁，又易在木栈道边缘卡住（玩家 2 `seq 114-116`、玩家 4 `seq 42-46`）。
- **已实装修复与复验（`fb57e9d` + `b37e9f8`）**：
  1. 码头仓库整体北移 90 cm（西门移至 `y=-2075`），使 `Chest_DockBribeBox` 避开门洞并自然靠西檐隐蔽；重建 224 cm 宽水门门廊并拓宽码头前沿通道；
  2. `LivePlaytest` 实机复测：`玛伦 → 码头暗箱 → 暗渡水门` 全程 `Z = 103.70` 贴地无卡位、无掉水。

### 4. [已修复] `黑河吊桥铁闸` 门体外观与 `实心灰墙` 观感
- **现象**：
  - 玩家 5 `step_118_088_zone_or_landmark.png` 显示桥闸区域存在无铁栅通透感的实心灰墙块；玩家 1 `step_086_053_major_state_change.png` 显示外侧石门打开后，拱门内铁栅视觉仍封闭。
- **已实装修复与复验（`fb57e9d`）**：
  1. 游戏内隐藏 `Gate_RiverBridge` 白盒实心灰门块（保留碰撞至开门切换 `ECR_Overlap`），露出 `SM_Gate_RiverBridge` 镂空铁栅并打上 `RetractableBarrier` 标签与 `RetractSceneBarriers()` / 存档持久化联动，后方补建永久石门框；
  2. `LivePlaytest` 实机复测（`step_024_026_on_demand.png`）：镂空铁栅可清晰透视后方木吊桥与北岸河景。

### 5. [已核验] `药师配药台` 前方站位与棚内通道核验
- **现象**：
  - 玩家 3 `seq 47-48` 在 `Station_HerbalistTable`（`[-2100, 200, 0]`）附近受碰撞及投影点偏移影响不易贴近。
- **已核验结果（`fb57e9d` + `b37e9f8`）**：
  - 药师棚北向敞开，配药台正面留足 >220 cm 站立净空且已关闭 `CanCharacterStepUpOn`；`LivePlaytest` 实机复测 `草药师·塞拉 → 药师配药台` 正面贴近顺畅（`Z = 109.98`，0 次卡位）。

---

## 三、P2 视觉打磨与美术资产占位（地编/环境/角色外观）

### 6. [已修复] 模型穿模、悬空道具与空白占位板
| 区域 | 原记录问题 | 实装修复状态（`fb57e9d`） |
| --- | --- | --- |
| **河湾药师棚** | 悬空草药无绳索；后院违和凉亭与床 | 已补齐挂绳与三束草药挂件；移除后院凉亭/床改为对称草药园（石水槽/雨水桶/柴堆） |
| **黑河商队营地** | 亭顶白色斜面穿模与棚檐锯齿 | 已换暖赭色棚顶并外扩 4 根模块化柱廊 `SM_MOD_Pillar_Corner`，高木围栏换为 `SM_MOD_Palisade_Wall` |
| **北岸领主哨卡** | 税关纯白未贴图矩形牌；守卫室/屋顶白盒 | 已移除 `TaxPavilion_Notice` 白板；7 座茅草屋顶换装 `SM_MOD_Roof_Slope` + `SM_MOD_Roof_GableEnd` |
| **河湾中转驿集** | 出生点路灯旁光秃灰方墩 | 已移除 `Spawn_Waystone_0/1` 灰方墩；客栈木门换装 `SM_PROP_WoodGate_Leaf`，木桶/木箱全换低模 |
| **驿栈长桌周边** | 柜台白盒穿帮与视角遮挡 | 已隐藏 `Generic` 交互白盒立方体，游廊柱换装 `SM_MOD_Pillar_Corner`，实机镜头无遮挡 |
| **黑水暗渡码头** | 山墙锯齿、远岸平坦直切蓝天、缺船与芦苇 | 已部署 360° 远景裙边与 12 座远山、全图换装 `SM_VEH_SmugglerSkiff`（3 艘）及 `SM_ENV_Reeds_Clump`/`Rock_Cluster`/`Shrub_Cluster`/`Grass_Tuft` |

### 7. 角色模型、静态姿态与掉落物美术占位
- **全员白模占位**：主角与 12 名 NPC 均使用带胸口 Unreal Logo 的 Manny/Quinn 占位素体（仅靠颜色区分），与角色档案手绘头像反差明显。后续引入差异化服装/角色网格后替换。
- **NPC 站姿/坐姿**：`驿栈掌柜·托马` 与 `草药师·塞拉` 长期呈现弯腰蹲伏/瘫跪于柜台边（木杯比例偏大）；北岸哨卡含文职 `税关书吏·黑尔` 在内的角色常态保持宽步拳击格斗待机姿势。需在编辑器核查对应 SmartObject 槽位动画与待机动画蓝图。
- **掉落物美术**：地面丢弃道具当前表现为亮蓝色/青色无贴图占位立方体（且带较大物理弹性易滚出拾取半径），后续需接入小型布包/道具静态网格并调小弹跳阻尼。

### 8. 大地图底图与环境一致性
- `WBP_CWMap` 当前仅含暗色背景、淡网格与地标方块，缺少黑河河道、道路、桥位与建筑轮廓底图（可在重烘关卡俯拍正交线稿后烘焙入底图并配置 `HUD.Map.BoundsMinX/MaxX/MinY/MaxY` 锁死边界）。
- `营地铁火盆` 交互文案中的「石壁」「烟道」描述与当前露天木棚场景不符（文案侧已纳入本轮数据修订清单；若地编后续将其改为带炉灶/石砌烟囱的火塘，也可保持一致）。

### 9. 既有资产清单衔接提示
- 与 [TODO.md](TODO.md) 第三、四节既录项重合的剩余项（`NPC 差异化外观`、`DA_SwordCombat` 重击动画补绑、`AM_ChargedAttack` 重存清理旧引用、`F8` 三档距离降频核验）可在后续角色/动画与编辑器整修阶段一并处理（原 `NavMesh 连贯性` 与 `35 张贴图接缝` 已分别经 2026-12-30 实机试玩验证与纯平色卡/低模管线取代）。
