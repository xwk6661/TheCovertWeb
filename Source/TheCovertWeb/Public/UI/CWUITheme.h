// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * @brief 《黑河商路》统一 UI 色板与模态窗安全区盒模型
 *
 * 目标：
 *   1. 收敛所有 Overlay 的配色口径（黑曜石 + 哑金 + 羊皮纸白 + 暗朱红/苔藓绿/松石青），
 *      消除旧式刺眼纯色（亮粉红/亮薄荷绿）与散落硬编码 RGB；
 *   2. 提供统一的模态窗安全区（Header / Content / Footer），杜绝文字压底金边、
 *      页签撞左上角饰、右上按钮压边框等重叠问题；
 *   3. 明确区分 DrawUIKitBrush 的乘色 Tint（应始终接近白色）与回退 DrawRect 的底色。
 */
namespace CWUITheme
{
	// ---- 贴图乘色（传给 DrawUIKitBrush，严禁传入深色背景 RGB 导致贴图压黑）----
	inline const FLinearColor SpriteNormal(1.0f, 1.0f, 1.0f, 1.0f);
	inline const FLinearColor SpriteHover(1.12f, 1.08f, 0.96f, 1.0f);
	inline const FLinearColor SpriteSubtle(0.92f, 0.94f, 0.98f, 0.98f);
	inline const FLinearColor SpriteDimmed(0.76f, 0.78f, 0.84f, 0.95f);

	// ---- 黑曜石与哑金核心色板（线性空间，对应规范中的 sRGB Hex）----
	inline const FLinearColor ScreenScrim(0.006f, 0.009f, 0.016f, 0.74f);
	inline const FLinearColor AntiqueBrass(0.55f, 0.35f, 0.10f, 0.92f);
	inline const FLinearColor GoldBorder = AntiqueBrass;
	inline const FLinearColor GoldTitle(0.80f, 0.63f, 0.28f, 1.0f);
	inline const FLinearColor MutedTeal(0.14f, 0.42f, 0.50f, 1.0f);
	inline const FLinearColor CyanAccent = MutedTeal;
	inline const FLinearColor ObsidianPanelBg(0.012f, 0.016f, 0.025f, 0.94f);
	inline const FLinearColor SlateCardBg(0.018f, 0.026f, 0.042f, 0.92f);
	inline const FLinearColor HairlineDivider(0.14f, 0.19f, 0.28f, 0.65f);

	// ---- 文本层级 ----
	inline const FLinearColor TextPrimary(0.84f, 0.78f, 0.66f, 1.0f);
	inline const FLinearColor TextSecondary(0.42f, 0.48f, 0.56f, 1.0f);
	inline const FLinearColor TextMuted(0.22f, 0.26f, 0.33f, 0.95f);
	inline const FLinearColor TextShadow(0.005f, 0.008f, 0.015f, 0.88f);

	// ---- 语义状态色（柔和翡翠 / 青钢 / 朱砂，不使用荧光色）----
	inline const FLinearColor VitalHP(0.68f, 0.14f, 0.14f, 1.0f);
	inline const FLinearColor VitalAP(0.20f, 0.46f, 0.70f, 1.0f);
	inline const FLinearColor VitalStamina(0.22f, 0.56f, 0.30f, 1.0f);
	inline const FLinearColor VitalAmber(0.48f, 0.28f, 0.06f, 1.0f);
	inline const FLinearColor VitalCarry = VitalAmber;
	inline const FLinearColor VitalDanger(0.56f, 0.10f, 0.08f, 1.0f);
	inline const FLinearColor SkillFill = MutedTeal;

	// ---- 回退白盒底色（仅在 DrawUIKitBrush 返回 false 时用于 DrawRect）----
	inline const FLinearColor FallbackPanelBg = ObsidianPanelBg;
	inline const FLinearColor FallbackSubBg = SlateCardBg;
	inline const FLinearColor FallbackCardBg(0.026f, 0.036f, 0.055f, 0.94f);
	inline const FLinearColor FallbackCardHover(0.070f, 0.090f, 0.125f, 0.96f);

