// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Simulation/CWWorldStateSerializer.h"
#include "Simulation/CWWorldState.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Dom/JsonObject.h"
#include "Misc/DateTime.h"
#include "Core/CWLog.h"

namespace
{
	TSharedRef<FJsonObject> SerializePredicateToJson(const FCWStructuredPredicate& P)
	{
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("Op"), static_cast<int32>(P.Op));
		Obj->SetStringField(TEXT("SubjectID"), P.SubjectID.ToString());
		Obj->SetStringField(TEXT("TargetID"), P.TargetID.ToString());
		Obj->SetStringField(TEXT("TagOrKey"), P.TagOrKey.ToString());
		Obj->SetStringField(TEXT("ExpectedValue"), P.ExpectedValue);
		Obj->SetNumberField(TEXT("Threshold"), P.Threshold);
		Obj->SetBoolField(TEXT("bNegate"), P.bNegate);
		return Obj;
	}

	bool DeserializePredicateFromJson(const TSharedPtr<FJsonObject>& Obj, FCWStructuredPredicate& OutP)
	{
		if (!Obj.IsValid())
		{
			return false;
		}
		int32 OpInt = 0;
		if (Obj->TryGetNumberField(TEXT("Op"), OpInt))
		{
			OutP.Op = static_cast<ECWPredicateOp>(OpInt);
		}
		FString Str;
		if (Obj->TryGetStringField(TEXT("SubjectID"), Str)) { OutP.SubjectID = FName(*Str); }
		if (Obj->TryGetStringField(TEXT("TargetID"), Str)) { OutP.TargetID = FName(*Str); }
		if (Obj->TryGetStringField(TEXT("TagOrKey"), Str)) { OutP.TagOrKey = FName(*Str); }
		Obj->TryGetStringField(TEXT("ExpectedValue"), OutP.ExpectedValue);
		Obj->TryGetNumberField(TEXT("Threshold"), OutP.Threshold);
		Obj->TryGetBoolField(TEXT("bNegate"), OutP.bNegate);
		return true;
	}

	/** @brief 封闭谓词数组（序列化完整还原三层记忆与情景证据） */
	TSharedRef<FJsonObject> SerializeMemoryRecordToJson(const FCWNPCMemoryRecord& R)
	{
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("MemoryID"), R.MemoryID.ToString());
		Obj->SetNumberField(TEXT("Tier"), static_cast<int32>(R.Tier));
		Obj->SetObjectField(TEXT("Predicate"), SerializePredicateToJson(R.Predicate));
		Obj->SetStringField(TEXT("Summary"), R.Summary);
		TArray<TSharedPtr<FJsonValue>> TagArr;
		for (const FName& T : R.ContextTags)
		{
			TagArr.Add(MakeShared<FJsonValueString>(T.ToString()));
		}
		Obj->SetArrayField(TEXT("ContextTags"), TagArr);
		Obj->SetStringField(TEXT("LinkedQuestID"), R.LinkedQuestID.ToString());
		Obj->SetStringField(TEXT("LinkedFactionID"), R.LinkedFactionID.ToString());
		Obj->SetNumberField(TEXT("InitialSalience"), R.InitialSalience);
		Obj->SetNumberField(TEXT("DecayRatePerGameHour"), R.DecayRatePerGameHour);
		Obj->SetNumberField(TEXT("Severity"), R.Severity);
		Obj->SetNumberField(TEXT("CreatedGameHours"), R.CreatedGameHours);
		Obj->SetStringField(TEXT("CreatedSeqID"), FString::Printf(TEXT("%lld"), R.CreatedSeqID));
		Obj->SetNumberField(TEXT("Source"), static_cast<int32>(R.Source));
		Obj->SetStringField(TEXT("SourceActorID"), R.SourceActorID.ToString());
		Obj->SetNumberField(TEXT("Confidence"), R.Confidence);
		Obj->SetNumberField(TEXT("StandingScore"), R.StandingScore);
		Obj->SetBoolField(TEXT("bSettled"), R.bSettled);
		return Obj;
	}

	bool DeserializeMemoryRecordFromJson(const TSharedPtr<FJsonObject>& Obj, FCWNPCMemoryRecord& OutR)
	{
		if (!Obj.IsValid())
		{
			return false;
		}
		FString S;
		if (Obj->TryGetStringField(TEXT("MemoryID"), S)) { OutR.MemoryID = FName(*S); }
		int32 IntVal = 0;
		if (Obj->TryGetNumberField(TEXT("Tier"), IntVal)) { OutR.Tier = static_cast<ECWNPCMemoryTier>(IntVal); }
		const TSharedPtr<FJsonObject>* PredObj = nullptr;
		if (Obj->TryGetObjectField(TEXT("Predicate"), PredObj) && PredObj)
		{
			DeserializePredicateFromJson(*PredObj, OutR.Predicate);
		}
		Obj->TryGetStringField(TEXT("Summary"), OutR.Summary);
		const TArray<TSharedPtr<FJsonValue>>* TagArr = nullptr;
		if (Obj->TryGetArrayField(TEXT("ContextTags"), TagArr) && TagArr)
		{
			for (const auto& V : *TagArr)
			{
				if (V.IsValid()) { OutR.ContextTags.Add(FName(*V->AsString())); }
			}
		}
		if (Obj->TryGetStringField(TEXT("LinkedQuestID"), S) && !S.Equals(TEXT("None"))) { OutR.LinkedQuestID = FName(*S); }
		if (Obj->TryGetStringField(TEXT("LinkedFactionID"), S) && !S.Equals(TEXT("None"))) { OutR.LinkedFactionID = FName(*S); }
		double NumVal = 0.0;
		if (Obj->TryGetNumberField(TEXT("InitialSalience"), NumVal)) { OutR.InitialSalience = static_cast<float>(NumVal); }
		if (Obj->TryGetNumberField(TEXT("DecayRatePerGameHour"), NumVal)) { OutR.DecayRatePerGameHour = static_cast<float>(NumVal); }
		Obj->TryGetNumberField(TEXT("Severity"), OutR.Severity);
		Obj->TryGetNumberField(TEXT("CreatedGameHours"), OutR.CreatedGameHours);
		if (Obj->TryGetStringField(TEXT("CreatedSeqID"), S)) { OutR.CreatedSeqID = FCString::Atoi64(*S); }
		if (Obj->TryGetNumberField(TEXT("Source"), IntVal)) { OutR.Source = static_cast<ECWBeliefSource>(IntVal); }
		if (Obj->TryGetStringField(TEXT("SourceActorID"), S) && !S.Equals(TEXT("None"))) { OutR.SourceActorID = FName(*S); }
		if (Obj->TryGetNumberField(TEXT("Confidence"), NumVal)) { OutR.Confidence = static_cast<float>(NumVal); }
		if (Obj->TryGetNumberField(TEXT("StandingScore"), NumVal)) { OutR.StandingScore = static_cast<float>(NumVal); }
		Obj->TryGetBoolField(TEXT("bSettled"), OutR.bSettled);
		return true;
	}

	TArray<TSharedPtr<FJsonValue>> SerializePredicateGroupsToJson(const TArray<FCWPredicateGroup>& Groups)
	{
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (const FCWPredicateGroup& Grp : Groups)
		{
			TSharedRef<FJsonObject> GrpObj = MakeShared<FJsonObject>();
			TArray<TSharedPtr<FJsonValue>> PredArr;
			for (const FCWStructuredPredicate& P : Grp.Predicates)
			{
				PredArr.Add(MakeShared<FJsonValueObject>(SerializePredicateToJson(P)));
			}
			GrpObj->SetArrayField(TEXT("Predicates"), PredArr);
			Arr.Add(MakeShared<FJsonValueObject>(GrpObj));
		}
		return Arr;
	}

	void DeserializePredicateGroupsFromJson(const TArray<TSharedPtr<FJsonValue>>* Arr, TArray<FCWPredicateGroup>& OutGroups)
	{
		OutGroups.Reset();
		if (!Arr)
		{
			return;
		}
		for (const TSharedPtr<FJsonValue>& Val : *Arr)
		{
			const TSharedPtr<FJsonObject> GrpObj = Val.IsValid() ? Val->AsObject() : nullptr;
			if (!GrpObj.IsValid())
			{
				continue;
			}
			FCWPredicateGroup Grp;
			const TArray<TSharedPtr<FJsonValue>>* PredArr = nullptr;
			if (GrpObj->TryGetArrayField(TEXT("Predicates"), PredArr) && PredArr)
			{
				for (const TSharedPtr<FJsonValue>& PVal : *PredArr)
				{
					FCWStructuredPredicate Pred;
					if (PVal.IsValid() && DeserializePredicateFromJson(PVal->AsObject(), Pred))
					{
						Grp.Predicates.Add(Pred);
					}
				}
			}
			OutGroups.Add(MoveTemp(Grp));
		}
	}

	TSharedRef<FJsonObject> SerializeSemanticEntryToJson(const FCWSemanticEntry& Entry)
	{
		TSharedRef<FJsonObject> FactObj = MakeShared<FJsonObject>();
		FactObj->SetStringField(TEXT("EntryID"), Entry.EntryID.ToString());
		FactObj->SetNumberField(TEXT("PayloadType"), static_cast<int32>(Entry.PayloadType));
		FactObj->SetStringField(TEXT("DisplayName"), Entry.DisplayName.ToString());
		FactObj->SetNumberField(TEXT("StackCount"), Entry.StackCount);
		FactObj->SetNumberField(TEXT("LeveragePower"), Entry.LeveragePower);
		FactObj->SetBoolField(TEXT("bConcealed"), Entry.bConcealed);
		FactObj->SetNumberField(TEXT("AuthenticityTag"), static_cast<int32>(Entry.AuthenticityTag));
		FactObj->SetNumberField(TEXT("PayloadForm"), static_cast<int32>(Entry.PayloadForm));
		if (Entry.QuestTag.IsValid())
		{
			FactObj->SetStringField(TEXT("QuestTag"), Entry.QuestTag.ToString());
		}

		TArray<TSharedPtr<FJsonValue>> NativeTagsArray;
		for (const FGameplayTag& Tag : Entry.NativeFuncTags)
		{
			NativeTagsArray.Add(MakeShared<FJsonValueString>(Tag.ToString()));
		}
		FactObj->SetArrayField(TEXT("NativeFuncTags"), NativeTagsArray);

		if (Entry.ForgeryFlawTag.IsValid())
		{
			FactObj->SetStringField(TEXT("ForgeryFlawTag"), Entry.ForgeryFlawTag.ToString());
		}

		TSharedRef<FJsonObject> TupleObj = MakeShared<FJsonObject>();
		if (Entry.AtomicTuple.CategoryTag.IsValid())
		{
			TupleObj->SetStringField(TEXT("CategoryTag"), Entry.AtomicTuple.CategoryTag.ToString());
		}
		TupleObj->SetStringField(TEXT("SubjectEntityID"), Entry.AtomicTuple.SubjectEntityID.ToString());
		if (Entry.AtomicTuple.ActionOrEffectTag.IsValid())
		{
			TupleObj->SetStringField(TEXT("ActionOrEffectTag"), Entry.AtomicTuple.ActionOrEffectTag.ToString());
		}
		TupleObj->SetStringField(TEXT("ObjectEntityID"), Entry.AtomicTuple.ObjectEntityID.ToString());
		if (Entry.AtomicTuple.StateOrAuthTag.IsValid())
		{
			TupleObj->SetStringField(TEXT("StateOrAuthTag"), Entry.AtomicTuple.StateOrAuthTag.ToString());
		}
		FactObj->SetObjectField(TEXT("AtomicTuple"), TupleObj);
		return FactObj;
	}

	bool DeserializeSemanticEntryFromJson(const TSharedPtr<FJsonObject>& FactObj, FName FallbackKey, FCWSemanticEntry& OutFact)
	{
		if (!FactObj.IsValid())
		{
			return false;
		}
		FString EntryIDStr;
		OutFact.EntryID = FactObj->TryGetStringField(TEXT("EntryID"), EntryIDStr) ? FName(*EntryIDStr) : FallbackKey;

		int32 IntVal = 0;
		if (FactObj->TryGetNumberField(TEXT("PayloadType"), IntVal)) { OutFact.PayloadType = static_cast<ECWPayloadType>(IntVal); }
		FString DispNameStr;
		if (FactObj->TryGetStringField(TEXT("DisplayName"), DispNameStr)) { OutFact.DisplayName = FText::FromString(DispNameStr); }
		FactObj->TryGetNumberField(TEXT("StackCount"), OutFact.StackCount);
		FactObj->TryGetNumberField(TEXT("LeveragePower"), OutFact.LeveragePower);
		FactObj->TryGetBoolField(TEXT("bConcealed"), OutFact.bConcealed);
		if (FactObj->TryGetNumberField(TEXT("AuthenticityTag"), IntVal)) { OutFact.AuthenticityTag = static_cast<ECWAuthenticityTag>(IntVal); }
		if (FactObj->TryGetNumberField(TEXT("PayloadForm"), IntVal)) { OutFact.PayloadForm = static_cast<ECWPayloadForm>(IntVal); }

		FString QuestTagStr;
		if (FactObj->TryGetStringField(TEXT("QuestTag"), QuestTagStr) && !QuestTagStr.IsEmpty())
		{
			OutFact.QuestTag = FGameplayTag::RequestGameplayTag(FName(*QuestTagStr), false);
		}
		const TArray<TSharedPtr<FJsonValue>>* NativeTagsArray = nullptr;
		if (FactObj->TryGetArrayField(TEXT("NativeFuncTags"), NativeTagsArray) && NativeTagsArray)
		{
			for (const auto& TagVal : *NativeTagsArray)
			{
				if (TagVal.IsValid())
				{
					const FString TStr = TagVal->AsString();
					if (!TStr.IsEmpty())
					{
						OutFact.NativeFuncTags.AddTag(FGameplayTag::RequestGameplayTag(FName(*TStr), false));
					}
				}
			}
		}
		FString FlawTagStr;
		if (FactObj->TryGetStringField(TEXT("ForgeryFlawTag"), FlawTagStr) && !FlawTagStr.IsEmpty())
		{
			OutFact.ForgeryFlawTag = FGameplayTag::RequestGameplayTag(FName(*FlawTagStr), false);
		}
		const TSharedPtr<FJsonObject>* TupleObj = nullptr;
		if (FactObj->TryGetObjectField(TEXT("AtomicTuple"), TupleObj) && TupleObj && (*TupleObj).IsValid())
		{
			FString CatStr, SubStr, ActStr, ObjStr, StateStr;
			if ((*TupleObj)->TryGetStringField(TEXT("CategoryTag"), CatStr) && !CatStr.IsEmpty())
			{
				OutFact.AtomicTuple.CategoryTag = FGameplayTag::RequestGameplayTag(FName(*CatStr), false);
			}
			if ((*TupleObj)->TryGetStringField(TEXT("SubjectEntityID"), SubStr)) { OutFact.AtomicTuple.SubjectEntityID = FName(*SubStr); }
			if ((*TupleObj)->TryGetStringField(TEXT("ActionOrEffectTag"), ActStr) && !ActStr.IsEmpty())
			{
				OutFact.AtomicTuple.ActionOrEffectTag = FGameplayTag::RequestGameplayTag(FName(*ActStr), false);
			}
			if ((*TupleObj)->TryGetStringField(TEXT("ObjectEntityID"), ObjStr)) { OutFact.AtomicTuple.ObjectEntityID = FName(*ObjStr); }
			if ((*TupleObj)->TryGetStringField(TEXT("StateOrAuthTag"), StateStr) && !StateStr.IsEmpty())
			{
				OutFact.AtomicTuple.StateOrAuthTag = FGameplayTag::RequestGameplayTag(FName(*StateStr), false);
			}
		}
		return true;
	}
}

