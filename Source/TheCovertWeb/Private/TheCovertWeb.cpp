// Copyright TheCovertWeb Project. All Rights Reserved.

#include "TheCovertWeb.h"
#include "Core/CWLog.h"
#include "GameplayTagsManager.h"

#define LOCTEXT_NAMESPACE "FTheCovertWebModule"

/**
 * @brief 注册因果世界核心原生 GameplayTags
 *
 * 包含 9 大类别标签集合，为整个因果推理、等价闭包展开与 5-Slot 语义微图提供底层标签支持。
 */
static void RegisterNativeTags()
{
	UGameplayTagsManager& Manager = UGameplayTagsManager::Get();
	auto AddTag = [&](const char* TagName, const char* Comment) {
		Manager.AddNativeGameplayTag(FName(TagName), FString(UTF8_TO_TCHAR(Comment)));
	};

	// 1. 玩家交互意图标签 (Player Intents)
	AddTag("Intent.Accuse", "指认真凶：直接出示决定性铁证锁定罪行");
	AddTag("Intent.Confront", "当面对质：当面揭露疑点进行严正质询");
	AddTag("Intent.Substitute", "交付平替：出示等价替代品完成契约兑现");
	AddTag("Intent.Leverage", "把柄施压：利用关键事实或把柄迫使对方退让");
	AddTag("Intent.Endorse", "请求背书：凭借信物或关系请求协助与通行许可");

	// 2. 证据充分度分级 (Sufficiency Tiers)
	AddTag("Sufficiency.Decisive", "决定性完备：足以直接达成契约跳转");
	AddTag("Sufficiency.Leverage", "强效支撑：大幅降低判定难度");
	AddTag("Sufficiency.Partial", "局部关联：线索不足需进一步补充证明");
	AddTag("Sufficiency.Reject", "无关驳回：证据与事件完全无交集");

	// 3. 相对社会身份与利害关系 (Relative Social Relations)
	AddTag("Rel.Self_Culprit", "凭证主体即当前交互 NPC 本人");
	AddTag("Rel.Direct_Subordinate", "当前 NPC 为凭证主体的直属下级");
	AddTag("Rel.Superior_Or_Judge", "当前 NPC 为凭证主体的上级或监察裁决者");
	AddTag("Rel.Hostile_Rival", "当前 NPC 与凭证主体处于敌对或竞争关系");
	AddTag("Rel.Victim_Kin", "当前 NPC 为凭证受害者的亲属或盟友");
	AddTag("Rel.Unrelated", "当前 NPC 与凭证主体无管辖或利害关系");

	// 4. 心理情绪状态标签 (NPC Emotions)
	AddTag("Emotion.Calm", "平静");
	AddTag("Emotion.Suspicious", "起疑");
	AddTag("Emotion.Alert", "警觉");
	AddTag("Emotion.Panic", "惊恐");
	AddTag("Emotion.Greed", "贪婪");
	AddTag("Emotion.Rage", "暴怒");

	// 5. 结构化反馈码 (Feedback Tags)
	AddTag("Feedback.DecisiveAccepted", "FB_01：决定性采纳铁证");
	AddTag("Feedback.LeverageRequireCheck", "FB_02：有说服力但需进一步检定");
	AddTag("Feedback.BlackmailCompromise", "FB_03：受威慑或把柄胁迫妥协");
	AddTag("Feedback.WeakNeedProof", "FB_04：证据链单薄需要补充物证");
	AddTag("Feedback.ConfrontHostile", "FB_05：触犯敌对防线引发敌意");
	AddTag("Feedback.WrongJurisdiction", "FB_WRONG_NPC：非主责 NPC 无法处理");

	// 6. 证据链缺失原因 (Slot 5 Gap Reasons)
	AddTag("GapReason.None", "G:NONE 无缺失");
	AddTag("GapReason.MissIdentityLink", "G:MISS_IDENTITY_LINK 缺少身份关联合同");
	AddTag("GapReason.MissLethalState", "G:MISS_LETHAL_STATE 缺少致命致死证明");
	AddTag("GapReason.MissAuthSeal", "G:MISS_AUTH_SEAL 缺少官方盖章或亲笔签名");
	AddTag("GapReason.RankFear", "G:REASON_RANK_FEAR 出于上级官阶恐惧退缩");
	AddTag("GapReason.SelfGuilt", "G:REASON_SELF_GUILT 出于自身负罪感妥协");
	AddTag("GapReason.NoJurisdiction", "G:REASON_NO_JURISDICTION 超出管辖职权范围");

	// 7. 物品类别与因果行为标签 (Categories & Acts)
	AddTag("Cat.Doc.Contract", "合同契约公文");
	AddTag("Cat.Doc.Ledger", "账目册页簿记");
	AddTag("Cat.Doc.Diary", "日记随笔手稿");
	AddTag("Cat.Gear.Personal_Unique", "独占独有贴身装备");
	AddTag("Cat.Record.Finance", "财务流水记录");
	AddTag("Cat.Clue.Testimony", "证人证言供词");
	AddTag("Cat.Fact.WorldAction", "世界事实行动");
	AddTag("Cat.Fact.Combat", "战斗前置世界事实");
	AddTag("Cat.Fact.Crime", "罪行前置世界事实");
	AddTag("Cat.Fact.Stealth", "潜行前置世界事实");

	AddTag("Act.Crime.Trafficking", "人口贩运罪行");
	AddTag("Act.Crime.Embezzle", "侵吞私匿公款");
	AddTag("Act.Crime.Theft", "盗窃盗采罪行");
	AddTag("Act.Crime.Pickpocket", "顺手牵羊活体扒窃罪行");
	AddTag("Act.Crime.Assault", "人身袭击罪行");
	AddTag("Act.Crime.Grievance", "民事侵害纠纷");
	AddTag("Act.Crime.Pardoned", "治安官特赦赦免");
	AddTag("Act.Debt.Overdue", "逾期债务未还");
	AddTag("Act.Debt.Settled", "债务清偿结清");
	AddTag("Act.Favor.Received", "受领恩惠人情");
	AddTag("Act.Combat.Eliminated", "武装击杀除名");
	AddTag("Act.Combat.Hit", "近战普通击中");
	AddTag("Act.Combat.Heal", "生命恢复治疗事件");
	AddTag("Act.Combat.Death", "角色战斗阵亡死亡");
	AddTag("Act.Combat.AllyAssisted", "守卫同盟协同戒备");
	AddTag("State.Stealth", "角色潜行潜伏状态");
	AddTag("Act.Contact.HostileAgent", "私通敌对势力");
	AddTag("Act.Income.Abnormal", "异常大额收入");
	AddTag("Act.Plan.Record", "行动计划记录");
	AddTag("Act.Item.Transferred", "物品转移交接");
	AddTag("Act.Item.Inspected", "调查审阅物品/通告事实");
	AddTag("Act.Item.Consumed", "消耗品使用事件");
	AddTag("Act.Item.Possess", "物品合法持有占有");
	AddTag("Act.Item.Fenced", "赃物黑市销赃");
	AddTag("Act.Item.BuyPotion", "购买药剂交易");
	AddTag("Act.Gate.Open", "机关大门开启事件");
	AddTag("Act.Door.Unlock", "门锁解锁开启事件");
	AddTag("Act.Permit.Issued", "通行证件核发");
	AddTag("Act.Save.Restored", "快照读盘恢复成功");
	AddTag("Act.Stealth.Unlocked", "潜行撬锁解锁");

	// 8. 状态修饰词与验证标记 (Modifiers & Verification)
	AddTag("Mod.Signed_Original", "亲笔签署原件");
	AddTag("Mod.State_Bloodstained", "染有目标血迹");
	AddTag("Mod.State_Intact", "完好无损状态");
	AddTag("Mod.Unverified", "未经验证");
	AddTag("Mod.Verified_Fact", "已核实为真世界事实");
	AddTag("Mod.Verified", "已核实事实凭证");
	AddTag("Mod.Forged", "伪造仿造凭证");
	AddTag("Mod.Confidential", "机密绝密状态");
	AddTag("Mod.Illicit", "违禁非法状态");
	AddTag("Mod.Official", "官方正规凭据");
	AddTag("Mod.Stolen", "盗窃所得赃物标记");
	AddTag("Mod.Weapon", "武器装备分类属性");

	// 9. 原生交互工具与特质 (Native Tools & Traits)
	AddTag("Tool.Pry", "撬锁破障工具");
	AddTag("Consumable.Alcohol", "烈酒致醉物");
	AddTag("Env.Isolated_Night", "深夜独处密闭环境");
	AddTag("Trait.Craven", "怯懦畏怯特质");
	AddTag("Trait.Greedy", "贪婪图财特质");
	AddTag("Trait.Brave", "勇武强硬特质");
	AddTag("Stance.Armed", "拔枪威慑姿态");

	// 10. 阵营派系 (Factions)
	AddTag("Faction.Guard", "守卫城防阵营");
	AddTag("Faction.Civilian", "平民工匠阵营");
	AddTag("Faction.Merchant", "商会行会阵营");
	AddTag("Faction.Outlaw", "黑市法外之徒阵营");

	// 11. 交涉意图扩展 (Intents Extension)
	AddTag("Intent.Persuade", "说服劝导");
	AddTag("Intent.Intimidate", "武力威慑");
	AddTag("Intent.Bribe", "金钱贿赂");
	AddTag("Intent.Inquire", "打听探询");
	AddTag("Intent.Negotiate", "平价议价");

	// 12. 事实里程碑与智能对象 (Milestones & Smart Objects)
	AddTag("Fact.Guard.Yielded", "守卫已妥协让步放行");
	AddTag("Fact.Hostage.Escaped", "人质已自行脱险");
	AddTag("Fact.Milestone.Escaped", "已成功突破封锁进入安全区域");
	AddTag("Fact.Milestone.ZoneCleared", "已突破守卫封锁区");
	AddTag("SmartObject.Talk.Routine", "日常交谈智能对象");
	AddTag("SmartObject.Guard.Bribe", "守卫贿赂智能对象");
	AddTag("DamageType.Physical.Melee", "物理近战伤害类型");

	// 13. Step 2 通用 7-Slot 社交意图、原语与双层认知标签
	AddTag("Intent.RequestAccess", "请求通行或开锁");
	AddTag("Intent.TradeOrOffer", "交易买卖或财物贿赂");
	AddTag("Intent.PersuadeOrNegotiate", "说服劝导或谈判交涉");
	AddTag("Intent.IntimidateOrExtort", "威吓施压或把柄勒索");
	AddTag("Intent.ExposeOrAccuse", "揭发检举或当面指控");
	AddTag("Intent.RequestService", "请求专业服务（鉴毒/伪造/开锁等）");

	AddTag("Verb.None", "无物理变更原语");
	AddTag("Verb.GrantAccess", "开门或解封区域权限");
	AddTag("Verb.TransferItem", "道具或货币交割转移");
	AddTag("Verb.InspectTarget", "两拍物理走近查验口袋或容器");
	AddTag("Verb.DispatchMove", "两拍离岗巡查或战术调离");
	AddTag("Verb.ModifyRelation", "改写阵营与双向好恶矩阵");
	AddTag("Verb.EngageHostile", "两拍抓捕拔拳迎击敌对");
	AddTag("Verb.PerformService", "执行鉴定或文书签发等专业服务");
	AddTag("Verb.UpdateBelief", "写入或改写局部认知状态");

	AddTag("Act.Item.Planted", "背身反向塞物栽赃");
	AddTag("Act.Item.Destroyed", "壁炉物理销毁物证");
	AddTag("Act.Crime.Forgery", "伪造官方文书");
	AddTag("Act.Crime.FalseAccusation", "空口诬告处罚");
	AddTag("Act.Service.Performed", "专业服务已完成");
	AddTag("Act.Relation.Modified", "实体关系矩阵变更");
	AddTag("Act.Belief.Updated", "局部认知更新");
	AddTag("Cat.Clue", "物证线索分类");
	AddTag("Tag.Currency", "通用货币标签");

	// 14. 泛用 4 层 NPC 生态框架标签 (Clock / SmartObject / Traits / Factions / Trespass)
	AddTag("Time.Phase.Dawn", "黎明作息时段");
	AddTag("Time.Phase.Day", "白昼工作时段");
	AddTag("Time.Phase.Dusk", "黄昏收敛时段");
	AddTag("Time.Phase.Night", "深夜巡夜休整时段");
	AddTag("SO.Work.Brew", "工位动作：配药炼制");
	AddTag("SO.Work.Pray", "工位动作：祈祷礼拜");
	AddTag("SO.Work.Inspect", "工位动作：现场勘验点检");
	AddTag("SO.Work.Carpentry", "工位动作：木工修缮");
	AddTag("SO.Work.WarmHands", "工位动作：烤火照料壁炉");
	AddTag("SO.Work.GuardPost", "工位动作：守卫哨戒盯梢");
	AddTag("Act.Crime.Trespass", "非法闯入禁区罪行");
	AddTag("Trait.Devout", "虔诚守礼特质");
	AddTag("Trait.Diligent", "勤勉职守特质");
	AddTag("Trait.Cautious", "审慎警惕特质");
	AddTag("Faction.Authority", "执法权威阵营");
	AddTag("Faction.Clergy", "神职教团阵营");

	// 15. v3.0 事件驱动异步认知规划标签
	AddTag("Act.Player.PresentEvidence", "玩家当面出示物证");
	AddTag("Act.Player.Claim", "玩家当面口头告知线索或指控");
	AddTag("Act.Inspection.AnomalyFound", "两拍搜查发现异常违禁品");
	AddTag("Act.Inspection.Completed", "两拍搜查完成且未发现异常");
	AddTag("Act.Knowledge.Reported", "目击情报向权威节点通报送达");

	// 16. 世界仿真核心状态跃迁与任务因果事件标签（确保 RequestGameplayTag 永不静默返回 EmptyTag）
	AddTag("Act.Quest.Mutated", "任务状态或阶段发生变更");
	AddTag("Act.Zone.ControlChanged", "区域控制权派系变更");
	AddTag("Act.Zone.FlagChanged", "区域状态标志变更");
	AddTag("Act.Zone.AlertChanged", "区域警戒级别变更");
	AddTag("Act.Faction.Reputation", "派系声望基类标签");
	AddTag("Act.Faction.ReputationChanged", "玩家派系声望变更");
	AddTag("Act.Faction.RelationChanged", "派系外交关系变更");
	AddTag("Act.Entity.StateChanged", "实体状态标志变更");
	AddTag("Act.SkillCheck.Resolved", "技能检定结算完成");
	AddTag("Act.Crime", "犯罪事件基类标签");
	AddTag("Act.Crime.Intrusion", "非法侵入犯罪事件");
	AddTag("Act.Patrol.Checked", "巡逻例行检查事件");
	AddTag("Act.Player.Move", "玩家移动基准事件");
	AddTag("Item.Official", "官方文书物品标签");
	AddTag("Item.Valuable", "贵重物品标签");
	AddTag("Item.Weapon", "武器装备标签");
	AddTag("Clue.Theft", "失窃案线索标签");
}

void FTheCovertWebModule::StartupModule()
{
	RegisterNativeTags();
	UE_LOG(LogCW, Log, TEXT("[TheCovertWeb] 主模块已成功启动，原生 GameplayTags 已完成静态注册。"));
}

void FTheCovertWebModule::ShutdownModule()
{
	UE_LOG(LogCW, Log, TEXT("[TheCovertWeb] 主模块已安全卸载。"));
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_PRIMARY_GAME_MODULE(FTheCovertWebModule, TheCovertWeb, "TheCovertWeb");
