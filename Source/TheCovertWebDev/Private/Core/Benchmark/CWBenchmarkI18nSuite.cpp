// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkI18nSuite.h"

#include "Core/CWBenchmarkRunner.h"
#include "Core/CWGameModeBase.h"
#include "TheCovertWebDevModule.h"
#include "Core/CWSaveManager.h"
#include "Core/Scene/CWSceneDefinitionDataAsset.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if !UE_BUILD_SHIPPING

namespace CWBenchmarkI18nDetail
{
	/** P0-2 迁移后的必备文案键（三包齐备且非空） */
	static const TCHAR* RequiredMetadataKeys[] =
	{
		TEXT("Save.LocationName.Default"),
		TEXT("Save.ActiveQuestSummary.Default"),
		TEXT("HUD.Compass.TownTitle"),
		TEXT("HUD.Compass.Curfew"),
		TEXT("Interact.Default.DisplayName"),
		TEXT("Interact.Default.Verb"),
		TEXT("Interact.Fireplace.Empty"),
		TEXT("Interact.CurfewNotice.Document"),
		TEXT("Notify.GateReleased"),
		TEXT("Bark.TwoBeat.DispatchDone"),
		TEXT("HUD.Dialogue.FireplaceSubtitle"),
		// [R4] 同族文案收尾后的新增键（方位词 / 对话动作族 / 存档角色名）
		TEXT("HUD.Compass.Dir.N"),
		TEXT("HUD.Compass.Dir.NW"),
		TEXT("HUD.Dialogue.Action.Leave"),
		TEXT("HUD.Dialogue.Action.Burn"),
		TEXT("HUD.Dialogue.Badge.Fireplace"),
		TEXT("HUD.Dialogue.Container.Remain"),
		TEXT("Save.CharacterName.Default"),
	};

	static UCWSceneDefinitionDataAsset* LoadPack(UObject* Outer, const TCHAR* RelativePath)
	{
		FString Error;
		UCWSceneDefinitionDataAsset* Def =
			UCWSceneDefinitionDataAsset::LoadFromJsonFile(Outer, RelativePath, Error);
		if (!Def)
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL] 内容包加载失败 (%s): %s"), RelativePath, *Error);
		}
		return Def;
	}

	/**
	 * @brief [R3] 权威判定前置冒烟：包内「具备 EnforceLaw 能力位 ⇔ 被判定为权威」必须等价
	 * @note 这是 IsNPCAuthority 单入口的契约级断言，覆盖两包全部具身 NPC
	 */
	static bool SmokeAuthorityPerNPC(const UCWContentRegistrySubsystem* Registry, const TCHAR* PackLabel, int32& OutChecked)
	{
		OutChecked = 0;
		bool bAllMatch = true;
		for (const TPair<FName, FCWSceneNPCSpec>& Pair : Registry->GetNPCSpecMap())
		{
			const FCWSceneNPCSpec& Spec = Pair.Value;
			const bool bExpected = Spec.Capabilities.Contains(FName(TEXT("EnforceLaw")));
			const bool bActual = Registry->IsNPCAuthority(Spec.NPCID, Spec.FactionTag, Spec.Capabilities);
			++OutChecked;
			if (bActual != bExpected)
			{
				UE_LOG(LogCWDev, Error,
					TEXT("[WP10 FAIL R3] %s NPC %s 权威判定与能力位不一致 (EnforceLaw=%d, IsAuthority=%d)"),
					PackLabel, *Spec.NPCID.ToString(), bExpected ? 1 : 0, bActual ? 1 : 0);
				bAllMatch = false;
			}
		}
		if (OutChecked == 0)
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL R3] %s 未解析到任何 NPC 规格，冒烟无意义"), PackLabel);
			bAllMatch = false;
		}
		return bAllMatch;
	}

	/** 校验必备文案键非空 */
	static bool CheckRequiredKeys(const UCWContentRegistrySubsystem* Registry, const TCHAR* PackLabel)
	{
		bool bAllPresent = true;
		for (const TCHAR* Key : RequiredMetadataKeys)
		{
			const FName KeyName(Key);
			const FString Value = Registry->GetMetadataString(KeyName, FString());
			if (Value.IsEmpty())
			{
				UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL] %s 缺少文案键或为空: %s"), PackLabel, Key);
				bAllPresent = false;
			}
		}
		return bAllPresent;
	}
}

