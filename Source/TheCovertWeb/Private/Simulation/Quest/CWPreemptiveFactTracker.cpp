// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "Character/CWNPCCharacter.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Core/CWLog.h"

UCWPreemptiveFactTracker::UCWPreemptiveFactTracker()
{
}

FCWSemanticEntry UCWPreemptiveFactTracker::SynthesizeFact(
	FName FactID,
	const FText& DisplayName,
	const FGameplayTag& CategoryTag,
	FName SubjectID,
	const FGameplayTag& ActionTag,
	FName ObjectID,
	const FGameplayTag& StateOrAuthTag,
	int32 LeveragePower)
{
	FCWSemanticEntry Fact;
	Fact.EntryID = FactID;
	Fact.DisplayName = DisplayName;
	Fact.PayloadType = ECWPayloadType::WorldFact;
	Fact.PayloadForm = ECWPayloadForm::EventFact;
	Fact.AuthenticityTag = ECWAuthenticityTag::Authentic;
	Fact.StackCount = 1;
	Fact.LeveragePower = LeveragePower;

	Fact.AtomicTuple.CategoryTag = CategoryTag;
	Fact.AtomicTuple.SubjectEntityID = SubjectID;
	Fact.AtomicTuple.ActionOrEffectTag = ActionTag;
	Fact.AtomicTuple.ObjectEntityID = ObjectID;
	Fact.AtomicTuple.StateOrAuthTag = StateOrAuthTag;

	return Fact;
}

void UCWPreemptiveFactTracker::PreviewTheftWitnessRisk(
	const UWorld* World,
	FName OriginalOwnerID,
	bool& bOutWitnessed,
	int32& OutEstimatedBounty,
	FString& OutOwnerDisplayName,
	TArray<ACWNPCCharacter*>* OutWitnesses)
{
	bOutWitnessed = false;
	OutEstimatedBounty = 0;
	OutOwnerDisplayName.Reset();
	if (OutWitnesses)
	{
		OutWitnesses->Reset();
	}
	if (!World || OriginalOwnerID.IsNone() || OriginalOwnerID == FName(TEXT("Player")) || OriginalOwnerID == FName(TEXT("Corpse_Messenger")))
	{
		return;
	}

	const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World);
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	if (Reg)
	{
		OutOwnerDisplayName = Reg->ResolveEntityDisplayName(OriginalOwnerID);
	}
	if (OutOwnerDisplayName.IsEmpty())
	{
		OutOwnerDisplayName = OriginalOwnerID.ToString();
	}

	const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
	if (!Spatial || !PlayerPawn)
	{
		return;
	}

	TArray<ACWNPCCharacter*> Nearby;
	Spatial->QueryNPCsInRadius(PlayerPawn->GetActorLocation(), 1200.0f, Nearby, true);
	const FCWContentFactionSpec* VictimFaction = Reg ? Reg->FindFactionOfEntity(OriginalOwnerID) : nullptr;
	const bool bVictimProtected = VictimFaction && VictimFaction->bProtectedClass;
	for (ACWNPCCharacter* W : Nearby)
	{
		if (!W || W->IsDead()) { continue; }
		const bool bIsOwner = (W->NPCID == OriginalOwnerID);
		const bool bSameFaction = Reg && VictimFaction && Reg->FindFactionOfEntity(W->NPCID) == VictimFaction;
		const bool bIsAuth = UCWContentRegistrySubsystem::IsAuthorityNPC(W);
		if (!bIsOwner && !bSameFaction && !bIsAuth) { continue; }
		if (OutWitnesses)
		{
			OutWitnesses->Add(W);
		}
		if (bIsAuth || bVictimProtected)
		{
			bOutWitnessed = true;
			OutEstimatedBounty = 20;
		}
	}
}