bool UCWWorldStateSerializer::ExportDeltaSave(const UCWWorldState* State, FString& OutJsonString)
{
	if (!State)
	{
		return false;
	}

	TSharedRef<FJsonObject> RootObject = MakeShared<FJsonObject>();
	RootObject->SetNumberField(TEXT("SchemaVersion"), CurrentSchemaVersion);
	RootObject->SetNumberField(TEXT("SaveTimestamp"), static_cast<double>(FDateTime::UtcNow().ToUnixTimestamp()));
	RootObject->SetStringField(TEXT("SaveGameSeed"), FString::Printf(TEXT("%lld"), State->SaveGameSeed));
	RootObject->SetNumberField(TEXT("SaveGameSeed_Num"), static_cast<double>(State->SaveGameSeed));
	RootObject->SetStringField(TEXT("NextEventSeqID"), FString::Printf(TEXT("%lld"), State->NextEventSeqID));
	RootObject->SetStringField(TEXT("EarliestRetainedSeqID"), FString::Printf(TEXT("%lld"), State->EarliestRetainedSeqID));

	// 0. EventLog（保持序列水位线与历史事件窗口严格一致）
	TArray<TSharedPtr<FJsonValue>> EventLogArr;
	EventLogArr.Reserve(State->EventLog.Num());
	for (const FCWWorldEvent& Ev : State->EventLog)
	{
		TSharedRef<FJsonObject> EvObj = MakeShared<FJsonObject>();
		EvObj->SetStringField(TEXT("EventSeqID"), FString::Printf(TEXT("%lld"), Ev.EventSeqID));
		EvObj->SetNumberField(TEXT("Timestamp"), Ev.Timestamp);
		EvObj->SetStringField(TEXT("EventTag"), Ev.EventTag.GetTagName().ToString());
		EvObj->SetStringField(TEXT("InstigatorID"), Ev.InstigatorID.ToString());
		EvObj->SetStringField(TEXT("TargetID"), Ev.TargetID.ToString());
		EvObj->SetStringField(TEXT("PayloadJSON"), Ev.PayloadJSON);
		EvObj->SetBoolField(TEXT("bInstigatorUnidentified"), Ev.bInstigatorUnidentified);
		if (!Ev.FactionInstigator.IsNone())
		{
			EvObj->SetStringField(TEXT("FactionInstigator"), Ev.FactionInstigator.ToString());
		}
		EvObj->SetNumberField(TEXT("Visibility"), static_cast<int32>(Ev.Visibility));
		if (Ev.WitnessNPCIDs.Num() > 0)
		{
			TArray<TSharedPtr<FJsonValue>> WitArr;
			WitArr.Reserve(Ev.WitnessNPCIDs.Num());
			for (const FName& WId : Ev.WitnessNPCIDs)
			{
				WitArr.Add(MakeShared<FJsonValueString>(WId.ToString()));
			}
			EvObj->SetArrayField(TEXT("WitnessNPCIDs"), WitArr);
		}
		EventLogArr.Add(MakeShared<FJsonValueObject>(EvObj));
	}
	RootObject->SetArrayField(TEXT("EventLog"), EventLogArr);

	// 1. Containers
	TSharedRef<FJsonObject> ContainersObj = MakeShared<FJsonObject>();
	for (const auto& Pair : State->Containers)
	{
		TArray<TSharedPtr<FJsonValue>> StacksArray;
		for (const FCWItemStack& Stack : Pair.Value.Stacks)
		{
			TSharedRef<FJsonObject> StackObj = MakeShared<FJsonObject>();
			StackObj->SetStringField(TEXT("ItemID"), Stack.ItemID.ToString());
			StackObj->SetNumberField(TEXT("Count"), Stack.Count);
			StackObj->SetBoolField(TEXT("bIsStolen"), Stack.bIsStolen);
			StackObj->SetStringField(TEXT("OriginalOwnerID"), Stack.OriginalOwnerID.ToString());
			StackObj->SetNumberField(TEXT("UnitWeight"), Stack.UnitWeight);
			StackObj->SetNumberField(TEXT("UnitValue"), Stack.UnitValue);
			StackObj->SetBoolField(TEXT("bIsPlanted"), Stack.bIsPlanted);
			StackObj->SetBoolField(TEXT("bCanPlant"), Stack.bCanPlant);
			StacksArray.Add(MakeShared<FJsonValueObject>(StackObj));
		}
		ContainersObj->SetArrayField(Pair.Key.ToString(), StacksArray);
	}
	RootObject->SetObjectField(TEXT("Containers"), ContainersObj);

	// 2. BountyLedger
	TSharedRef<FJsonObject> BountyObj = MakeShared<FJsonObject>();
	for (const auto& Pair : State->BountyLedger)
	{
		BountyObj->SetNumberField(Pair.Key.ToString(), Pair.Value);
	}
	RootObject->SetObjectField(TEXT("BountyLedger"), BountyObj);

	// 3. ActorDeltas
	TArray<TSharedPtr<FJsonValue>> DeltasArray;
	for (const FCWActorDeltaRecord& Rec : State->ActorDeltas)
	{
		TSharedRef<FJsonObject> RecObj = MakeShared<FJsonObject>();
		RecObj->SetStringField(TEXT("ActorID"), Rec.ActorPersistentID.ToString());
		RecObj->SetBoolField(TEXT("bPickedUp"), Rec.bPickedUp);
		RecObj->SetBoolField(TEXT("bPositionModified"), Rec.bPositionModified);
		RecObj->SetNumberField(TEXT("LocX"), Rec.ModifiedLocation.X);
		RecObj->SetNumberField(TEXT("LocY"), Rec.ModifiedLocation.Y);
		RecObj->SetNumberField(TEXT("LocZ"), Rec.ModifiedLocation.Z);
		RecObj->SetNumberField(TEXT("Pitch"), Rec.ModifiedRotation.Pitch);
		RecObj->SetNumberField(TEXT("Yaw"), Rec.ModifiedRotation.Yaw);
		RecObj->SetNumberField(TEXT("Roll"), Rec.ModifiedRotation.Roll);
		DeltasArray.Add(MakeShared<FJsonValueObject>(RecObj));
	}
	RootObject->SetArrayField(TEXT("ActorDeltas"), DeltasArray);

	// 4. DeadEntities
	TArray<TSharedPtr<FJsonValue>> DeadArray;
	for (const FName& DeadID : State->DeadEntities)
	{
		DeadArray.Add(MakeShared<FJsonValueString>(DeadID.ToString()));
	}
	RootObject->SetArrayField(TEXT("DeadEntities"), DeadArray);

	// 5. GlobalFacts
	TSharedRef<FJsonObject> FactsObj = MakeShared<FJsonObject>();
	for (const auto& Pair : State->GlobalFacts)
	{
		FactsObj->SetObjectField(Pair.Key.ToString(), SerializeSemanticEntryToJson(Pair.Value));
	}
	RootObject->SetObjectField(TEXT("GlobalFacts"), FactsObj);

	// 6. EntityHealth
	TSharedRef<FJsonObject> HealthObj = MakeShared<FJsonObject>();
	for (const auto& Pair : State->EntityHealth)
	{
		HealthObj->SetNumberField(Pair.Key.ToString(), Pair.Value);
	}
	RootObject->SetObjectField(TEXT("EntityHealth"), HealthObj);

	// 7. WorldTruth, RelationMatrix, IsolatedNPCBeliefs
	TSharedRef<FJsonObject> TruthObj = MakeShared<FJsonObject>();
	for (const auto& Pair : State->WorldTruth)
	{
		TruthObj->SetStringField(Pair.Key.ToString(), Pair.Value);
	}
	RootObject->SetObjectField(TEXT("WorldTruth"), TruthObj);

	TSharedRef<FJsonObject> RelObj = MakeShared<FJsonObject>();
	for (const auto& Pair : State->RelationMatrix)
	{
		RelObj->SetNumberField(Pair.Key.ToString(), Pair.Value);
	}
	RootObject->SetObjectField(TEXT("RelationMatrix"), RelObj);

	TSharedRef<FJsonObject> IsolatedObj = MakeShared<FJsonObject>();
	for (const auto& SlicePair : State->IsolatedNPCBeliefs)
	{
		TArray<TSharedPtr<FJsonValue>> EntriesArr;
		for (const auto& EntryPair : SlicePair.Value.Entries)
		{
			TSharedRef<FJsonObject> EObj = MakeShared<FJsonObject>();
			EObj->SetStringField(TEXT("Key"), EntryPair.Value.Key.ToString());
			EObj->SetStringField(TEXT("Value"), EntryPair.Value.Value);
			EObj->SetNumberField(TEXT("Confidence"), EntryPair.Value.Confidence);
			EObj->SetNumberField(TEXT("Source"), static_cast<int32>(EntryPair.Value.Source));
			EObj->SetStringField(TEXT("SourceActorID"), EntryPair.Value.SourceActorID.ToString());
			EObj->SetStringField(TEXT("LastUpdatedSeqID"), FString::Printf(TEXT("%lld"), EntryPair.Value.LastUpdatedSeqID));
			EntriesArr.Add(MakeShared<FJsonValueObject>(EObj));
		}
		IsolatedObj->SetArrayField(SlicePair.Key.ToString(), EntriesArr);
	}
	RootObject->SetObjectField(TEXT("IsolatedNPCBeliefs"), IsolatedObj);

	// 8. v4.1 FactionLedger
	TSharedRef<FJsonObject> FactionObj = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> PlayerRepObj = MakeShared<FJsonObject>();
	for (const auto& Pair : State->FactionLedger.PlayerReputation)
	{
		PlayerRepObj->SetNumberField(Pair.Key.ToString(), Pair.Value);
	}
	TSharedRef<FJsonObject> FactionMatObj = MakeShared<FJsonObject>();
	for (const auto& Pair : State->FactionLedger.FactionMatrix)
	{
		FactionMatObj->SetNumberField(Pair.Key.ToString(), Pair.Value);
	}
	FactionObj->SetObjectField(TEXT("PlayerReputation"), PlayerRepObj);
	FactionObj->SetObjectField(TEXT("FactionMatrix"), FactionMatObj);
	RootObject->SetObjectField(TEXT("FactionLedger"), FactionObj);

	// 9. v4.1 ZoneStateLedger
	TSharedRef<FJsonObject> ZonesObj = MakeShared<FJsonObject>();
	for (const auto& Pair : State->ZoneStateLedger)
	{
		TSharedRef<FJsonObject> ZObj = MakeShared<FJsonObject>();
		ZObj->SetStringField(TEXT("ZoneID"), Pair.Value.ZoneID.ToString());
		ZObj->SetStringField(TEXT("ControllingFactionID"), Pair.Value.ControllingFactionID.ToString());
		ZObj->SetStringField(TEXT("AlertStateTag"), Pair.Value.AlertStateTag.ToString());
		TSharedRef<FJsonObject> FlagsObj = MakeShared<FJsonObject>();
		for (const auto& FPair : Pair.Value.ZoneFlags)
		{
			FlagsObj->SetStringField(FPair.Key.ToString(), FPair.Value);
		}
		ZObj->SetObjectField(TEXT("ZoneFlags"), FlagsObj);
		ZonesObj->SetObjectField(Pair.Key.ToString(), ZObj);
	}
	RootObject->SetObjectField(TEXT("ZoneStateLedger"), ZonesObj);

	// 10. v4.1 EntityStateFlags & SkillCheckResults
	TSharedRef<FJsonObject> EntFlagsObj = MakeShared<FJsonObject>();
	for (const auto& Pair : State->EntityStateFlags)
	{
		EntFlagsObj->SetStringField(Pair.Key.ToString(), Pair.Value);
	}
	RootObject->SetObjectField(TEXT("EntityStateFlags"), EntFlagsObj);

	TSharedRef<FJsonObject> SkillObj = MakeShared<FJsonObject>();
	for (const auto& Pair : State->SkillCheckResults)
	{
		SkillObj->SetBoolField(Pair.Key.ToString(), Pair.Value);
	}
	RootObject->SetObjectField(TEXT("SkillCheckResults"), SkillObj);

	// 11. v4.1 QuestWebLedger
	TSharedRef<FJsonObject> QuestsObj = MakeShared<FJsonObject>();
	for (const auto& QPair : State->QuestWebLedger)
	{
		const FCWQuestRuntimeState& Q = QPair.Value;
		TSharedRef<FJsonObject> QObj = MakeShared<FJsonObject>();
		QObj->SetStringField(TEXT("QuestID"), Q.QuestID.ToString());
		QObj->SetNumberField(TEXT("Lifecycle"), static_cast<int32>(Q.Lifecycle));
		QObj->SetNumberField(TEXT("QuestEpoch"), Q.QuestEpoch);
		QObj->SetStringField(TEXT("ResolutionOutcomeTag"), Q.ResolutionOutcomeTag.ToString());

		TArray<TSharedPtr<FJsonValue>> HistArr;
		for (const FString& H : Q.DecisionHistory)
		{
			HistArr.Add(MakeShared<FJsonValueString>(H));
		}
		QObj->SetArrayField(TEXT("DecisionHistory"), HistArr);

		TArray<TSharedPtr<FJsonValue>> ObjArr;
		for (const FCWQuestObjectiveRecord& Rec : Q.Objectives)
		{
			TSharedRef<FJsonObject> RecObj = MakeShared<FJsonObject>();
			RecObj->SetStringField(TEXT("ObjectiveID"), Rec.ObjectiveID.ToString());
			RecObj->SetStringField(TEXT("LogSummary"), Rec.LogSummary.ToString());
			RecObj->SetBoolField(TEXT("bIsDynamic"), Rec.bIsDynamic);
			RecObj->SetNumberField(TEXT("JumpablePolicy"), static_cast<int32>(Rec.JumpablePolicy));
			RecObj->SetNumberField(TEXT("State"), static_cast<int32>(Rec.State));
			RecObj->SetArrayField(TEXT("CompletionPredicateGroups"), SerializePredicateGroupsToJson(Rec.CompletionPredicateGroups));
			RecObj->SetArrayField(TEXT("InvalidationPredicateGroups"), SerializePredicateGroupsToJson(Rec.InvalidationPredicateGroups));

			TArray<TSharedPtr<FJsonValue>> HooksArr;
			for (const FCWDynamicInteractionHook& Hook : Rec.InteractionHooks)
			{
				TSharedRef<FJsonObject> HObj = MakeShared<FJsonObject>();
				HObj->SetStringField(TEXT("HookID"), Hook.HookID.ToString());
				HObj->SetStringField(TEXT("QuestID"), Hook.QuestID.ToString());
				HObj->SetStringField(TEXT("TargetNPCOrPropID"), Hook.TargetNPCOrPropID.ToString());
				HObj->SetStringField(TEXT("PlayerOptionLabel"), Hook.PlayerOptionLabel.ToString());
				HObj->SetStringField(TEXT("RequiredSkillName"), Hook.RequiredSkillName.ToString());
				HObj->SetNumberField(TEXT("SkillCheckDC"), Hook.SkillCheckDC);
				HObj->SetStringField(TEXT("RequiredItemOrFactID"), Hook.RequiredItemOrFactID.ToString());
				HObj->SetObjectField(TEXT("OnSelectEffectPredicate"), SerializePredicateToJson(Hook.OnSelectEffectPredicate));
				HObj->SetArrayField(TEXT("InvalidationPredicateGroups"), SerializePredicateGroupsToJson(Hook.InvalidationPredicateGroups));
				HObj->SetStringField(TEXT("ImmediateNPCReaction"), Hook.ImmediateNPCReaction.ToString());
				HObj->SetBoolField(TEXT("bOneShot"), Hook.bOneShot);
				HObj->SetBoolField(TEXT("bConsumed"), Hook.bConsumed);
				HooksArr.Add(MakeShared<FJsonValueObject>(HObj));
			}
			RecObj->SetArrayField(TEXT("InteractionHooks"), HooksArr);

			TArray<TSharedPtr<FJsonValue>> DefaultFactsArr;
			for (const FCWSemanticEntry& DF : Rec.OnSkippedDefaultFacts)
			{
				DefaultFactsArr.Add(MakeShared<FJsonValueObject>(SerializeSemanticEntryToJson(DF)));
			}
			RecObj->SetArrayField(TEXT("OnSkippedDefaultFacts"), DefaultFactsArr);

			ObjArr.Add(MakeShared<FJsonValueObject>(RecObj));
		}
		QObj->SetArrayField(TEXT("Objectives"), ObjArr);
		QuestsObj->SetObjectField(QPair.Key.ToString(), QObj);
	}
	RootObject->SetObjectField(TEXT("QuestWebLedger"), QuestsObj);

	// 12. WP-06 NPCMemoryBanks (三层记忆与封闭谓词)
	TSharedRef<FJsonObject> MemBanksObj = MakeShared<FJsonObject>();
	for (const auto& MemPair : State->NPCMemoryBanks)
	{
		const FCWNPCMemoryBankSnapshot& Bank = MemPair.Value;
		TSharedRef<FJsonObject> BankObj = MakeShared<FJsonObject>();
		auto FillMemArr = [](const TArray<FCWNPCMemoryRecord>& List) -> TArray<TSharedPtr<FJsonValue>>
		{
			TArray<TSharedPtr<FJsonValue>> OutArr;
			for (const FCWNPCMemoryRecord& R : List)
			{
				OutArr.Add(MakeShared<FJsonValueObject>(SerializeMemoryRecordToJson(R)));
			}
			return OutArr;
		};
		BankObj->SetArrayField(TEXT("WorkingMemories"), FillMemArr(Bank.WorkingMemories));
		BankObj->SetArrayField(TEXT("EpisodicMemories"), FillMemArr(Bank.EpisodicMemories));
		BankObj->SetArrayField(TEXT("SemanticMemories"), FillMemArr(Bank.SemanticMemories));
		MemBanksObj->SetObjectField(MemPair.Key.ToString(), BankObj);
	}
	RootObject->SetObjectField(TEXT("NPCMemoryBanks"), MemBanksObj);

	// 13. v2 独立玩家认知切片 (PlayerKnowledge)
	TArray<TSharedPtr<FJsonValue>> PlayerKnowledgeArr;
	for (const auto& PKPair : State->PlayerKnowledge.Entries)
	{
		const FCWPlayerKnowledgeEntry& E = PKPair.Value;
		TSharedRef<FJsonObject> PKObj = MakeShared<FJsonObject>();
		PKObj->SetStringField(TEXT("FactKey"), E.FactKey.ToString());
		PKObj->SetStringField(TEXT("Summary"), E.Summary);
		PKObj->SetNumberField(TEXT("SourceType"), static_cast<int32>(E.SourceType));
		PKObj->SetStringField(TEXT("SourceEntityID"), E.SourceEntityID.ToString());
		TArray<TSharedPtr<FJsonValue>> AnchorArr;
		for (const FName& AnchorID : E.AnchorEntityIDs)
		{
			AnchorArr.Add(MakeShared<FJsonValueString>(AnchorID.ToString()));
		}
		PKObj->SetArrayField(TEXT("AnchorEntityIDs"), AnchorArr);
		PKObj->SetNumberField(TEXT("State"), static_cast<int32>(E.State));
		PKObj->SetStringField(TEXT("FirstAcquiredSeqID"), FString::Printf(TEXT("%lld"), E.FirstAcquiredSeqID));
		PKObj->SetStringField(TEXT("LastUpdatedSeqID"), FString::Printf(TEXT("%lld"), E.LastUpdatedSeqID));
		PlayerKnowledgeArr.Add(MakeShared<FJsonValueObject>(PKObj));
	}
	RootObject->SetArrayField(TEXT("PlayerKnowledge"), PlayerKnowledgeArr);

	// 14. v2 时间差目击传播队列 (PendingWitnessReports)
	TArray<TSharedPtr<FJsonValue>> WitnessRepArr;
	for (const FCWPendingWitnessReport& R : State->PendingWitnessReports)
	{
		TSharedRef<FJsonObject> RObj = MakeShared<FJsonObject>();
		RObj->SetStringField(TEXT("ReportID"), R.ReportID.ToString());
		RObj->SetStringField(TEXT("WitnessNPCID"), R.WitnessNPCID.ToString());
		RObj->SetStringField(TEXT("TargetFactionID"), R.TargetFactionID.ToString());
		TArray<TSharedPtr<FJsonValue>> TargetsArr;
		for (const FName& TgtID : R.TargetNPCIDs)
		{
			TargetsArr.Add(MakeShared<FJsonValueString>(TgtID.ToString()));
		}
		RObj->SetArrayField(TEXT("TargetNPCIDs"), TargetsArr);
		RObj->SetStringField(TEXT("EventTag"), R.EventTag.GetTagName().ToString());
		RObj->SetStringField(TEXT("EventSeqID"), FString::Printf(TEXT("%lld"), R.EventSeqID));
		RObj->SetStringField(TEXT("EventZoneID"), R.EventZoneID.ToString());
		RObj->SetStringField(TEXT("InstigatorID"), R.InstigatorID.ToString());
		RObj->SetStringField(TEXT("BeliefKey"), R.BeliefKey.ToString());
		RObj->SetStringField(TEXT("BeliefValue"), R.BeliefValue);
		RObj->SetNumberField(TEXT("ReadyWorldTime"), R.ReadyWorldTime);
		RObj->SetBoolField(TEXT("bCommitted"), R.bCommitted);
		WitnessRepArr.Add(MakeShared<FJsonValueObject>(RObj));
	}
	RootObject->SetArrayField(TEXT("PendingWitnessReports"), WitnessRepArr);

	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutJsonString);
	return FJsonSerializer::Serialize(RootObject, Writer);
}