bool UCWBenchmarkI18nSuite::RunI18nSuite(UCWBenchmarkRunner* Runner)
{
	if (!Runner)
	{
		return false;
	}
	ACWGameModeBase* Owner = Runner->GetOwnerGameMode();
	UWorld* World = Runner->GetWorld();
	UCWSaveManager* SaveManager = Runner->GetSaveManager();
	UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(Runner);
	if (!Owner || !World || !SaveManager || !Registry)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL] 关键上下文缺失 (Owner=%d World=%d SaveMgr=%d Registry=%d)"),
			Owner ? 1 : 0, World ? 1 : 0, SaveManager ? 1 : 0, Registry ? 1 : 0);
		return false;
	}

	UE_LOG(LogCWDev, Display, TEXT(">>> [WP-10] 场景文案数据驱动 & 权威判定单入口回归 (P0-2 / P2-5) <<<"));

	// =========================================================================
	// Part A: BlackRiverTrade —— 4 个存档地标 + 全部必备文案键
	// =========================================================================
	{
		UCWSceneDefinitionDataAsset* Def = CWBenchmarkI18nDetail::LoadPack(Runner, TEXT("Data/ContentPacks/BlackRiverTrade.json"));
		if (!Def)
		{
			return false;
		}
		Registry->RegisterContentPack(Def);

		if (!Registry->HasLoadedContentPack() ||
			Registry->GetActivePackID() != FName(TEXT("BlackRiverTrade")))
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL A1] BlackRiverTrade 内容包未正确装载 (PackID=%s)"),
				*Registry->GetActivePackID().ToString());
			return false;
		}

		const TArray<FCWContentSavePOI>& Landmarks = Registry->GetSaveLandmarks();
		if (Landmarks.Num() != 6)
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL A2] BlackRiverTrade SaveLandmarks 数量应为 6，实为 %d"), Landmarks.Num());
			return false;
		}

		const FString AtCheckpoint = SaveManager->ResolveLocationName(FVector(0.0f, 2200.0f, 100.0f));
		if (AtCheckpoint != TEXT("北岸领主哨卡"))
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL A3] 哨卡坐标地名解析错误: 期望「北岸领主哨卡」实为「%s」"), *AtCheckpoint);
			return false;
		}

		const FString FarAway = SaveManager->ResolveLocationName(FVector(90000.0f, 90000.0f, 0.0f));
		const FString ExpectedDefault = Registry->GetMetadataString(FName(TEXT("Save.LocationName.Default")), FString());
		if (FarAway != ExpectedDefault || ExpectedDefault != TEXT("黑河商路"))
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL A4] 场景外默认地名回落错误: 期望「黑河商路」实为「%s」(Metadata=%s)"),
				*FarAway, *ExpectedDefault);
			return false;
		}

		if (!CWBenchmarkI18nDetail::CheckRequiredKeys(Registry, TEXT("BlackRiverTrade")))
		{
			return false;
		}

		// 权威判定：表内角色为真，商人/走私/药师为假，且不得因名称含 "Guard" 子串误判
		if (!Registry->IsAuthorityRole(FName(TEXT("Role.Authority"))))
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL A5] Role.Authority 未被判定为权威"));
			return false;
		}
		for (const TCHAR* NonAuthority : { TEXT("Role.Merchant"), TEXT("Role.Outlaw"), TEXT("Role.Healer"), TEXT("Role.Guardian") })
		{
			if (Registry->IsAuthorityRole(FName(NonAuthority)))
			{
				UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL A6] %s 被误判为权威（字符串兜底残留或标签表污染）"), NonAuthority);
				return false;
			}
		}

		int32 AChecked = 0;
		if (!CWBenchmarkI18nDetail::SmokeAuthorityPerNPC(Registry, TEXT("BlackRiverTrade"), AChecked))
		{
			return false;
		}

		UE_LOG(LogCWDev, Display, TEXT("  ✔ A. BlackRiverTrade: Landmarks=6 | 哨卡解析=%s | 默认回落=%s | 权威冒烟 %d NPC PASS"),
			*AtCheckpoint, *FarAway, AChecked);
	}

	// =========================================================================
	// Part C: TownSandbox 叠加包 —— 行为等价迁移 + 不翻转内容包状态
	// =========================================================================
	{
		Registry->ClearRegistry();

		UCWSceneDefinitionDataAsset* Overlay = CWBenchmarkI18nDetail::LoadPack(Runner, TEXT("Data/ContentPacks/TownSandbox.json"));
		if (!Overlay)
		{
			return false;
		}
		Registry->ApplyContentOverlay(Overlay);

		// 关键契约：叠加注入不得让遗留城镇场景被识别为「已装载内容包」
		if (Registry->HasLoadedContentPack())
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL C1] ApplyContentOverlay 错误翻转了 HasLoadedContentPack 状态"));
			return false;
		}

		const TArray<FCWContentSavePOI>& Landmarks = Registry->GetSaveLandmarks();
		if (Landmarks.Num() != 5)
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL C2] TownSandbox SaveLandmarks 数量应为 5，实为 %d"), Landmarks.Num());
			return false;
		}

		// 行为等价：原硬编码地标「北门哨卡 (800,0,100) r=650」迁移后数值不变
		const FCWContentSavePOI* NorthGate = Landmarks.FindByPredicate(
			[](const FCWContentSavePOI& POI) { return POI.DisplayName == TEXT("北门哨卡"); });
		if (!NorthGate ||
			!FMath::IsNearlyEqual(NorthGate->Radius, 650.0f, 0.01f) ||
			!FVector::PointsAreNear(NorthGate->Center, FVector(800.0f, 0.0f, 100.0f), 0.01f))
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL C3] 北门哨卡地标未按原硬编码等价迁移 (Center/Radius 不符)"));
			return false;
		}

		const FString AtNorthGate = SaveManager->ResolveLocationName(FVector(800.0f, 0.0f, 100.0f));
		if (AtNorthGate != TEXT("北门哨卡"))
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL C4] 城镇地名解析错误: 期望「北门哨卡」实为「%s」"), *AtNorthGate);
			return false;
		}

		if (!CWBenchmarkI18nDetail::CheckRequiredKeys(Registry, TEXT("TownSandbox")))
		{
			return false;
		}

		// 城镇派系能力位：守备队权威、平民/商户/走私客非权威
		if (!Registry->IsAuthorityRole(FName(TEXT("Faction.Guard"))) ||
			Registry->IsAuthorityRole(FName(TEXT("Faction.Citizen"))) ||
			Registry->IsAuthorityRole(FName(TEXT("Faction.Merchant"))) ||
			Registry->IsAuthorityRole(FName(TEXT("Faction.Smuggler"))))
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL C5] 城镇派系权威能力位判定错误"));
			return false;
		}

		// 受保护阶级（赏金结构化判定的数据来源）
		const FCWContentFactionSpec* GuardFaction = Registry->FindFactionSpec(FName(TEXT("Faction.Guard")));
		const FCWContentFactionSpec* SmugglerFaction = Registry->FindFactionSpec(FName(TEXT("Faction.Smuggler")));
		if (!GuardFaction || !GuardFaction->bProtectedClass || GuardFaction->AssaultBounty != 40 ||
			!SmugglerFaction || SmugglerFaction->bProtectedClass)
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP10 FAIL C6] ProtectedClass / AssaultBounty 配置不符合预期"));
			return false;
		}

		UE_LOG(LogCWDev, Display, TEXT("  ✔ C. TownSandbox: Landmarks=5 | 北门哨卡解析=%s | 叠加不翻转包状态 | ProtectedClass 判定 PASS"),
			*AtNorthGate);
	}

	const FString SavedDir = FPaths::ProjectSavedDir() / TEXT("TheCovertWeb");
	IFileManager::Get().MakeDirectory(*SavedDir, true);
	FFileHelper::SaveStringToFile(
		TEXT("{\n  \"Scenario\": \"wp10_i18n\",\n  \"Status\": \"PASS\",\n  \"WP10_ContentDrivenTextAndAuthority\": true\n}\n"),
		*(SavedDir / TEXT("Regression_Summary_WP10.json")));

	UE_LOG(LogCWDev, Display, TEXT("   WP-10 CONTENT-DRIVEN TEXT & AUTHORITY RESULT: [PASS]"));
	return true;
}

#endif // !UE_BUILD_SHIPPING
