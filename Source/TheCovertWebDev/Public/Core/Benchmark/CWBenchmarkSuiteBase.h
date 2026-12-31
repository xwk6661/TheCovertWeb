// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWGameplayTypes.h"
#include "TheCovertWebDevModule.h"
#include "Character/CWCharacter.h"
#include "Character/CWNPCCharacter.h"
#include "Dialogue/CWDialogueSession.h"
#include "Dialogue/CWDialogueTypes.h"
#include "Interaction/CWInteractableActor.h"
#include "Interaction/CWWorldActionService.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "EngineUtils.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"

struct FCWBenchmarkCaseResult
{
	FString CaseID;
	bool bPassed = false;
	double ElapsedMs = 0.0;
	FString Detail;
};

struct FCWBenchmarkSuiteReport
{
	FString Scenario;
	TArray<FCWBenchmarkCaseResult> Cases;

	void RecordCase(const FString& InCaseID, bool bPassed, double ElapsedMs, const FString& InDetail = TEXT(""))
	{
		FCWBenchmarkCaseResult Entry;
		Entry.CaseID = InCaseID;
		Entry.bPassed = bPassed;
		Entry.ElapsedMs = ElapsedMs;
		Entry.Detail = InDetail;
		Cases.Add(MoveTemp(Entry));

		if (bPassed)
		{
			UE_LOG(LogCWDev, Display, TEXT("  [PASS] %s (%.1f ms) %s"), *InCaseID, ElapsedMs, *InDetail);
		}
		else
		{
			UE_LOG(LogCWDev, Error, TEXT("  [FAIL] %s (%.1f ms) %s"), *InCaseID, ElapsedMs, *InDetail);
		}
	}

	template <typename FuncType>
	bool RunCase(const TCHAR* CaseID, FuncType&& Body)
	{
		const double StartSec = FPlatformTime::Seconds();
		FString Detail;
		const bool bOk = Body(Detail);
		const double ElapsedMs = (FPlatformTime::Seconds() - StartSec) * 1000.0;
		RecordCase(CaseID, bOk, ElapsedMs, Detail);
		return bOk;
	}

	int32 PassedCount() const
	{
		int32 Count = 0;
		for (const FCWBenchmarkCaseResult& C : Cases)
		{
			if (C.bPassed) { ++Count; }
		}
		return Count;
	}

	bool AllPassed() const
	{
		return Cases.Num() > 0 && PassedCount() == Cases.Num();
	}

	static FString EscapeJson(const FString& In)
	{
		FString Out = In;
		Out.ReplaceInline(TEXT("\\"), TEXT("\\\\"));
		Out.ReplaceInline(TEXT("\""), TEXT("\\\""));
		Out.ReplaceInline(TEXT("\r"), TEXT(""));
		Out.ReplaceInline(TEXT("\n"), TEXT(" "));
		return Out;
	}

	FString ToJson(const FString& SummaryKey) const
	{
		const bool bPass = AllPassed();
		FString Json = FString::Printf(
			TEXT("{\n  \"Scenario\": \"%s\",\n  \"Status\": \"%s\",\n  \"%s\": %s,\n  \"Passed\": %d,\n  \"Total\": %d,\n  \"Cases\": [\n"),
			*EscapeJson(Scenario),
			bPass ? TEXT("ALL_PASS") : TEXT("FAIL"),
			*EscapeJson(SummaryKey),
			bPass ? TEXT("true") : TEXT("false"),
			PassedCount(),
			Cases.Num());

		for (int32 i = 0; i < Cases.Num(); ++i)
		{
			const FCWBenchmarkCaseResult& C = Cases[i];
			Json += FString::Printf(
				TEXT("    {\"CaseID\": \"%s\", \"Passed\": %s, \"ElapsedMs\": %.2f, \"Detail\": \"%s\"}%s\n"),
				*EscapeJson(C.CaseID),
				C.bPassed ? TEXT("true") : TEXT("false"),
				C.ElapsedMs,
				*EscapeJson(C.Detail),
				(i + 1 < Cases.Num()) ? TEXT(",") : TEXT(""));
		}
		Json += TEXT("  ]\n}\n");
		return Json;
	}
};

struct FCWContentPackTestHarness
{
	UWorld* World = nullptr;
	ACWGameModeBase* Owner = nullptr;
	ACWCharacter* PlayerChar = nullptr;
	bool bSpawnedTempPlayer = false;

	bool SetupPack(UWorld* InWorld, ACWGameModeBase* InOwner, const TCHAR* PackRelativePath)
	{
		World = InWorld;
		Owner = InOwner;
		if (!World || !Owner)
		{
			return false;
		}
		Owner->SetupContentPackScene(PackRelativePath);
		EnsurePlayer();
		return Owner->WorldState != nullptr && Owner->WorldSimulation != nullptr;
	}

	ACWCharacter* EnsurePlayer()
	{
		if (!World) { return nullptr; }
		PlayerChar = Cast<ACWCharacter>(UGameplayStatics::GetPlayerPawn(World, 0));
		if (!PlayerChar)
		{
			FActorSpawnParameters P;
			P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			PlayerChar = World->SpawnActor<ACWCharacter>(
				ACWCharacter::StaticClass(), FVector(0.f, 0.f, 92.f), FRotator::ZeroRotator, P);
			if (PlayerChar)
			{
				if (APlayerController* PC = World->GetFirstPlayerController())
				{
					PC->Possess(PlayerChar);
				}
				bSpawnedTempPlayer = true;
			}
		}
		return PlayerChar;
	}