FCWSemanticEntry UCWPreemptiveFactTracker::CaptureTheftFact(
	UCWWorldSimulation* WorldSimulation,
	FName ItemID,
	FName OriginalOwnerID)
{
	const FString FactNameStr = FString::Printf(TEXT("窃取了%s的财物"), *OriginalOwnerID.ToString());
	const FName FactID = FName(*FString::Printf(TEXT("Fact_Theft_%s_%s"), *OriginalOwnerID.ToString(), *ItemID.ToString()));

	FCWSemanticEntry TheftFact = SynthesizeFact(
		FactID,
		FText::FromString(FactNameStr),
		FGameplayTag::RequestGameplayTag(FName(TEXT("Cat.Fact.Crime")), false),
		FName(TEXT("Player")),
		FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Crime.Theft")), false),
		OriginalOwnerID,
		FGameplayTag::RequestGameplayTag(FName(TEXT("Mod.Illicit")), false),
		20
	);

	if (WorldSimulation)
	{
		WorldSimulation->AddGlobalFact(TheftFact);
		UE_LOG(LogCW, Log, TEXT("[PreemptiveFactTracker] 单写者已捕获并注册盗窃事实: %s (受害者: %s)"),
			*FactID.ToString(), *OriginalOwnerID.ToString());

		// 若存在实体世界且失主/同派系/权威角色在场目击（12m 内），立即产生关系恶化、感知记录与保护阶层盗窃赏金
		if (UWorld* World = WorldSimulation->GetWorld())
		{
			bool bWitnessedBounty = false;
			int32 EstimatedBounty = 0;
			FString OwnerDisplayName;
			TArray<ACWNPCCharacter*> Witnesses;
			PreviewTheftWitnessRisk(World, OriginalOwnerID, bWitnessedBounty, EstimatedBounty, OwnerDisplayName, &Witnesses);
			for (ACWNPCCharacter* W : Witnesses)
			{
				if (!W || W->IsDead()) { continue; }
				WorldSimulation->ModifyRelation(W->NPCID, FName(TEXT("Player")), -15, false);
				if (UCWNPCCognitiveComponent* Cog = W->GetCognitiveComponent())
				{
					Cog->PushRecentPerceivedEvent(TEXT("亲眼目击玩家当面擅自取走他人财物"));
				}
			}
			if (bWitnessedBounty && EstimatedBounty > 0)
			{
				WorldSimulation->AddBounty(FName(TEXT("Player")), EstimatedBounty);
			}
		}
	}

	return TheftFact;
}

FCWSemanticEntry UCWPreemptiveFactTracker::CaptureEliminationFact(
	UCWWorldSimulation* WorldSimulation,
	FName TargetEntityID,
	const FText& TargetName)
{
	const FString FactNameStr = FString::Printf(TEXT("消灭了目标: %s"), *TargetName.ToString());
	const FName FactID = FName(*FString::Printf(TEXT("Fact_Eliminated_%s"), *TargetEntityID.ToString()));

	FCWSemanticEntry ElimFact = SynthesizeFact(
		FactID,
		FText::FromString(FactNameStr),
		FGameplayTag::RequestGameplayTag(FName(TEXT("Cat.Fact.Combat")), false),
		FName(TEXT("Player")),
		FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Combat.Eliminated")), false),
		TargetEntityID,
		FGameplayTag::RequestGameplayTag(FName(TEXT("Mod.Verified")), false),
		35
	);

	if (WorldSimulation)
	{
		WorldSimulation->AddGlobalFact(ElimFact);
		UE_LOG(LogCW, Log, TEXT("[PreemptiveFactTracker] 单写者已捕获并注册击杀事实: %s"), *FactID.ToString());
	}

	return ElimFact;
}

FCWSemanticEntry UCWPreemptiveFactTracker::CaptureBreakInFact(
	UCWWorldSimulation* WorldSimulation,
	FName ContainerID,
	const FText& ContainerName)
{
	const FString FactNameStr = FString::Printf(TEXT("成功破解并开启了%s"), *ContainerName.ToString());
	const FName FactID = FName(*FString::Printf(TEXT("Fact_Unlocked_%s"), *ContainerID.ToString()));

	FCWSemanticEntry BreakInFact = SynthesizeFact(
		FactID,
		FText::FromString(FactNameStr),
		FGameplayTag::RequestGameplayTag(FName(TEXT("Cat.Fact.Stealth")), false),
		FName(TEXT("Player")),
		FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Stealth.Unlocked")), false),
		ContainerID,
		FGameplayTag::RequestGameplayTag(FName(TEXT("Mod.Verified")), false),
		25
	);

	if (WorldSimulation)
	{
		WorldSimulation->AddGlobalFact(BreakInFact);
		UE_LOG(LogCW, Log, TEXT("[PreemptiveFactTracker] 单写者已捕获并注册潜入破解事实: %s"), *FactID.ToString());
	}

	return BreakInFact;
}