struct FCWWorldStateImportStaging
{
	int64 TempSeed = 0;
	int64 TempNextSeqID = 1;
	bool bHasNextSeq = false;
	int64 TempEarliestSeq = 1;
	bool bHasEarliestSeq = false;
	TMap<FName, FCWItemStackContainer> TempContainers;
	TMap<FName, int32> TempBounty;
	TArray<FCWActorDeltaRecord> TempDeltas;
	TSet<FName> TempDead;
	TMap<FName, FCWSemanticEntry> TempFacts;
	TMap<FName, float> TempHealth;
	TMap<FName, FString> TempTruth;
	TMap<FName, int32> TempRelations;
	TMap<FName, FCWBeliefSlice> TempIsolatedBeliefs;
	TMap<FName, FCWFactionLedgerRecord> TempFactionLedger;
	TMap<FName, FCWZoneStateRecord> TempZones;
	TMap<FName, FString> TempEntityFlags;
	TMap<FName, bool> TempSkillChecks;
	TMap<FName, FCWQuestRuntimeState> TempQuests;
	TMap<FName, FCWNPCMemoryBankSnapshot> TempMemoryBanks;
	TArray<FCWPlayerKnowledgeEntry> TempPlayerKnowledge;
	TArray<FCWPendingWitnessReport> TempPendingWitnessReports;
};

