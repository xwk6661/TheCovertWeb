// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Dialogue/CWDialogueTypes.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldSimulation.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Core/CWLog.h"

// ---------------------------------------------------------------------------
// FCWDialogueNode (受控台词三段式 A+B+C 拼装实现)
// ---------------------------------------------------------------------------

FString FCWDialogueNode::GetAttitudePrefixA() const
{
	// 1. 若对白脚本或节点显式配置了自定义姿态前缀，直接优先采用
	if (!CustomAttitudePrefix.IsEmpty())
	{
		return CustomAttitudePrefix;
	}

	const FString SpeakerStr = SpeakerName.ToString();
	const uint32 Seed = GetTypeHash(NodeID) ^ GetTypeHash(SpeakerStr);

	// 2. 工匠/木工/平民体系 (Carpenter / Craftsman / Civilian)
	if (SpeakerStr.Contains(TEXT("木工")) || SpeakerStr.Contains(TEXT("工匠")) || SpeakerStr.Contains(TEXT("木匠")))
	{
		switch (Emotion)
		{
		case ECWEmotion::Alert:
		{
			static const TCHAR* Variants[] = {
				TEXT("（砰地将生锈的伐木锯顿在木桩上，满脸不耐烦）"),
				TEXT("（抹了一把脸上的木屑，粗声粗气地斜眼瞪着你）"),
				TEXT("（把满是老茧的双臂交叉在胸前，侧身挡住院门）")
			};
			return Variants[Seed % UE_ARRAY_COUNT(Variants)];
		}
		case ECWEmotion::Suspicious:
		{
			static const TCHAR* Variants[] = {
				TEXT("（警惕地按住围裙口袋，眼神心虚地飘忽不定）"),
				TEXT("（斜眼瞟着你的腰包，狐疑地往后缩了缩脖子）")
			};
			return Variants[Seed % UE_ARRAY_COUNT(Variants)];
		}
		case ECWEmotion::Rage:
		{
			static const TCHAR* Variants[] = {
				TEXT("（猛地抄起脚边的伐木大斧，脖颈青筋暴起）"),
				TEXT("（气急败坏地踢了一脚地上的烂木柴，吹胡子瞪眼）")
			};
			return Variants[Seed % UE_ARRAY_COUNT(Variants)];
		}
		case ECWEmotion::Panic:
		{
			static const TCHAR* Variants[] = {
				TEXT("（双腿发软一屁股跌坐在烂木堆上，两手抱头连声告饶）"),
				TEXT("（脸色煞白，手里的刨子当啷一声掉在地上）")
			};
			return Variants[Seed % UE_ARRAY_COUNT(Variants)];
		}
		case ECWEmotion::Greed:
			return TEXT("（贪婪地盯着你手里的铜板，搓了搓粗糙的大手）");
		default:
		{
			static const TCHAR* Variants[] = {
				TEXT("（低头用油布擦拭着锯条，漫不经心地应付着）"),
				TEXT("（拍了拍身上的木屑与尘土，慢吞吞地抬起头）")
			};
			return Variants[Seed % UE_ARRAY_COUNT(Variants)];
		}
		}
	}

	// 3. 城镇执政官/法官/行政官体系 (Bailiff / Official / Judge)
	if (SpeakerStr.Contains(TEXT("治安官")) || SpeakerStr.Contains(TEXT("执政官")) || SpeakerStr.Contains(TEXT("法官")))
	{
		switch (Emotion)
		{
		case ECWEmotion::Alert:
		{
			static const TCHAR* Variants[] = {
				TEXT("（端坐在公案后，神色威严地抚平公文封蜡）"),
				TEXT("（合上手中的行省卷宗，目光如炬地注视着你）")
			};
			return Variants[Seed % UE_ARRAY_COUNT(Variants)];
		}
		case ECWEmotion::Suspicious:
		{
			static const TCHAR* Variants[] = {
				TEXT("（慢条斯理地摘下单片眼镜擦拭，眼神锐利深邃）"),
				TEXT("（用羽毛笔杆轻叩着实木桌面，神情带着审视）")
			};
			return Variants[Seed % UE_ARRAY_COUNT(Variants)];
		}
		case ECWEmotion::Rage:
		{
			static const TCHAR* Variants[] = {
				TEXT("（猛地一拍公案，案上的墨水瓶险些震翻）"),
				TEXT("（脸色铁青，拂袖冷喝）")
			};
			return Variants[Seed % UE_ARRAY_COUNT(Variants)];
		}
		case ECWEmotion::Panic:
		{
			static const TCHAR* Variants[] = {
				TEXT("（仓惶遮掩桌上的秘密账册，额角冷汗直冒）"),
				TEXT("（手忙脚乱地整理领扣，神色慌乱失态）")
			};
			return Variants[Seed % UE_ARRAY_COUNT(Variants)];
		}
		case ECWEmotion::Greed:
			return TEXT("（指尖轻摩着袖口中的贵金属印鉴，微扬起下巴）");
		default:
		{
			static const TCHAR* Variants[] = {
				TEXT("（双手十指交叉置于案前，神态从容沉稳）"),
				TEXT("（端起桌上的热茶抿了一口，目光平静）")
			};
			return Variants[Seed % UE_ARRAY_COUNT(Variants)];
		}
		}
	}

	// 4. 集市商贾/杂货商体系 (Merchant / Vendor)
	if (SpeakerStr.Contains(TEXT("商")) || SpeakerStr.Contains(TEXT("掌柜")) || SpeakerStr.Contains(TEXT("杂货")))
	{
		switch (Emotion)
		{
		case ECWEmotion::Alert:
		{
			static const TCHAR* Variants[] = {
				TEXT("（警惕地护住摊位上的货匣，精明地上下打量着你）"),
				TEXT("（收起算盘，双手拢在围裙里警觉地看着你）")
			};
			return Variants[Seed % UE_ARRAY_COUNT(Variants)];
		}
		case ECWEmotion::Suspicious:
		{
			static const TCHAR* Variants[] = {
				TEXT("（狐疑地嗅了嗅空气，手指悄悄护住钱柜暗格）"),
				TEXT("（拨弄着腰间的黄铜钥匙串，半信半疑地看着你）")
			};
			return Variants[Seed % UE_ARRAY_COUNT(Variants)];
		}
		case ECWEmotion::Rage:
			return TEXT("（尖叫着抓起手边的秤砣，破口大骂）");
		case ECWEmotion::Panic:
			return TEXT("（紧紧捂住腰间的钱袋，吓得面如土色连连摆手）");
		case ECWEmotion::Greed:
			return TEXT("（两眼放光，飞快地拨弄着算盘珠子）");
		default:
		{
			static const TCHAR* Variants[] = {
				TEXT("（熟练地整理着货架上的瓶罐与香料，满面堆笑）"),
				TEXT("（拨弄着腰间的算盘珠子，笑脸相迎）")
			};
			return Variants[Seed % UE_ARRAY_COUNT(Variants)];
		}
		}
	}

	// 5. 黑市掮客/暗巷游民体系 (Outlaw / Fence)
	if (SpeakerStr.Contains(TEXT("黑市")) || SpeakerStr.Contains(TEXT("掮客")) || SpeakerStr.Contains(TEXT("盗贼")))
	{
		switch (Emotion)
		{
		case ECWEmotion::Alert:
		{
			static const TCHAR* Variants[] = {
				TEXT("（隐匿在阴影檐角下，袖中的短刃微微偏转）"),
				TEXT("（机警地向巷子两端张望，压低了兜帽边缘）")
			};
			return Variants[Seed % UE_ARRAY_COUNT(Variants)];
		}
		case ECWEmotion::Suspicious:
			return TEXT("（嘴角泛起一抹冷笑，指尖飞快把玩着细铁丝开锁器）");
		case ECWEmotion::Rage:
			return TEXT("（眼神凶光毕露，反手倒握剔骨匕首）");
		case ECWEmotion::Panic:
			return TEXT("（像受惊的耗子般紧缩在阴影深处，眼神慌乱）");
		case ECWEmotion::Greed:
			return TEXT("（贪婪地掂了掂手里的银币，发出轻微的撞击声）");
		default:
			return TEXT("（倚靠在潮湿砖墙边，慢条斯理地抛起一枚银币）");
		}
	}

	// 6. 默认：哨卡守卫/军团正规军体系 (Guard / Sentry)
	switch (Emotion)
	{
	case ECWEmotion::Alert:
	{
		static const TCHAR* Variants[] = {
			TEXT("（手按在佩剑柄上，目光如鹰隼般警惕地扫视四周）"),
			TEXT("（单手扶了扶铁盔边缘，神情戒备地横枪阻拦）"),
			TEXT("（长靴重重顿在青石板上，右手按在剑柄冷冷注视着你）")
		};
		return Variants[Seed % UE_ARRAY_COUNT(Variants)];
	}
	case ECWEmotion::Suspicious:
	{
		static const TCHAR* Variants[] = {
			TEXT("（双眼微眯，目光在你的腰间与随身行囊间来回打量）"),
			TEXT("（冷哼一声，身体重心微沉，右手搭在剑鞘处）")
		};
		return Variants[Seed % UE_ARRAY_COUNT(Variants)];
	}
	case ECWEmotion::Rage:
	{
		static const TCHAR* Variants[] = {
			TEXT("（利刃出鞘半寸，寒光逼人，厉声发出最后警告）"),
			TEXT("（面色骤变，大踏步向前迫近，按剑怒喝）")
		};
		return Variants[Seed % UE_ARRAY_COUNT(Variants)];
	}
	case ECWEmotion::Panic:
	{
		static const TCHAR* Variants[] = {
			TEXT("（倒吸一口凉气，仓皇按住头盔连连后退半步）"),
			TEXT("（脸色铁青，握住剑柄的手指不由自主地剧烈颤抖）")
		};
		return Variants[Seed % UE_ARRAY_COUNT(Variants)];
	}
	case ECWEmotion::Greed:
		return TEXT("（眼神微移，看似漫不经心地暗示着空瘪的钱袋）");
	default:
	{
		static const TCHAR* Variants[] = {
			TEXT("（挺直脊梁驻守在哨位旁，右手自然垂于佩剑旁）"),
			TEXT("（微微颔首，公事公办地打量着前来的行人）")
		};
		return Variants[Seed % UE_ARRAY_COUNT(Variants)];
	}
	}
}

FString FCWDialogueNode::GetFullDialogueText(bool bIncludeTail, bool bIncludeAttitudePrefix) const
{
	// A 段：可选情绪姿态前缀
	const FString A_Prefix = bIncludeAttitudePrefix ? GetAttitudePrefixA() : TEXT("");
	// B 段：核心主旨剧情台词
	const FString B_Core = DialogueText.ToString();
	// C 段：个性口吻语尾（受调用方语尾冷却抑制控制）
	const FString C_Tail = (bIncludeTail && !TailText.IsEmpty()) ? TailText.ToString() : TEXT("");

	FString Body = B_Core;
	if (!C_Tail.IsEmpty())
	{
		Body = FString::Printf(TEXT("%s %s"), *B_Core, *C_Tail);
	}
	if (!A_Prefix.IsEmpty())
	{
		return FString::Printf(TEXT("%s %s"), *A_Prefix, *Body);
	}
	return Body;
}
