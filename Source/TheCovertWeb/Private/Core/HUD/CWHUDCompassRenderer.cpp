// Copyright TheCovertWeb Project. All Rights Reserved.

/**
 * @file CWHUDCompassRenderer.cpp
 * @brief HUD 飘字伤害队列与顶部浮动通知队列的业务写入器
 *
 * 架构说明：
 * - Phase 3 UMG 收口后，罗盘/准星/战斗条/飘字/通知的屏幕渲染已全部迁入 UCWHUDRootWidget；
 * - 本文件仅负责维护 ACWHUD 上的飘字与通知数据队列，并施加有界容量与数值合法性防护。
 */

#include "Core/HUD/CWHUDCompassRenderer.h"

#include "Core/CWHUD.h"

namespace CWHUDCompassDetail
{
	/** @brief 同屏飘字数据队列上限，防止高频范围攻击导致队列无限增长 */
	constexpr int32 MaxActiveFloatingDamages = 32;

	/** @brief 顶部通知队列同时保留上限（超出时按 FIFO 淘汰最早条目） */
	constexpr int32 MaxActiveNotifications = 4;

	/** @brief 单条浮动通知最短存活时长（秒），防止 0/负值导致透明度进度除零 */
	constexpr float MinNotificationDurationSec = 0.5f;

	/** @brief 飘字默认存活时长（秒） */
	constexpr float DefaultFloatingDamageLifeSec = 0.9f;
}

void UCWHUDCompassRenderer::AddFloatingDamage(ACWHUD* HUD, float InDamage, bool bInCrit, const FVector& InWorldLoc)
{
	// 入口防卫：过滤空 HUD 与 NaN/Inf 非法伤害值
	if (!HUD || !FMath::IsFinite(InDamage))
	{
		return;
	}

	static const float StaggerOffsets[5] = { 0.0f, -28.0f, 28.0f, -14.0f, 16.0f };
	FCWFloatingDamage NewDmg;
	NewDmg.Damage = InDamage;
	NewDmg.bCritical = bInCrit;
	NewDmg.WorldLocation = InWorldLoc;
	NewDmg.RemainingLife = CWHUDCompassDetail::DefaultFloatingDamageLifeSec;
	NewDmg.HorizontalOffset = StaggerOffsets[HUD->ActiveFloatingDamages.Num() % 5];

	// 有界队列保护：超出上限时淘汰最旧的飘字条目
	if (HUD->ActiveFloatingDamages.Num() >= CWHUDCompassDetail::MaxActiveFloatingDamages)
	{
		HUD->ActiveFloatingDamages.RemoveAt(0);
	}
	HUD->ActiveFloatingDamages.Add(NewDmg);
}

void UCWHUDCompassRenderer::AddCombatCallout(ACWHUD* HUD, const FString& Label, FLinearColor Color, const FVector& InWorldLoc, bool bEmphasize)
{
	if (!HUD || Label.TrimStartAndEnd().IsEmpty())
	{
		return;
	}

	static const float CalloutOffsets[4] = { -18.0f, 22.0f, -34.0f, 34.0f };
	FCWFloatingDamage NewCallout;
	NewCallout.CustomLabel = Label;
	NewCallout.CustomColor = Color;
	NewCallout.bHasCustomStyle = true;
	NewCallout.bCritical = bEmphasize;
	NewCallout.WorldLocation = InWorldLoc;
	NewCallout.RemainingLife = bEmphasize ? 1.15f : 0.95f;
	NewCallout.HorizontalOffset = CalloutOffsets[HUD->ActiveFloatingDamages.Num() % 4];

	if (HUD->ActiveFloatingDamages.Num() >= CWHUDCompassDetail::MaxActiveFloatingDamages)
	{
		HUD->ActiveFloatingDamages.RemoveAt(0);
	}
	HUD->ActiveFloatingDamages.Add(NewCallout);
}

void UCWHUDCompassRenderer::ShowNotification(ACWHUD* HUD, const FString& Message, FLinearColor Color, float Duration)
{
	// 入口防卫：忽略空 HUD 或纯空白通知，避免占满 4 槽通知条
	if (!HUD || Message.TrimStartAndEnd().IsEmpty())
	{
		return;
	}

	// 兜底合法时长：防止外部传入 0/负数或 NaN 导致 UI 淡出比例计算除零
	const float SafeDuration = FMath::IsFinite(Duration)
		? FMath::Max(Duration, CWHUDCompassDetail::MinNotificationDurationSec)
		: 3.0f;

	// 同文案去重就地刷新，防止连续出招/提示堆叠遮挡顶部罗盘
	for (FCWHUDNotification& Existing : HUD->ActiveNotifications)
	{
		if (Existing.Message == Message)
		{
			Existing.Color = Color;
			Existing.RemainingTime = SafeDuration;
			Existing.TotalDuration = SafeDuration;
			return;
		}
	}

	FCWHUDNotification Notif;
	Notif.Message = Message;
	Notif.Color = Color;
	Notif.RemainingTime = SafeDuration;
	Notif.TotalDuration = SafeDuration;

	if (HUD->ActiveNotifications.Num() >= CWHUDCompassDetail::MaxActiveNotifications)
	{
		HUD->ActiveNotifications.RemoveAt(0);
	}
	HUD->ActiveNotifications.Add(Notif);
}