	// ---- 统一响应式度量：720p 为 1.0，1080p 封顶 1.4 ----
	constexpr float SharedModalBaseW = 1040.0f;
	constexpr float SharedModalBaseH = 610.0f;
	constexpr float ModalMaxCornerPx = 20.0f;
	constexpr float CardMaxCornerPx  = 16.0f;
	constexpr float BtnMaxCornerPx   = 14.0f;

	/**
	 * @brief 运行时 UI 缩放偏置（控制台变量 cw.UI.ScaleBias，默认 1.0）
	 *
	 * 便于在编辑器/打包运行时实时微调全部 Canvas UI 的整体尺寸，无需重新编译：
	 *   cw.UI.ScaleBias 1.05   → 所有界面等比放大 5%
	 *   cw.UI.ScaleBias 0.95   → 所有界面等比缩小 5%
	 * 定义位于 Private/UI/CWUIKitSubsystem.cpp，与 cw.UI.Textures 同一处维护。
	 */
	float GetUIScaleBias();

	inline float ComputeUIScale(float ScreenWidth, float ScreenHeight)
	{
		const float ScaleW = ScreenWidth / 1280.0f;
		const float ScaleH = ScreenHeight / 720.0f;
		const float Raw = FMath::Min(ScaleW, ScaleH) * GetUIScaleBias();
		return FMath::Clamp(Raw, 0.85f, 1.40f);
	}
}

/**
 * @struct FCWModalChromeLayout
 * @brief 模态窗安全区切分结果（保证任何子控件/提示字不压外框金边与角饰）
 */
struct FCWModalChromeLayout
{
	float ModalX = 0.0f;
	float ModalY = 0.0f;
	float ModalW = 0.0f;
	float ModalH = 0.0f;

	// 顶栏横幅矩形（内缩避开外框顶/左右金边）
	float BannerX = 0.0f;
	float BannerY = 0.0f;
	float BannerW = 0.0f;
	float BannerH = 0.0f;

	// 顶栏内安全起止 X（避开左右角饰）
	float HeaderLeftX = 0.0f;
	float HeaderRightX = 0.0f;

	// 主体内容安全区
	float ContentX = 0.0f;
	float ContentY = 0.0f;
	float ContentW = 0.0f;
	float ContentH = 0.0f;

	// 底部提示栏安全 Y（位于底金边上方至少 16px 净空处）
	float FooterY = 0.0f;

	static FCWModalChromeLayout Build(
		float InModalX, float InModalY, float InModalW, float InModalH,
		float InHeaderH = 48.0f, float InFooterH = 26.0f,
		float InSidePad = 24.0f, float InCornerClearance = 38.0f,
		float InScale = 1.0f)
	{
		FCWModalChromeLayout L;
		L.ModalX = InModalX;
		L.ModalY = InModalY;
		L.ModalW = InModalW;
		L.ModalH = InModalH;

		// 所有安全区均从 720p 基准等比缩放；模态框自身尺寸由调用方预先缩放。
		const float S = FMath::Max(0.01f, InScale);
		const float SideSafe = FMath::Max(InSidePad, 34.0f) * S;
		const float HeaderInset = FMath::Max(18.0f, InCornerClearance - 20.0f) * S;
		L.BannerX = InModalX + SideSafe;
		L.BannerY = InModalY + 28.0f * S;
		L.BannerW = InModalW - SideSafe * 2.0f;
		L.BannerH = InHeaderH * S;

		L.HeaderLeftX = L.BannerX + HeaderInset;
		L.HeaderRightX = L.BannerX + L.BannerW - HeaderInset;

		L.ContentX = InModalX + SideSafe;
		L.ContentY = L.BannerY + L.BannerH + 8.0f * S;
		L.ContentW = InModalW - SideSafe * 2.0f;

		const float BottomBorderSafe = 34.0f * S;
		L.FooterY = InModalY + InModalH - BottomBorderSafe - InFooterH * S + 2.0f * S;
		L.ContentH = FMath::Max(40.0f * S, L.FooterY - 6.0f * S - L.ContentY);
		return L;
	}
};