	UCWWorldState* WS() const { return Owner ? Owner->WorldState : nullptr; }
	UCWWorldSimulation* Sim() const { return Owner ? Owner->WorldSimulation : nullptr; }
	const UCWContentRegistrySubsystem* Reg() const { return World ? UCWContentRegistrySubsystem::Get(World) : nullptr; }
	UCWQuestWebSubsystem* QuestWeb() const { return World ? UCWQuestWebSubsystem::Get(World) : nullptr; }

	ACWNPCCharacter* FindNPC(FName NPCID) const
	{
		if (!World) { return nullptr; }
		for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
		{
			if ((*It)->NPCID == NPCID) { return *It; }
		}
		return nullptr;
	}

	ACWInteractableActor* FindProp(FName PropID) const
	{
		if (!World) { return nullptr; }
		for (TActorIterator<ACWInteractableActor> It(World); It; ++It)
		{
			if ((*It)->InteractableID == PropID) { return *It; }
		}
		return nullptr;
	}

	void GivePlayerItem(FName ItemID, int32 Count, float Weight = 0.2f, int32 Value = 20) const
	{
		if (UCWWorldSimulation* S = Sim())
		{
			S->AddItemStack(
				FName(TEXT("Player_Inventory")),
				FCWItemStack(ItemID, Count, false, FName(TEXT("Player")), Weight, Value));
		}
	}

	bool RunDialogueChoice(ACWNPCCharacter* Target, FName ChoiceID, FString& OutLine) const
	{
		if (!Target || !PlayerChar) { return false; }
		if (!Target->DialogueSession)
		{
			Target->InitializeDialogue();
		}
		Target->DialogueSession->StartSession(Target, PlayerChar);
		const TArray<FCWDialogueChoice> RootChoices = Target->DialogueSession->GetAvailableChoices();
		int32 SubmenuIdx = INDEX_NONE;
		TArray<int32> TopicIndices;
		for (int32 i = 0; i < RootChoices.Num(); ++i)
		{
			if (RootChoices[i].ChoiceID == ChoiceID)
			{
				const bool bOk = Target->DialogueSession->ChooseOption(i);
				OutLine = Target->DialogueSession->GetCurrentDialogueFullText();
				return bOk;
			}
			if (RootChoices[i].ChoiceID == UCWDialogueSession::SubmenuEvidenceActionsID)
			{
				SubmenuIdx = i;
			}
			else if (RootChoices[i].bIsSubmenuNavigation && RootChoices[i].ChoiceID.ToString().StartsWith(TEXT("Topic_")))
			{
				TopicIndices.Add(i);
			}
		}
		// 抽屉 2 话题目录展开查找
		for (int32 TopicIdx : TopicIndices)
		{
			Target->DialogueSession->ReturnToRootMenu();
			if (Target->DialogueSession->ChooseOption(TopicIdx))
			{
				const TArray<FCWDialogueChoice> TopicChoices = Target->DialogueSession->GetAvailableChoices();
				for (int32 k = 0; k < TopicChoices.Num(); ++k)
				{
					if (TopicChoices[k].ChoiceID == ChoiceID)
					{
						const bool bOk = Target->DialogueSession->ChooseOption(k);
						OutLine = Target->DialogueSession->GetCurrentDialogueFullText();
						return bOk;
					}
				}
			}
		}
		Target->DialogueSession->ReturnToRootMenu();
		if (SubmenuIdx != INDEX_NONE && Target->DialogueSession->ChooseOption(SubmenuIdx))
		{
			const TArray<FCWDialogueChoice> SubChoices = Target->DialogueSession->GetAvailableChoices();
			for (int32 j = 0; j < SubChoices.Num(); ++j)
			{
				if (SubChoices[j].ChoiceID == ChoiceID)
				{
					const bool bOk = Target->DialogueSession->ChooseOption(j);
					OutLine = Target->DialogueSession->GetCurrentDialogueFullText();
					return bOk;
				}
			}
		}
		OutLine.Empty();
		return false;
	}

	bool TriggerWorldAction(FName ActionTag, ACWNPCCharacter* TargetNPC) const
	{
		if (!World || !TargetNPC) { return false; }
		FString Msg;
		FLinearColor Col;
		float Dur = 0.0f;
		return UCWWorldActionService::HandleDialogueWorldEvent(
			World, ActionTag, TargetNPC, PlayerChar, NAME_None, Msg, Col, Dur);
	}

	static bool IsHookConsumed(const FCWQuestRuntimeState* QS, FName HookID)
	{
		if (!QS) { return false; }
		for (const FCWQuestObjectiveRecord& Obj : QS->Objectives)
		{
			for (const FCWDynamicInteractionHook& H : Obj.InteractionHooks)
			{
				if (H.HookID == HookID && H.bConsumed)
				{
					return true;
				}
			}
		}
		return false;
	}
};
