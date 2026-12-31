// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UCWBenchmarkRunner;

/**
 * @class UCWBenchmarkI18nSuite
 * @brief WP-10 场景文案与权威判定数据驱动回归（P0-2 / P2-5 收口断言）
 *
 * 覆盖：
 * 1. 活跃内容包（BlackRiverTrade / TownSandbox）的 SaveLandmarks 与
 *    MetadataStrings 键齐备、非空；
 * 2. 存档地名解析与原硬编码行为等价（含默认回落与城镇叠加场景）；
 * 3. ApplyContentOverlay 不翻转「已装载内容包」状态（程序化城镇场景不误触内容包 HUD 分支）；
 * 4. IsAuthorityRole 全量角色冒烟 + 子串泄漏负例（Role.Guardian 不得因含 "Guard" 被误判）。
 */
class UCWBenchmarkI18nSuite
{
public:
	static bool RunI18nSuite(UCWBenchmarkRunner* Runner);
};