void UCWWorldStateSerializer::ParseCoreLedgersFromJson(
	const TSharedPtr<FJsonObject>& RootObject, FCWWorldStateImportStaging& S)
{
	const TSharedPtr<FJsonObject>* ContainersObj = nullptr;
	if (RootObject->TryGetObjectField(TEXT("Containers"), ContainersObj) && ContainersObj && (*ContainersObj).IsValid())
	{
		bHasContainers = true;
		for (const auto& Pair : (*ContainersObj)->Values)
		{
			FCWItemStackContainer& NewContainer = S.TempContainers.FindOrAdd(FName(*Pair.Key));
			const TArray<TSharedPtr<FJsonValue>>* StacksArray = nullptr;
			if (Pair.Value->TryGetArray(StacksArray) && StacksArray)
			{
				for (const TSharedPtr<FJsonValue>& Val : *StacksArray)
				{
					const TSharedPtr<FJsonObject> StackObj = Val.IsValid() ? Val->AsObject() : nullptr;
					if (!StackObj.IsValid()) { continue; }
					FCWItemStack Stack;
					FString Str;
					if (StackObj->TryGetStringField(TEXT("ItemID"), Str)) { Stack.ItemID = FName(*Str); }
					StackObj->TryGetNumberField(TEXT("Count"), Stack.Count);
					StackObj->TryGetBoolField(TEXT("bIsStolen"), Stack.bIsStolen);
					if (StackObj->TryGetStringField(TEXT("OriginalOwnerID"), Str)) { Stack.OriginalOwnerID = FName(*Str); }
					double WeightVal = 0.0;
					if (StackObj->TryGetNumberField(TEXT("UnitWeight"), WeightVal)) { Stack.UnitWeight = static_cast<float>(WeightVal); }
					StackObj->TryGetNumberField(TEXT("UnitValue"), Stack.UnitValue);
					StackObj->TryGetBoolField(TEXT("bIsPlanted"), Stack.bIsPlanted);
					StackObj->TryGetBoolField(TEXT("bCanPlant"), Stack.bCanPlant);
					NewContainer.Stacks.Add(Stack);
				}
			}
		}
	}

	const TSharedPtr<FJsonObject>* BountyObj = nullptr;
	if (RootObject->TryGetObjectField(TEXT("BountyLedger"), BountyObj) && BountyObj && (*BountyObj).IsValid())
	{
		bHasBounty = true;
		for (const auto& Pair : (*BountyObj)->Values)
		{
			double BountyNum = 0.0;
			if (Pair.Value.IsValid() && Pair.Value->TryGetNumber(BountyNum))
			{
				S.TempBounty.Add(FName(*Pair.Key), static_cast<int32>(BountyNum));
			}
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* DeltasArray = nullptr;
	if (RootObject->TryGetArrayField(TEXT("ActorDeltas"), DeltasArray) && DeltasArray)
	{
		bHasDeltas = true;
		for (const auto& Val : *DeltasArray)
		{
			TSharedPtr<FJsonObject> RecObj = Val->AsObject();
			if (!RecObj.IsValid()) { continue; }
			FCWActorDeltaRecord Rec;
			FString ActorIDStr;
			if (RecObj->TryGetStringField(TEXT("ActorID"), ActorIDStr)) { Rec.ActorPersistentID = FName(*ActorIDStr); }
			RecObj->TryGetBoolField(TEXT("bPickedUp"), Rec.bPickedUp);
			RecObj->TryGetBoolField(TEXT("bPositionModified"), Rec.bPositionModified);
			RecObj->TryGetNumberField(TEXT("LocX"), Rec.ModifiedLocation.X);
			RecObj->TryGetNumberField(TEXT("LocY"), Rec.ModifiedLocation.Y);
			RecObj->TryGetNumberField(TEXT("LocZ"), Rec.ModifiedLocation.Z);
			RecObj->TryGetNumberField(TEXT("Pitch"), Rec.ModifiedRotation.Pitch);
			RecObj->TryGetNumberField(TEXT("Yaw"), Rec.ModifiedRotation.Yaw);
			RecObj->TryGetNumberField(TEXT("Roll"), Rec.ModifiedRotation.Roll);
			S.TempDeltas.Add(Rec);
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* DeadArray = nullptr;
	if (RootObject->TryGetArrayField(TEXT("DeadEntities"), DeadArray) && DeadArray)
	{
		bHasDead = true;
		for (const auto& Val : *DeadArray)
		{
			if (Val.IsValid()) { S.TempDead.Add(FName(*Val->AsString())); }
		}
	}

	const TSharedPtr<FJsonObject>* FactsObj = nullptr;
	if (RootObject->TryGetObjectField(TEXT("GlobalFacts"), FactsObj) && FactsObj && (*FactsObj).IsValid())
	{
		bHasFacts = true;
		for (const auto& Pair : (*FactsObj)->Values)
		{
			FCWSemanticEntry Fact;
			if (DeserializeSemanticEntryFromJson(Pair.Value->AsObject(), FName(*Pair.Key), Fact))
			{
				S.TempFacts.Add(Fact.EntryID, Fact);
			}
		}
	}

	const TSharedPtr<FJsonObject>* HealthObj = nullptr;
	if (RootObject->TryGetObjectField(TEXT("EntityHealth"), HealthObj) && HealthObj && (*HealthObj).IsValid())
	{
		bHasHealth = true;
		for (const auto& Pair : (*HealthObj)->Values)
		{
			double HealthVal = 100.0;
			if (Pair.Value.IsValid() && Pair.Value->TryGetNumber(HealthVal))
			{
				S.TempHealth.Add(FName(*Pair.Key), static_cast<float>(HealthVal));
			}
		}
	}

	const TSharedPtr<FJsonObject>* TruthObj = nullptr;
	if (RootObject->TryGetObjectField(TEXT("WorldTruth"), TruthObj) && TruthObj && (*TruthObj).IsValid())
	{
		bHasTruth = true;
		for (const auto& Pair : (*TruthObj)->Values)
		{
			if (Pair.Value.IsValid()) { S.TempTruth.Add(FName(*Pair.Key), Pair.Value->AsString()); }
		}
	}

	const TSharedPtr<FJsonObject>* RelObj = nullptr;
	if (RootObject->TryGetObjectField(TEXT("RelationMatrix"), RelObj) && RelObj && (*RelObj).IsValid())
	{
		bHasRelations = true;
		for (const auto& Pair : (*RelObj)->Values)
		{
			double RelNum = 0.0;
			if (Pair.Value.IsValid() && Pair.Value->TryGetNumber(RelNum))
			{
				S.TempRelations.Add(FName(*Pair.Key), static_cast<int32>(RelNum));
			}
		}
	}

}

void UCWWorldStateSerializer::ParseBeliefsAndFactionsFromJson(
	const TSharedPtr<FJsonObject>& RootObject, FCWWorldStateImportStaging& S)
{
	const TSharedPtr<FJsonObject>* IsolatedJsonObj = nullptr;
	if (RootObject->TryGetObjectField(TEXT("IsolatedNPCBeliefs"), IsolatedJsonObj) && IsolatedJsonObj && (*IsolatedJsonObj).IsValid())
	{
		bHasIsolatedBeliefs = true;
		for (const auto& SlicePair : (*IsolatedJsonObj)->Values)
		{
			const TArray<TSharedPtr<FJsonValue>>* EntriesArr = nullptr;
			if (!SlicePair.Value.IsValid() || !SlicePair.Value->TryGetArray(EntriesArr) || !EntriesArr) { continue; }
			FCWBeliefSlice Slice;
			for (const TSharedPtr<FJsonValue>& Val : *EntriesArr)
			{
				TSharedPtr<FJsonObject> EObj = Val->AsObject();
				if (!EObj.IsValid()) { continue; }
				FCWBeliefEntry Entry;
				FString KeyStr, SrcActorStr;
				if (EObj->TryGetStringField(TEXT("Key"), KeyStr)) { Entry.Key = FName(*KeyStr); }
				EObj->TryGetStringField(TEXT("Value"), Entry.Value);
				double ConfVal = 1.0;
				if (EObj->TryGetNumberField(TEXT("Confidence"), ConfVal)) { Entry.Confidence = static_cast<float>(ConfVal); }
				int32 SrcInt = 0;
				if (EObj->TryGetNumberField(TEXT("Source"), SrcInt)) { Entry.Source = static_cast<ECWBeliefSource>(SrcInt); }
				if (EObj->TryGetStringField(TEXT("SourceActorID"), SrcActorStr)) { Entry.SourceActorID = FName(*SrcActorStr); }
				FString LastSeqStr;
				double SeqNum = 0.0;
				if (EObj->TryGetStringField(TEXT("LastUpdatedSeqID"), LastSeqStr) && !LastSeqStr.IsEmpty())
				{
					Entry.LastUpdatedSeqID = FCString::Atoi64(*LastSeqStr);
				}
				else if (EObj->TryGetNumberField(TEXT("LastUpdatedSeqID"), SeqNum))
				{
					Entry.LastUpdatedSeqID = static_cast<int64>(SeqNum);
				}
				if (!Entry.Key.IsNone()) { Slice.Entries.Add(Entry.Key, Entry); }
			}
			S.TempIsolatedBeliefs.Add(FName(*SlicePair.Key), MoveTemp(Slice));
		}
	}

	const TSharedPtr<FJsonObject>* FactionObj = nullptr;
	if (RootObject->TryGetObjectField(TEXT("FactionLedger"), FactionObj) && FactionObj && (*FactionObj).IsValid())
	{
		bHasFactionLedger = true;
		const TSharedPtr<FJsonObject>* SubObj = nullptr;
		if ((*FactionObj)->TryGetObjectField(TEXT("PlayerReputation"), SubObj) && SubObj && (*SubObj).IsValid())
		{
			for (const auto& Pair : (*SubObj)->Values)
			{
				double Num = 0.0;
				if (Pair.Value.IsValid() && Pair.Value->TryGetNumber(Num))
				{
					S.TempFactionLedger.PlayerReputation.Add(FName(*Pair.Key), static_cast<int32>(Num));
				}
			}
		}
		if ((*FactionObj)->TryGetObjectField(TEXT("FactionMatrix"), SubObj) && SubObj && (*SubObj).IsValid())
		{
			for (const auto& Pair : (*SubObj)->Values)
			{
				double Num = 0.0;
				if (Pair.Value.IsValid() && Pair.Value->TryGetNumber(Num))
				{
					S.TempFactionLedger.FactionMatrix.Add(FName(*Pair.Key), static_cast<int32>(Num));
				}
			}
		}
	}

	const TSharedPtr<FJsonObject>* ZonesObj = nullptr;
	if (RootObject->TryGetObjectField(TEXT("ZoneStateLedger"), ZonesObj) && ZonesObj && (*ZonesObj).IsValid())
	{
		bHasZones = true;
		for (const auto& Pair : (*ZonesObj)->Values)
		{
			const TSharedPtr<FJsonObject> ZObj = Pair.Value->AsObject();
			if (!ZObj.IsValid()) { continue; }
			FCWZoneStateRecord Rec;
			FString Str;
			Rec.ZoneID = ZObj->TryGetStringField(TEXT("ZoneID"), Str) ? FName(*Str) : FName(*Pair.Key);
			if (ZObj->TryGetStringField(TEXT("ControllingFactionID"), Str)) { Rec.ControllingFactionID = FName(*Str); }
			if (ZObj->TryGetStringField(TEXT("AlertStateTag"), Str)) { Rec.AlertStateTag = FName(*Str); }
			const TSharedPtr<FJsonObject>* FlagsObj = nullptr;
			if (ZObj->TryGetObjectField(TEXT("ZoneFlags"), FlagsObj) && FlagsObj && (*FlagsObj).IsValid())
			{
				for (const auto& FPair : (*FlagsObj)->Values)
				{
					const FName FKey(*FPair.Key);
					if (FPair.Value.IsValid() && UCWWorldState::IsAllowedZoneFlagKey(FKey))
					{
						Rec.ZoneFlags.Add(FKey, FPair.Value->AsString());
					}
				}
			}
			S.TempZones.Add(Rec.ZoneID, MoveTemp(Rec));
		}
	}

	const TSharedPtr<FJsonObject>* EntFlagsObj = nullptr;
	if (RootObject->TryGetObjectField(TEXT("EntityStateFlags"), EntFlagsObj) && EntFlagsObj && (*EntFlagsObj).IsValid())
	{
		bHasEntityFlags = true;
		for (const auto& Pair : (*EntFlagsObj)->Values)
		{
			if (Pair.Value.IsValid()) { S.TempEntityFlags.Add(FName(*Pair.Key), Pair.Value->AsString()); }
		}
	}

	const TSharedPtr<FJsonObject>* SkillObj = nullptr;
	if (RootObject->TryGetObjectField(TEXT("SkillCheckResults"), SkillObj) && SkillObj && (*SkillObj).IsValid())
	{
		bHasSkillChecks = true;
		for (const auto& Pair : (*SkillObj)->Values)
		{
			bool bVal = false;
			if (Pair.Value.IsValid() && Pair.Value->TryGetBool(bVal))
			{
				S.TempSkillChecks.Add(FName(*Pair.Key), bVal);
			}
		}
	}

}

void UCWWorldStateSerializer::ParseQuestsAndMemoryFromJson(
	const TSharedPtr<FJsonObject>& RootObject, FCWWorldStateImportStaging& S)
{
	const TSharedPtr<FJsonObject>* QuestsObj = nullptr;
	if (RootObject->TryGetObjectField(TEXT("QuestWebLedger"), QuestsObj) && QuestsObj && (*QuestsObj).IsValid())
	{
		bHasQuests = true;
		for (const auto& QPair : (*QuestsObj)->Values)
		{
			const TSharedPtr<FJsonObject> QObj = QPair.Value->AsObject();
			if (!QObj.IsValid()) { continue; }
			FCWQuestRuntimeState Q;
			FString Str;
			Q.QuestID = QObj->TryGetStringField(TEXT("QuestID"), Str) ? FName(*Str) : FName(*QPair.Key);
			int32 IntVal = 0;
			if (QObj->TryGetNumberField(TEXT("Lifecycle"), IntVal)) { Q.Lifecycle = static_cast<ECWQuestLifecycle>(IntVal); }
			QObj->TryGetNumberField(TEXT("QuestEpoch"), Q.QuestEpoch);
			if (QObj->TryGetStringField(TEXT("ResolutionOutcomeTag"), Str)) { Q.ResolutionOutcomeTag = FName(*Str); }

			const TArray<TSharedPtr<FJsonValue>>* HistArr = nullptr;
			if (QObj->TryGetArrayField(TEXT("DecisionHistory"), HistArr) && HistArr)
			{
				for (const auto& HVal : *HistArr)
				{
					if (HVal.IsValid()) { Q.DecisionHistory.Add(HVal->AsString()); }
				}
			}

			const TArray<TSharedPtr<FJsonValue>>* ObjArr = nullptr;
			if (QObj->TryGetArrayField(TEXT("Objectives"), ObjArr) && ObjArr)
			{
				for (const auto& OVal : *ObjArr)
				{
					const TSharedPtr<FJsonObject> RecObj = OVal->AsObject();
					if (!RecObj.IsValid()) { continue; }
					FCWQuestObjectiveRecord Rec;
					if (RecObj->TryGetStringField(TEXT("ObjectiveID"), Str)) { Rec.ObjectiveID = FName(*Str); }
					if (RecObj->TryGetStringField(TEXT("LogSummary"), Str)) { Rec.LogSummary = FText::FromString(Str); }
					RecObj->TryGetBoolField(TEXT("bIsDynamic"), Rec.bIsDynamic);
					if (RecObj->TryGetNumberField(TEXT("JumpablePolicy"), IntVal)) { Rec.JumpablePolicy = static_cast<ECWJumpablePolicy>(IntVal); }
					if (RecObj->TryGetNumberField(TEXT("State"), IntVal)) { Rec.State = static_cast<ECWQuestObjectiveState>(IntVal); }

					const TArray<TSharedPtr<FJsonValue>>* GrpsArr = nullptr;
					if (RecObj->TryGetArrayField(TEXT("CompletionPredicateGroups"), GrpsArr))
					{
						DeserializePredicateGroupsFromJson(GrpsArr, Rec.CompletionPredicateGroups);
					}
					if (RecObj->TryGetArrayField(TEXT("InvalidationPredicateGroups"), GrpsArr))
					{
						DeserializePredicateGroupsFromJson(GrpsArr, Rec.InvalidationPredicateGroups);
					}

					const TArray<TSharedPtr<FJsonValue>>* HooksArr = nullptr;
					if (RecObj->TryGetArrayField(TEXT("InteractionHooks"), HooksArr) && HooksArr)
					{
						for (const auto& HVal : *HooksArr)
						{
							const TSharedPtr<FJsonObject> HObj = HVal->AsObject();
							if (!HObj.IsValid()) { continue; }
							FCWDynamicInteractionHook Hook;
							if (HObj->TryGetStringField(TEXT("HookID"), Str)) { Hook.HookID = FName(*Str); }
							if (HObj->TryGetStringField(TEXT("QuestID"), Str)) { Hook.QuestID = FName(*Str); }
							if (HObj->TryGetStringField(TEXT("TargetNPCOrPropID"), Str)) { Hook.TargetNPCOrPropID = FName(*Str); }
							if (HObj->TryGetStringField(TEXT("PlayerOptionLabel"), Str)) { Hook.PlayerOptionLabel = FText::FromString(Str); }
							if (HObj->TryGetStringField(TEXT("RequiredSkillName"), Str)) { Hook.RequiredSkillName = FName(*Str); }
							HObj->TryGetNumberField(TEXT("SkillCheckDC"), Hook.SkillCheckDC);
							if (HObj->TryGetStringField(TEXT("RequiredItemOrFactID"), Str)) { Hook.RequiredItemOrFactID = FName(*Str); }
							const TSharedPtr<FJsonObject>* EffectObj = nullptr;
							if (HObj->TryGetObjectField(TEXT("OnSelectEffectPredicate"), EffectObj) && EffectObj)
							{
								DeserializePredicateFromJson(*EffectObj, Hook.OnSelectEffectPredicate);
							}
							const TArray<TSharedPtr<FJsonValue>>* HInvArr = nullptr;
							if (HObj->TryGetArrayField(TEXT("InvalidationPredicateGroups"), HInvArr))
							{
								DeserializePredicateGroupsFromJson(HInvArr, Hook.InvalidationPredicateGroups);
							}
							if (HObj->TryGetStringField(TEXT("ImmediateNPCReaction"), Str)) { Hook.ImmediateNPCReaction = FText::FromString(Str); }
							HObj->TryGetBoolField(TEXT("bOneShot"), Hook.bOneShot);
							HObj->TryGetBoolField(TEXT("bConsumed"), Hook.bConsumed);
							Rec.InteractionHooks.Add(MoveTemp(Hook));
						}
					}

					const TArray<TSharedPtr<FJsonValue>>* DefaultFactsArr = nullptr;
					if (RecObj->TryGetArrayField(TEXT("OnSkippedDefaultFacts"), DefaultFactsArr) && DefaultFactsArr)
					{
						for (const auto& DFVal : *DefaultFactsArr)
						{
							FCWSemanticEntry DF;
							if (DeserializeSemanticEntryFromJson(DFVal->AsObject(), NAME_None, DF))
							{
								Rec.OnSkippedDefaultFacts.Add(MoveTemp(DF));
							}
						}
					}
					Q.Objectives.Add(MoveTemp(Rec));
				}
			}
			S.TempQuests.Add(Q.QuestID, MoveTemp(Q));
		}
	}

	const TSharedPtr<FJsonObject>* MemBanksJson = nullptr;
	if (RootObject->TryGetObjectField(TEXT("NPCMemoryBanks"), MemBanksJson) && MemBanksJson && (*MemBanksJson).IsValid())
	{
		bHasMemoryBanks = true;
		for (const auto& Pair : (*MemBanksJson)->Values)
		{
			const TSharedPtr<FJsonObject> BankObj = Pair.Value->AsObject();
			if (!BankObj.IsValid()) { continue; }
			FCWNPCMemoryBankSnapshot Bank;
			auto ReadMemArr = [&](const TCHAR* Key, TArray<FCWNPCMemoryRecord>& OutList)
			{
				const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
				if (BankObj->TryGetArrayField(Key, Arr) && Arr)
				{
					for (const auto& V : *Arr)
					{
						FCWNPCMemoryRecord R;
						if (V.IsValid() && DeserializeMemoryRecordFromJson(V->AsObject(), R))
						{
							OutList.Add(MoveTemp(R));
						}
					}
				}
			};
			ReadMemArr(TEXT("WorkingMemories"), Bank.WorkingMemories);
			ReadMemArr(TEXT("EpisodicMemories"), Bank.EpisodicMemories);
			ReadMemArr(TEXT("SemanticMemories"), Bank.SemanticMemories);
			S.TempMemoryBanks.Add(FName(*Pair.Key), MoveTemp(Bank));
		}
	}

}

void UCWWorldStateSerializer::ParseV2KnowledgeAndWitnessesFromJson(
	const TSharedPtr<FJsonObject>& RootObject, FCWWorldStateImportStaging& S)
{
	// 13. v2 PlayerKnowledge（缺键时 S.TempPlayerKnowledge 保持为空，原子提交时彻底 Reset 旧内存脏值）
	const TArray<TSharedPtr<FJsonValue>>* PlayerKnowledgeArr = nullptr;
	if (RootObject->TryGetArrayField(TEXT("PlayerKnowledge"), PlayerKnowledgeArr) && PlayerKnowledgeArr)
	{
		for (const TSharedPtr<FJsonValue>& Val : *PlayerKnowledgeArr)
		{
			const TSharedPtr<FJsonObject> PKObj = Val.IsValid() ? Val->AsObject() : nullptr;
			if (!PKObj.IsValid()) { continue; }
			FCWPlayerKnowledgeEntry Entry;
			FString Str;
			if (PKObj->TryGetStringField(TEXT("FactKey"), Str) && !Str.IsEmpty()) { Entry.FactKey = FName(*Str); }
			PKObj->TryGetStringField(TEXT("Summary"), Entry.Summary);
			int32 IntVal = 0;
			if (PKObj->TryGetNumberField(TEXT("SourceType"), IntVal)) { Entry.SourceType = static_cast<ECWBeliefSource>(IntVal); }
			if (PKObj->TryGetStringField(TEXT("SourceEntityID"), Str) && !Str.Equals(TEXT("None"))) { Entry.SourceEntityID = FName(*Str); }
			const TArray<TSharedPtr<FJsonValue>>* AnchorArr = nullptr;
			if (PKObj->TryGetArrayField(TEXT("AnchorEntityIDs"), AnchorArr) && AnchorArr)
			{
				for (const TSharedPtr<FJsonValue>& AVal : *AnchorArr)
				{
					if (AVal.IsValid())
					{
						const FName AId(*AVal->AsString());
						if (!AId.IsNone()) { Entry.AnchorEntityIDs.AddUnique(AId); }
					}
				}
			}
			if (PKObj->TryGetNumberField(TEXT("State"), IntVal)) { Entry.State = static_cast<ECWPlayerKnowledgeState>(IntVal); }
			if (PKObj->TryGetStringField(TEXT("FirstAcquiredSeqID"), Str) && !Str.IsEmpty()) { Entry.FirstAcquiredSeqID = FCString::Atoi64(*Str); }
			if (PKObj->TryGetStringField(TEXT("LastUpdatedSeqID"), Str) && !Str.IsEmpty()) { Entry.LastUpdatedSeqID = FCString::Atoi64(*Str); }
			if (!Entry.FactKey.IsNone())
			{
				S.TempPlayerKnowledge.Entries.Add(Entry.FactKey, MoveTemp(Entry));
			}
		}
	}

	// 14. v2 PendingWitnessReports（缺键时 S.TempPendingWitnessReports 保持为空，原子提交时彻底 Reset 旧内存脏值）
	const TArray<TSharedPtr<FJsonValue>>* WitnessRepArr = nullptr;
	if (RootObject->TryGetArrayField(TEXT("PendingWitnessReports"), WitnessRepArr) && WitnessRepArr)
	{
		for (const TSharedPtr<FJsonValue>& Val : *WitnessRepArr)
		{
			const TSharedPtr<FJsonObject> RObj = Val.IsValid() ? Val->AsObject() : nullptr;
			if (!RObj.IsValid()) { continue; }
			FCWPendingWitnessReport Rep;
			FString Str;
			if (RObj->TryGetStringField(TEXT("ReportID"), Str) && !Str.Equals(TEXT("None"))) { Rep.ReportID = FName(*Str); }
			if (RObj->TryGetStringField(TEXT("WitnessNPCID"), Str) && !Str.Equals(TEXT("None"))) { Rep.WitnessNPCID = FName(*Str); }
			if (RObj->TryGetStringField(TEXT("TargetFactionID"), Str) && !Str.Equals(TEXT("None"))) { Rep.TargetFactionID = FName(*Str); }
			const TArray<TSharedPtr<FJsonValue>>* TargetsArr = nullptr;
			if (RObj->TryGetArrayField(TEXT("TargetNPCIDs"), TargetsArr) && TargetsArr)
			{
				for (const TSharedPtr<FJsonValue>& TVal : *TargetsArr)
				{
					if (TVal.IsValid())
					{
						const FName TId(*TVal->AsString());
						if (!TId.IsNone()) { Rep.TargetNPCIDs.AddUnique(TId); }
					}
				}
			}
			if (RObj->TryGetStringField(TEXT("EventTag"), Str) && !Str.IsEmpty() && !Str.Equals(TEXT("None")))
			{
				Rep.EventTag = FGameplayTag::RequestGameplayTag(FName(*Str), false);
			}
			if (RObj->TryGetStringField(TEXT("EventSeqID"), Str) && !Str.IsEmpty()) { Rep.EventSeqID = FCString::Atoi64(*Str); }
			if (RObj->TryGetStringField(TEXT("EventZoneID"), Str) && !Str.Equals(TEXT("None"))) { Rep.EventZoneID = FName(*Str); }
			if (RObj->TryGetStringField(TEXT("InstigatorID"), Str) && !Str.Equals(TEXT("None"))) { Rep.InstigatorID = FName(*Str); }
			if (RObj->TryGetStringField(TEXT("BeliefKey"), Str) && !Str.Equals(TEXT("None"))) { Rep.BeliefKey = FName(*Str); }
			RObj->TryGetStringField(TEXT("BeliefValue"), Rep.BeliefValue);
			RObj->TryGetNumberField(TEXT("ReadyWorldTime"), Rep.ReadyWorldTime);
			RObj->TryGetBoolField(TEXT("bCommitted"), Rep.bCommitted);
			if (!Rep.WitnessNPCID.IsNone() && !Rep.BeliefKey.IsNone())
			{
				S.TempPendingWitnessReports.Add(MoveTemp(Rep));
			}
		}
	}

}

void UCWWorldStateSerializer::CommitStagedImport(
	UCWWorldState* State, const TSharedPtr<FJsonObject>& RootObject, FCWWorldStateImportStaging&& S)
{
	// 事务性原子提交至权威状态（所有账本段缺键一律显式 Reset，防读取旧存档残留当前内存脏数据）
	State->SaveGameSeed = S.TempSeed;
	State->NextEventSeqID = S.bHasNextSeq ? S.TempNextSeqID : 1;
	State->EarliestRetainedSeqID = S.bHasEarliestSeq ? S.TempEarliestSeq : 1;
	State->EventLog.Reset();
	const TArray<TSharedPtr<FJsonValue>>* LoadedEventLogArr = nullptr;
	if (RootObject->TryGetArrayField(TEXT("EventLog"), LoadedEventLogArr) && LoadedEventLogArr)
	{
		State->EventLog.Reserve(LoadedEventLogArr->Num());
		for (const TSharedPtr<FJsonValue>& Val : *LoadedEventLogArr)
		{
			TSharedPtr<FJsonObject> EvObj = Val.IsValid() ? Val->AsObject() : nullptr;
			if (!EvObj.IsValid()) { continue; }
			FCWWorldEvent Ev;
			FString EventSeqStr, TagStr, InstStr, TargStr, FactionInstStr;
			if (EvObj->TryGetStringField(TEXT("EventSeqID"), EventSeqStr)) { Ev.EventSeqID = FCString::Atoi64(*EventSeqStr); }
			EvObj->TryGetNumberField(TEXT("Timestamp"), Ev.Timestamp);
			if (EvObj->TryGetStringField(TEXT("EventTag"), TagStr) && !TagStr.IsEmpty())
			{
				Ev.EventTag = FGameplayTag::RequestGameplayTag(FName(*TagStr), false);
			}
			if (EvObj->TryGetStringField(TEXT("InstigatorID"), InstStr)) { Ev.InstigatorID = FName(*InstStr); }
			if (EvObj->TryGetStringField(TEXT("TargetID"), TargStr)) { Ev.TargetID = FName(*TargStr); }
			EvObj->TryGetStringField(TEXT("PayloadJSON"), Ev.PayloadJSON);
			EvObj->TryGetBoolField(TEXT("bInstigatorUnidentified"), Ev.bInstigatorUnidentified);
			if (EvObj->TryGetStringField(TEXT("FactionInstigator"), FactionInstStr) && !FactionInstStr.IsEmpty())
			{
				Ev.FactionInstigator = FName(*FactionInstStr);
			}
			int32 VisInt = 0;
			if (EvObj->TryGetNumberField(TEXT("Visibility"), VisInt))
			{
				Ev.Visibility = static_cast<ECWEventVisibility>(VisInt);
			}
			const TArray<TSharedPtr<FJsonValue>>* WitArr = nullptr;
			if (EvObj->TryGetArrayField(TEXT("WitnessNPCIDs"), WitArr) && WitArr)
			{
				for (const TSharedPtr<FJsonValue>& WVal : *WitArr)
				{
					if (WVal.IsValid())
					{
						const FName WId(*WVal->AsString());
						if (!WId.IsNone()) { Ev.WitnessNPCIDs.AddUnique(WId); }
					}
				}
			}
			State->EventLog.Add(MoveTemp(Ev));
		}
		if (State->EventLog.Num() > 0)
		{
			if (!S.bHasEarliestSeq)
			{
				State->EarliestRetainedSeqID = State->EventLog[0].EventSeqID;
			}
			if (!S.bHasNextSeq)
			{
				State->NextEventSeqID = FMath::Max<int64>(1, State->EventLog.Last().EventSeqID + 1);
			}
		}
	}
	else if (!S.bHasEarliestSeq)
	{
		State->EarliestRetainedSeqID = State->NextEventSeqID;
	}
	// 全量原子替换：存档缺键时对应 Temp* 为空容器，自动等价于 Reset()，彻底杜绝旧档/跨档残留脏状态
	(void)bHasContainers; (void)bHasBounty; (void)bHasDeltas; (void)bHasDead;
	(void)bHasFacts; (void)bHasHealth; (void)bHasTruth; (void)bHasRelations;
	(void)bHasIsolatedBeliefs; (void)bHasFactionLedger; (void)bHasZones;
	(void)bHasEntityFlags; (void)bHasSkillChecks; (void)bHasQuests; (void)bHasMemoryBanks;
	State->Containers = MoveTemp(S.TempContainers);
	State->BountyLedger = MoveTemp(S.TempBounty);
	State->ActorDeltas = MoveTemp(S.TempDeltas);
	State->DeadEntities = MoveTemp(S.TempDead);
	State->GlobalFacts = MoveTemp(S.TempFacts);
	State->EntityHealth = MoveTemp(S.TempHealth);
	State->WorldTruth = MoveTemp(S.TempTruth);
	State->RelationMatrix = MoveTemp(S.TempRelations);
	State->IsolatedNPCBeliefs = MoveTemp(S.TempIsolatedBeliefs);
	State->FactionLedger = MoveTemp(S.TempFactionLedger);
	State->ZoneStateLedger = MoveTemp(S.TempZones);
	State->EntityStateFlags = MoveTemp(S.TempEntityFlags);
	State->SkillCheckResults = MoveTemp(S.TempSkillChecks);
	State->QuestWebLedger = MoveTemp(S.TempQuests);
	State->NPCMemoryBanks = MoveTemp(S.TempMemoryBanks);
	State->PlayerKnowledge = MoveTemp(S.TempPlayerKnowledge);
	State->PendingWitnessReports = MoveTemp(S.TempPendingWitnessReports);

}

bool UCWWorldStateSerializer::ImportDeltaSave(UCWWorldState* State, const FString& InJsonString)
{
	if (!State || InJsonString.IsEmpty())
	{
		return false;
	}

	TSharedPtr<FJsonObject> RootObject;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(InJsonString);
	if (!FJsonSerializer::Deserialize(Reader, RootObject) || !RootObject.IsValid())
	{
		return false;
	}

	FCWWorldStateImportStaging S;
	S.TempSeed = State->SaveGameSeed;
	FString SeedStr;
	if (RootObject->TryGetStringField(TEXT("SaveGameSeed"), SeedStr))
	{
		S.TempSeed = FCString::Atoi64(*SeedStr);
	}
	else
	{
		double SeedVal = 0.0;
		if (RootObject->TryGetNumberField(TEXT("SaveGameSeed"), SeedVal) || RootObject->TryGetNumberField(TEXT("SaveGameSeed_Num"), SeedVal))
		{
			S.TempSeed = static_cast<int64>(SeedVal);
		}
	}

	S.TempNextSeqID = State->NextEventSeqID;
	S.bHasNextSeq = false;
	FString SeqStr;
	if (RootObject->TryGetStringField(TEXT("NextEventSeqID"), SeqStr) && !SeqStr.IsEmpty())
	{
		S.TempNextSeqID = FMath::Max<int64>(1, FCString::Atoi64(*SeqStr));
		S.bHasNextSeq = true;
	}
	else
	{
		double SeqNum = 0.0;
		if (RootObject->TryGetNumberField(TEXT("NextEventSeqID"), SeqNum) && SeqNum >= 1.0)
		{
			S.TempNextSeqID = static_cast<int64>(SeqNum);
			S.bHasNextSeq = true;
		}
	}

	S.TempEarliestSeq = State->EarliestRetainedSeqID;
	S.bHasEarliestSeq = false;
	FString EarliestStr;
	if (RootObject->TryGetStringField(TEXT("EarliestRetainedSeqID"), EarliestStr) && !EarliestStr.IsEmpty())
	{
		S.TempEarliestSeq = FMath::Max<int64>(1, FCString::Atoi64(*EarliestStr));
		S.bHasEarliestSeq = true;
	}

	FCWFactionLedger TempFactionLedger;
	FCWPlayerKnowledgeSlice TempPlayerKnowledge;

	bool bHasContainers = false, bHasBounty = false, bHasDeltas = false, bHasDead = false;
	bool bHasFacts = false, bHasHealth = false, bHasTruth = false, bHasRelations = false;
	bool bHasIsolatedBeliefs = false, bHasFactionLedger = false, bHasZones = false;
	bool bHasEntityFlags = false, bHasSkillChecks = false, bHasQuests = false, bHasMemoryBanks = false;


	ParseCoreLedgersFromJson(RootObject, S);
	ParseBeliefsAndFactionsFromJson(RootObject, S);
	ParseQuestsAndMemoryFromJson(RootObject, S);
	ParseV2KnowledgeAndWitnessesFromJson(RootObject, S);
	CommitStagedImport(State, RootObject, MoveTemp(S));
	return true;
}
