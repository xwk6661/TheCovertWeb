// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Scene/CWSceneDefinitionDataAsset.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Core/CWLog.h"

namespace CWSceneDefJson
{
	static FVector ReadVector(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, const FVector& Fallback)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(Key, Arr) || !Arr || Arr->Num() < 3) { return Fallback; }
		if (!(*Arr)[0].IsValid() || !(*Arr)[1].IsValid() || !(*Arr)[2].IsValid()) { return Fallback; }
		return FVector((*Arr)[0]->AsNumber(), (*Arr)[1]->AsNumber(), (*Arr)[2]->AsNumber());
	}

	static FRotator ReadRotator(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, const FRotator& Fallback)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(Key, Arr) || !Arr || Arr->Num() < 3) { return Fallback; }
		if (!(*Arr)[0].IsValid() || !(*Arr)[1].IsValid() || !(*Arr)[2].IsValid()) { return Fallback; }
		return FRotator((*Arr)[0]->AsNumber(), (*Arr)[1]->AsNumber(), (*Arr)[2]->AsNumber());
	}

	static FVector2D ReadVector2D(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, const FVector2D& Fallback)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(Key, Arr) || !Arr || Arr->Num() < 2) { return Fallback; }
		if (!(*Arr)[0].IsValid() || !(*Arr)[1].IsValid()) { return Fallback; }
		return FVector2D((*Arr)[0]->AsNumber(), (*Arr)[1]->AsNumber());
	}

	static FLinearColor ReadColor(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, const FLinearColor& Fallback)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(Key, Arr) || !Arr || Arr->Num() < 3) { return Fallback; }
		if (!(*Arr)[0].IsValid() || !(*Arr)[1].IsValid() || !(*Arr)[2].IsValid()) { return Fallback; }
		const float A = (Arr->Num() >= 4 && (*Arr)[3].IsValid()) ? static_cast<float>((*Arr)[3]->AsNumber()) : 1.0f;
		return FLinearColor(static_cast<float>((*Arr)[0]->AsNumber()), static_cast<float>((*Arr)[1]->AsNumber()), static_cast<float>((*Arr)[2]->AsNumber()), A);
	}

	static FString ReadString(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, const FString& Fallback = FString())
	{
		FString Value;
		return (Obj.IsValid() && Obj->TryGetStringField(Key, Value)) ? Value : Fallback;
	}

	static bool ReadBool(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, bool bFallback)
	{
		bool bValue = bFallback;
		return (Obj.IsValid() && Obj->TryGetBoolField(Key, bValue)) ? bValue : bFallback;
	}

	static int32 ReadInt(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, int32 Fallback)
	{
		int32 Value = Fallback;
		return (Obj.IsValid() && Obj->TryGetNumberField(Key, Value)) ? Value : Fallback;
	}

	static float ReadFloat(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, float Fallback)
	{
		double Value = Fallback;
		return (Obj.IsValid() && Obj->TryGetNumberField(Key, Value)) ? static_cast<float>(Value) : Fallback;
	}

	static ECWInteractableType ReadInteractableType(const FString& Raw)
	{
		if (Raw.Equals(TEXT("Chest"), ESearchCase::IgnoreCase)) { return ECWInteractableType::Chest; }
		if (Raw.Equals(TEXT("NoticeBoard"), ESearchCase::IgnoreCase)) { return ECWInteractableType::NoticeBoard; }
		if (Raw.Equals(TEXT("Gate"), ESearchCase::IgnoreCase)) { return ECWInteractableType::Gate; }
		if (Raw.Equals(TEXT("Fireplace"), ESearchCase::IgnoreCase)) { return ECWInteractableType::Fireplace; }
		if (Raw.Equals(TEXT("Corpse"), ESearchCase::IgnoreCase)) { return ECWInteractableType::Corpse; }
		if (Raw.Equals(TEXT("WoodDoor"), ESearchCase::IgnoreCase)) { return ECWInteractableType::WoodDoor; }
		if (Raw.Equals(TEXT("VentHatch"), ESearchCase::IgnoreCase)) { return ECWInteractableType::VentHatch; }
		return ECWInteractableType::Generic;
	}

	static ECWPredicateOp ReadPredicateOp(const FString& Raw)
	{
		if (Raw.Equals(TEXT("EntityDead"), ESearchCase::IgnoreCase)) { return ECWPredicateOp::EntityDead; }
		if (Raw.Equals(TEXT("ContainerHasItem"), ESearchCase::IgnoreCase)) { return ECWPredicateOp::ContainerHasItem; }
		if (Raw.Equals(TEXT("ContainerHasTag"), ESearchCase::IgnoreCase)) { return ECWPredicateOp::ContainerHasTag; }
		if (Raw.Equals(TEXT("FactionRelationGE"), ESearchCase::IgnoreCase)) { return ECWPredicateOp::FactionRelationGE; }
		if (Raw.Equals(TEXT("FactionRelationLE"), ESearchCase::IgnoreCase)) { return ECWPredicateOp::FactionRelationLE; }
		if (Raw.Equals(TEXT("EntityRelationGE"), ESearchCase::IgnoreCase)) { return ECWPredicateOp::EntityRelationGE; }
		if (Raw.Equals(TEXT("NPCBeliefMatches"), ESearchCase::IgnoreCase)) { return ECWPredicateOp::NPCBeliefMatches; }
		if (Raw.Equals(TEXT("ZoneControlledBy"), ESearchCase::IgnoreCase)) { return ECWPredicateOp::ZoneControlledBy; }
		if (Raw.Equals(TEXT("ZoneFlagEquals"), ESearchCase::IgnoreCase)) { return ECWPredicateOp::ZoneFlagEquals; }
		if (Raw.Equals(TEXT("EntityStateEquals"), ESearchCase::IgnoreCase)) { return ECWPredicateOp::EntityStateEquals; }
		if (Raw.Equals(TEXT("SkillCheckPassed"), ESearchCase::IgnoreCase)) { return ECWPredicateOp::SkillCheckPassed; }
		if (Raw.Equals(TEXT("DealCompleted"), ESearchCase::IgnoreCase)) { return ECWPredicateOp::DealCompleted; }
		return ECWPredicateOp::GlobalFactPresent;
	}

	static void ReadItem(const TSharedPtr<FJsonObject>& Obj, FCWSceneItemSpec& OutItem)
	{
		OutItem.ItemID = FName(*ReadString(Obj, TEXT("ItemID")));
		OutItem.Count = ReadInt(Obj, TEXT("Count"), 1);
		OutItem.UnitWeight = ReadFloat(Obj, TEXT("Weight"), 0.1f);
		OutItem.UnitValue = ReadInt(Obj, TEXT("Value"), 10);
		OutItem.bStolen = ReadBool(Obj, TEXT("bStolen"), false);
		OutItem.bCanPlant = ReadBool(Obj, TEXT("bCanPlant"), true);
	}

	static TArray<FName> ReadNameArray(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key)
	{
		TArray<FName> Result;
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (Obj.IsValid() && Obj->TryGetArrayField(Key, Arr) && Arr)
		{
			for (const TSharedPtr<FJsonValue>& V : *Arr)
			{
				if (V.IsValid()) { Result.Add(FName(*V->AsString())); }
			}
		}
		return Result;
	}

	static TArray<FString> ReadStringArray(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key)
	{
		TArray<FString> Result;
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (Obj.IsValid() && Obj->TryGetArrayField(Key, Arr) && Arr)
		{
			for (const TSharedPtr<FJsonValue>& V : *Arr)
			{
				if (V.IsValid()) { Result.Add(V->AsString()); }
			}
		}
		return Result;
	}

	static TArray<FVector> ReadVectorArray(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key)
	{
		TArray<FVector> Result;
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (Obj.IsValid() && Obj->TryGetArrayField(Key, Arr) && Arr)
		{
			for (const TSharedPtr<FJsonValue>& V : *Arr)
			{
				const TArray<TSharedPtr<FJsonValue>>* Pt = nullptr;
				if (V.IsValid() && V->TryGetArray(Pt) && Pt && Pt->Num() >= 3)
				{
					Result.Add(FVector((*Pt)[0]->AsNumber(), (*Pt)[1]->AsNumber(), (*Pt)[2]->AsNumber()));
				}
			}
		}
		return Result;
	}

	static void ReadStringMap(const TSharedPtr<FJsonObject>& Parent, const TCHAR* Key, TMap<FName, FString>& OutMap)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (Parent.IsValid() && Parent->TryGetObjectField(Key, Obj) && Obj)
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Obj)->Values)
			{
				OutMap.Add(FName(*Pair.Key), Pair.Value.IsValid() ? Pair.Value->AsString() : FString());
			}
		}
	}

	static void ReadIntMap(const TSharedPtr<FJsonObject>& Parent, const TCHAR* Key, TMap<FName, int32>& OutMap)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (Parent.IsValid() && Parent->TryGetObjectField(Key, Obj) && Obj)
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Obj)->Values)
			{
				if (Pair.Value.IsValid()) { OutMap.Add(FName(*Pair.Key), static_cast<int32>(Pair.Value->AsNumber())); }
			}
		}
	}

	static FCWStructuredPredicate ReadPredicate(const TSharedPtr<FJsonObject>& Obj)
	{
		FCWStructuredPredicate P;
		P.Op = ReadPredicateOp(ReadString(Obj, TEXT("Op"), TEXT("GlobalFactPresent")));
		P.SubjectID = FName(*ReadString(Obj, TEXT("SubjectID")));
		P.TargetID = FName(*ReadString(Obj, TEXT("TargetID")));
		P.TagOrKey = FName(*ReadString(Obj, TEXT("TagOrKey")));
		P.ExpectedValue = ReadString(Obj, TEXT("ExpectedValue"));
		P.Threshold = ReadInt(Obj, TEXT("Threshold"), 0);
		P.bNegate = ReadBool(Obj, TEXT("bNegate"), false);
		return P;
	}

	static TArray<FCWPredicateGroup> ReadPredicateGroups(const TSharedPtr<FJsonObject>& Parent, const TCHAR* Key)
	{
		TArray<FCWPredicateGroup> Groups;
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Parent.IsValid() || !Parent->TryGetArrayField(Key, Arr) || !Arr) { return Groups; }
		for (const TSharedPtr<FJsonValue>& GVal : *Arr)
		{
			const TSharedPtr<FJsonObject> GObj = GVal.IsValid() ? GVal->AsObject() : nullptr;
			if (!GObj.IsValid()) { continue; }
			FCWPredicateGroup Group;
			const TArray<TSharedPtr<FJsonValue>>* PArr = nullptr;
			if (GObj->TryGetArrayField(TEXT("Predicates"), PArr) && PArr)
			{
				for (const TSharedPtr<FJsonValue>& PVal : *PArr)
				{
					if (PVal.IsValid() && PVal->AsObject().IsValid())
					{
						Group.Predicates.Add(ReadPredicate(PVal->AsObject()));
					}
				}
			}
			Groups.Add(Group);
		}
		return Groups;
	}

	static void ReadNPCv2(const TSharedPtr<FJsonObject>& Obj, FCWSceneNPCSpec& Spec)
	{
		Spec.RoleTags = ReadNameArray(Obj, TEXT("RoleTags"));
		Spec.Capabilities = ReadNameArray(Obj, TEXT("Capabilities"));
		Spec.AllowedIntents = ReadNameArray(Obj, TEXT("AllowedIntents"));
		Spec.AcceptableChipTags = ReadNameArray(Obj, TEXT("AcceptableChipTags"));
		ReadIntMap(Obj, TEXT("ItemOrServiceCoinCost"), Spec.ItemOrServiceCoinCost);
		Spec.HTNMethodTableID = FName(*ReadString(Obj, TEXT("HTNMethodTableID")));
		ReadIntMap(Obj, TEXT("InitialRelations"), Spec.InitialRelations);
		ReadStringMap(Obj, TEXT("RelationNotes"), Spec.RelationNotes);
		Spec.TimelessPersona = ReadString(Obj, TEXT("TimelessPersona"));
		ReadIntMap(Obj, TEXT("SpecialStats"), Spec.SpecialStats);
		Spec.bPreferDynamicDialogueContext = ReadBool(Obj, TEXT("bPreferDynamicDialogueContext"), false);
		if (Obj->HasField(TEXT("AvatarColor")))
		{
			Spec.AvatarColor = ReadColor(Obj, TEXT("AvatarColor"), Spec.AvatarColor);
			Spec.bHasAvatarColor = true;
		}

		const TArray<TSharedPtr<FJsonValue>>* PkgArr = nullptr;
		if (Obj->TryGetArrayField(TEXT("DefaultPackages"), PkgArr) && PkgArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *PkgArr)
			{
				const TSharedPtr<FJsonObject> PObj = V.IsValid() ? V->AsObject() : nullptr;
				if (!PObj.IsValid()) { continue; }
				FCWContentAIPackageSpec Pkg;
				Pkg.PackageName = FName(*ReadString(PObj, TEXT("PackageName")));
				Pkg.PackageType = FName(*ReadString(PObj, TEXT("PackageType"), TEXT("Sentry")));
				Pkg.Priority = ReadInt(PObj, TEXT("Priority"), 10);
				Pkg.AnchorLocation = ReadVector(PObj, TEXT("AnchorLocation"), Spec.Location);
				Pkg.WanderRadius = ReadFloat(PObj, TEXT("WanderRadius"), 400.f);
				Pkg.AcceptanceRadius = ReadFloat(PObj, TEXT("AcceptanceRadius"), 90.f);
				Pkg.PatrolWaypoints = ReadVectorArray(PObj, TEXT("PatrolWaypoints"));
				Pkg.bUseScheduleWindow = ReadBool(PObj, TEXT("bUseScheduleWindow"), false);
				Pkg.ScheduleStartHour = ReadFloat(PObj, TEXT("ScheduleStartHour"), 0.f);
				Pkg.ScheduleEndHour = ReadFloat(PObj, TEXT("ScheduleEndHour"), 24.f);
				Pkg.DesiredSlotActionTag = FName(*ReadString(PObj, TEXT("DesiredSlotActionTag")));
				Pkg.SmartObjectSearchRadius = ReadFloat(PObj, TEXT("SmartObjectSearchRadius"), 800.f);
				Pkg.DwellTimeMin = ReadFloat(PObj, TEXT("DwellTimeMin"), 2.f);
				Pkg.DwellTimeMax = ReadFloat(PObj, TEXT("DwellTimeMax"), 5.f);
				Pkg.WorkGestureOverride = FName(*ReadString(PObj, TEXT("WorkGestureOverride")));
				Pkg.bLoopWorkGesture = ReadBool(PObj, TEXT("bLoopWorkGesture"), false);
				ReadIntMap(PObj, TEXT("TraitUtilityModifiers"), Pkg.TraitUtilityModifiers);
				const TArray<TSharedPtr<FJsonValue>>* BarkArr = nullptr;
				if (PObj->TryGetArrayField(TEXT("IdleBarks"), BarkArr) && BarkArr)
				{
					for (const TSharedPtr<FJsonValue>& BVal : *BarkArr)
					{
						FString Line;
						if (BVal.IsValid() && BVal->TryGetString(Line) && !Line.IsEmpty())
						{
							Pkg.IdleBarks.Add(MoveTemp(Line));
						}
					}
				}
				Spec.DefaultPackages.Add(Pkg);
			}
		}

		const TSharedPtr<FJsonObject>* TerrObj = nullptr;
		if (Obj->TryGetObjectField(TEXT("TerritoryRule"), TerrObj) && TerrObj && (*TerrObj).IsValid())
		{
			Spec.TerritoryRule.bEnabled = true;
			Spec.TerritoryRule.ZoneID = FName(*ReadString(*TerrObj, TEXT("ZoneID")));
			Spec.TerritoryRule.ZoneCenter = ReadVector(*TerrObj, TEXT("ZoneCenter"), Spec.Location);
			Spec.TerritoryRule.ZoneRadius = ReadFloat(*TerrObj, TEXT("ZoneRadius"), 0.f);
			Spec.TerritoryRule.GuardHomeAnchor = ReadVector(*TerrObj, TEXT("GuardHomeAnchor"), Spec.Location);
			Spec.TerritoryRule.LeashDistance = ReadFloat(*TerrObj, TEXT("LeashDistance"), 600.f);
			Spec.TerritoryRule.RequiredPassFactTag = FName(*ReadString(*TerrObj, TEXT("RequiredPassFactTag")));
			Spec.TerritoryRule.RequiredTruthOrBeliefKey = FName(*ReadString(*TerrObj, TEXT("RequiredTruthOrBeliefKey")));
			Spec.TerritoryRule.RequiredInventoryPassItemID = FName(*ReadString(*TerrObj, TEXT("RequiredInventoryPassItemID")));
			Spec.TerritoryRule.AdditionalPassItemIDs = ReadNameArray(*TerrObj, TEXT("AdditionalPassItemIDs"));
			Spec.TerritoryRule.bAllowPeacefulArrestPrompt = ReadBool(*TerrObj, TEXT("bAllowPeacefulArrestPrompt"), true);
			Spec.TerritoryRule.WarningGraceSeconds = ReadFloat(*TerrObj, TEXT("WarningGraceSeconds"), 4.f);
		}

		const TArray<TSharedPtr<FJsonValue>>* HTNArr = nullptr;
		Spec.NegotiableGrants = ReadNameArray(Obj, TEXT("NegotiableGrants"));
		if (Obj->TryGetArrayField(TEXT("HTNMethods"), HTNArr) && HTNArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *HTNArr)
			{
				const TSharedPtr<FJsonObject> HObj = V.IsValid() ? V->AsObject() : nullptr;
				if (!HObj.IsValid()) { continue; }
				FCWContentHTNMethodSpec M;
				M.MethodID = FName(*ReadString(HObj, TEXT("MethodID")));
				M.CompoundTaskID = FName(*ReadString(HObj, TEXT("CompoundTaskID")));
				M.PreconditionGroups = ReadPredicateGroups(HObj, TEXT("PreconditionGroups"));
				M.SubTasks = ReadNameArray(HObj, TEXT("SubTasks"));
				M.BaseUtility = ReadInt(HObj, TEXT("BaseUtility"), 10);
				const TArray<TSharedPtr<FJsonValue>>* EffArr = nullptr;
				if (HObj->TryGetArrayField(TEXT("OnCompleteEffects"), EffArr) && EffArr)
				{
					for (const TSharedPtr<FJsonValue>& EV : *EffArr)
					{
						const TSharedPtr<FJsonObject> EObj = EV.IsValid() ? EV->AsObject() : nullptr;
						if (!EObj.IsValid()) { continue; }
						FCWContentInteractionEffect E;
						E.EffectType = FName(*ReadString(EObj, TEXT("EffectType")));
						E.SubjectID = FName(*ReadString(EObj, TEXT("SubjectID")));
						E.TargetID = FName(*ReadString(EObj, TEXT("TargetID")));
						E.KeyOrItemID = FName(*ReadString(EObj, TEXT("KeyOrItemID")));
						E.StringValue = ReadString(EObj, TEXT("StringValue"));
						E.IntValue = ReadInt(EObj, TEXT("IntValue"), 1);
						E.FloatValue = ReadFloat(EObj, TEXT("FloatValue"), 0.2f);
						M.OnCompleteEffects.Add(E);
					}
				}
				Spec.HTNMethods.Add(M);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* AnchorArr = nullptr;
		if (Obj->TryGetArrayField(TEXT("KeyAnchors"), AnchorArr) && AnchorArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *AnchorArr)
			{
				const TSharedPtr<FJsonObject> AObj = V.IsValid() ? V->AsObject() : nullptr;
				if (!AObj.IsValid()) { continue; }
				FCWContentDialogueAnchorSpec A;
				A.AnchorID = FName(*ReadString(AObj, TEXT("AnchorID")));
				A.ParentAnchorID = FName(*ReadString(AObj, TEXT("ParentAnchorID")));
				A.RelatedQuestID = FName(*ReadString(AObj, TEXT("RelatedQuestID")));
				A.ConditionGroups = ReadPredicateGroups(AObj, TEXT("ConditionGroups"));
				A.PlayerOptionLabel = ReadString(AObj, TEXT("PlayerOptionLabel"));
				A.RequiredSkillName = FName(*ReadString(AObj, TEXT("RequiredSkillName")));
				A.SkillCheckDC = ReadInt(AObj, TEXT("SkillCheckDC"), 0);
				A.NPCLine = ReadString(AObj, TEXT("NPCLine"));
				A.bOneShot = ReadBool(AObj, TEXT("bOneShot"), true);
				const TArray<TSharedPtr<FJsonValue>>* PredArr = nullptr;
				if (AObj->TryGetArrayField(TEXT("OnSelectPredicates"), PredArr) && PredArr)
				{
					for (const TSharedPtr<FJsonValue>& PV : *PredArr)
					{
						if (PV.IsValid() && PV->AsObject().IsValid()) { A.OnSelectPredicates.Add(ReadPredicate(PV->AsObject())); }
					}
				}
				Spec.KeyAnchors.Add(A);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* VisArr = nullptr;
		if (Obj->TryGetArrayField(TEXT("VisualRolePieces"), VisArr) && VisArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *VisArr)
			{
				const TSharedPtr<FJsonObject> VObj = V.IsValid() ? V->AsObject() : nullptr;
				if (!VObj.IsValid()) { continue; }
				FCWContentVisualRolePiece P;
				P.PartName = FName(*ReadString(VObj, TEXT("PartName")));
				P.SocketName = FName(*ReadString(VObj, TEXT("SocketName"), TEXT("spine_03")));
				P.MeshShape = ReadString(VObj, TEXT("MeshShape"), TEXT("Cube"));
				P.Offset = ReadVector(VObj, TEXT("Offset"), FVector::ZeroVector);
				P.Rotation = ReadRotator(VObj, TEXT("Rotation"), FRotator::ZeroRotator);
				P.Scale = ReadVector(VObj, TEXT("Scale"), P.Scale);
				P.Color = ReadColor(VObj, TEXT("Color"), P.Color);
				P.bUseAvatarTint = ReadBool(VObj, TEXT("bUseAvatarTint"), false);
				P.AvatarTintScale = ReadFloat(VObj, TEXT("AvatarTintScale"), 1.0f);
				P.Roughness = ReadFloat(VObj, TEXT("Roughness"), 0.72f);
				P.Metallic = ReadFloat(VObj, TEXT("Metallic"), 0.05f);
				Spec.VisualRolePieces.Add(P);
			}
		}
	}

	static void ReadPropv2(const TSharedPtr<FJsonObject>& Obj, FCWScenePropSpec& Spec)
	{
		Spec.PropTags = ReadNameArray(Obj, TEXT("PropTags"));
		Spec.InvestigationTruthKey = FName(*ReadString(Obj, TEXT("InvestigationTruthKey")));
		Spec.MilestoneFactID = FName(*ReadString(Obj, TEXT("MilestoneFactID")));
		Spec.MilestoneFactText = ReadString(Obj, TEXT("MilestoneFactText"));
		Spec.OnOpenTruthKey = FName(*ReadString(Obj, TEXT("OnOpenTruthKey")));
		Spec.OnDestroyTruthTemplate = ReadString(Obj, TEXT("OnDestroyTruthTemplate"));
		Spec.BurnableItems = ReadNameArray(Obj, TEXT("BurnableItems"));
		Spec.DocumentTitle = ReadString(Obj, TEXT("DocumentTitle"));
		Spec.DocumentBody = ReadString(Obj, TEXT("DocumentBody"));
		Spec.DocumentFactID = FName(*ReadString(Obj, TEXT("DocumentFactID")));

		const TArray<TSharedPtr<FJsonValue>>* SlotArr = nullptr;
		if (Obj->TryGetArrayField(TEXT("SmartObjectSlots"), SlotArr) && SlotArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *SlotArr)
			{
				const TSharedPtr<FJsonObject> SObj = V.IsValid() ? V->AsObject() : nullptr;
				if (!SObj.IsValid()) { continue; }
				FCWContentSmartObjectSlotSpec S;
				S.SlotID = FName(*ReadString(SObj, TEXT("SlotID")));
				S.ActionTag = FName(*ReadString(SObj, TEXT("ActionTag")));
				S.LocalOffset = ReadVector(SObj, TEXT("LocalOffset"), FVector::ZeroVector);
				S.LocalRotation = ReadRotator(SObj, TEXT("LocalRotation"), FRotator::ZeroRotator);
				S.GestureName = FName(*ReadString(SObj, TEXT("GestureName")));
				S.bUseUpperBodySlot = ReadBool(SObj, TEXT("bUseUpperBodySlot"), true);
				S.UtilityWeight = ReadFloat(SObj, TEXT("UtilityWeight"), 1.0f);
				Spec.SmartObjectSlots.Add(S);
			}
		}
	}

	static void ReadContentPackSections(const TSharedPtr<FJsonObject>& Root, UCWSceneDefinitionDataAsset* Def)
	{
		Def->SchemaVersion = ReadInt(Root, TEXT("SchemaVersion"), 1);
		Def->PackID = FName(*ReadString(Root, TEXT("PackID"), Def->SceneName));
		Def->EnvironmentLabels = ReadStringArray(Root, TEXT("EnvironmentLabels"));
		Def->ExposedWorldTruthKeys = ReadNameArray(Root, TEXT("ExposedWorldTruthKeys"));
		Def->PropagatableEventTags = ReadStringArray(Root, TEXT("PropagatableEventTags"));
		Def->AuthorityRoleTags = ReadNameArray(Root, TEXT("AuthorityRoleTags"));
		ReadStringMap(Root, TEXT("EntityDisplayNames"), Def->EntityDisplayNames);
		ReadStringMap(Root, TEXT("MetadataStrings"), Def->MetadataStrings);

		const TSharedPtr<FJsonObject>* PromptObj = nullptr;
		if (Root->TryGetObjectField(TEXT("LLMSystemPrompts"), PromptObj) && PromptObj)
		{
			for (const auto& P : (*PromptObj)->Values)
			{
				Def->LLMSystemPrompts.Emplace(P.Key, P.Value.IsValid() ? P.Value->AsString() : FString());
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* FactionArr = nullptr;
		if (Root->TryGetArrayField(TEXT("Factions"), FactionArr) && FactionArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *FactionArr)
			{
				const TSharedPtr<FJsonObject> FObj = V.IsValid() ? V->AsObject() : nullptr;
				if (!FObj.IsValid()) { continue; }
				FCWContentFactionSpec F;
				F.FactionID = FName(*ReadString(FObj, TEXT("FactionID")));
				F.DisplayName = ReadString(FObj, TEXT("DisplayName"));
				F.InitialPlayerReputation = ReadInt(FObj, TEXT("InitialPlayerReputation"), 0);
				F.AuthorityCapabilityTags = ReadNameArray(FObj, TEXT("AuthorityCapabilityTags"));
				// [P2-5] 结构化受保护阶级（取代按 ActorID 字符串猜身份）
				F.bProtectedClass = ReadBool(FObj, TEXT("ProtectedClass"), false);
				F.AssaultBounty = ReadInt(FObj, TEXT("AssaultBounty"), 40);
				Def->Factions.Add(F);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* MatrixArr = nullptr;
		if (Root->TryGetArrayField(TEXT("FactionMatrixSeeds"), MatrixArr) && MatrixArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *MatrixArr)
			{
				const TSharedPtr<FJsonObject> MObj = V.IsValid() ? V->AsObject() : nullptr;
				if (!MObj.IsValid()) { continue; }
				FCWContentFactionRelationSeed S;
				S.FactionA = FName(*ReadString(MObj, TEXT("FactionA")));
				S.FactionB = FName(*ReadString(MObj, TEXT("FactionB")));
				S.Relation = ReadInt(MObj, TEXT("Relation"), 0);
				Def->FactionMatrixSeeds.Add(S);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* ZoneArr = nullptr;
		if (Root->TryGetArrayField(TEXT("Zones"), ZoneArr) && ZoneArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *ZoneArr)
			{
				const TSharedPtr<FJsonObject> ZObj = V.IsValid() ? V->AsObject() : nullptr;
				if (!ZObj.IsValid()) { continue; }
				FCWContentZoneSpec Z;
				Z.ZoneID = FName(*ReadString(ZObj, TEXT("ZoneID")));
				Z.DisplayName = ReadString(ZObj, TEXT("DisplayName"));
				Z.Center = ReadVector(ZObj, TEXT("Center"), FVector::ZeroVector);
				Z.Extent = ReadVector(ZObj, TEXT("Extent"), Z.Extent);
				Z.ControllingFactionID = FName(*ReadString(ZObj, TEXT("ControllingFactionID")));
				Z.AlertStateTag = FName(*ReadString(ZObj, TEXT("AlertStateTag"), TEXT("Zone.Normal")));
				ReadStringMap(ZObj, TEXT("ZoneFlags"), Z.ZoneFlags);
				Z.EnterEventTag = FName(*ReadString(ZObj, TEXT("EnterEventTag")));
				Z.EnterFactID = FName(*ReadString(ZObj, TEXT("EnterFactID")));
				Z.EnterFactText = ReadString(ZObj, TEXT("EnterFactText"));
				const TArray<TSharedPtr<FJsonValue>>* ArchArr = nullptr;
				if (ZObj->TryGetArrayField(TEXT("ArchwayFallbacks"), ArchArr) && ArchArr)
				{
					for (const TSharedPtr<FJsonValue>& AV : *ArchArr)
					{
						const TSharedPtr<FJsonObject> AObj = AV.IsValid() ? AV->AsObject() : nullptr;
						if (!AObj.IsValid()) { continue; }
						FCWContentZoneArchway A;
						A.ArchwayID = FName(*ReadString(AObj, TEXT("ArchwayID")));
						A.Location = ReadVector(AObj, TEXT("Location"), FVector::ZeroVector);
						A.AxisRangeMin = ReadVector2D(AObj, TEXT("AxisRangeMin"), FVector2D::ZeroVector);
						A.AxisRangeMax = ReadVector2D(AObj, TEXT("AxisRangeMax"), FVector2D::ZeroVector);
						Z.ArchwayFallbacks.Add(A);
					}
				}
				Def->Zones.Add(Z);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* ItemArr = nullptr;
		if (Root->TryGetArrayField(TEXT("ItemOntologies"), ItemArr) && ItemArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *ItemArr)
			{
				const TSharedPtr<FJsonObject> IObj = V.IsValid() ? V->AsObject() : nullptr;
				if (!IObj.IsValid()) { continue; }
				FCWContentItemSpec I;
				I.ItemID = FName(*ReadString(IObj, TEXT("ItemID")));
				I.DisplayName = ReadString(IObj, TEXT("DisplayName"));
				I.Description = ReadString(IObj, TEXT("Description"));
				const FString Cat = ReadString(IObj, TEXT("Category"), TEXT("Misc"));
				I.Category = Cat.Equals(TEXT("Consumable"), ESearchCase::IgnoreCase) ? ECWItemCategory::Consumable
					: (Cat.Equals(TEXT("Document"), ESearchCase::IgnoreCase) ? ECWItemCategory::Document
					: (Cat.Equals(TEXT("Evidence"), ESearchCase::IgnoreCase) ? ECWItemCategory::Evidence : ECWItemCategory::Misc));
				const FString Rar = ReadString(IObj, TEXT("Rarity"), TEXT("Common"));
				I.Rarity = Rar.Equals(TEXT("KeyItem"), ESearchCase::IgnoreCase) ? ECWItemRarity::KeyItem
					: (Rar.Equals(TEXT("Rare"), ESearchCase::IgnoreCase) ? ECWItemRarity::Rare
					: (Rar.Equals(TEXT("Uncommon"), ESearchCase::IgnoreCase) ? ECWItemRarity::Uncommon : ECWItemRarity::Common));
				I.IconGlyph = ReadString(IObj, TEXT("IconGlyph"), TEXT("Item"));
				I.IconColor = ReadColor(IObj, TEXT("IconColor"), I.IconColor);
				I.CausalProperties = ReadNameArray(IObj, TEXT("CausalProperties"));
				I.CausalTags = ReadStringArray(IObj, TEXT("CausalTags"));
				I.bCanPlant = ReadBool(IObj, TEXT("bCanPlant"), false);
				I.bContraband = ReadBool(IObj, TEXT("bContraband"), false);
				I.bUsable = ReadBool(IObj, TEXT("bUsable"), false);
				I.bReadable = ReadBool(IObj, TEXT("bReadable"), false);
				I.HealAmount = ReadFloat(IObj, TEXT("HealAmount"), 0.0f);
				I.APAmount = ReadFloat(IObj, TEXT("APAmount"), 0.0f);
				I.UnitWeight = ReadFloat(IObj, TEXT("UnitWeight"), 0.2f);
				I.UnitValue = ReadInt(IObj, TEXT("UnitValue"), 10);
				I.OnDestroyTruthKey = FName(*ReadString(IObj, TEXT("OnDestroyTruthKey")));
				I.DocumentFactID = FName(*ReadString(IObj, TEXT("DocumentFactID")));
				I.DocumentTitle = ReadString(IObj, TEXT("DocumentTitle"));
				I.DocumentBody = ReadString(IObj, TEXT("DocumentBody"));
				Def->ItemOntologies.Add(I);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* RuleArr = nullptr;
		if (Root->TryGetArrayField(TEXT("InteractionRules"), RuleArr) && RuleArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *RuleArr)
			{
				const TSharedPtr<FJsonObject> RObj = V.IsValid() ? V->AsObject() : nullptr;
				if (!RObj.IsValid()) { continue; }
				FCWContentInteractionRule R;
				R.RuleID = FName(*ReadString(RObj, TEXT("RuleID")));
				R.TriggerAction = FName(*ReadString(RObj, TEXT("TriggerAction")));
				R.ActorNPCID = FName(*ReadString(RObj, TEXT("ActorNPCID")));
				R.TargetID = FName(*ReadString(RObj, TEXT("TargetID")));
				R.RequiredItemOrFactID = FName(*ReadString(RObj, TEXT("RequiredItemOrFactID")));
				R.ConditionGroups = ReadPredicateGroups(RObj, TEXT("ConditionGroups"));
				R.FeedbackRuleKey = FName(*ReadString(RObj, TEXT("FeedbackRuleKey")));
				R.FallbackReactionLine = ReadString(RObj, TEXT("FallbackReactionLine"));
				R.NotificationMessage = ReadString(RObj, TEXT("NotificationMessage"));
				R.NotificationColor = ReadColor(RObj, TEXT("NotificationColor"), R.NotificationColor);
				R.EmotionTag = FName(*ReadString(RObj, TEXT("EmotionTag"), TEXT("Calm")));
				const TArray<TSharedPtr<FJsonValue>>* EffArr = nullptr;
				if (RObj->TryGetArrayField(TEXT("Effects"), EffArr) && EffArr)
				{
					for (const TSharedPtr<FJsonValue>& EV : *EffArr)
					{
						const TSharedPtr<FJsonObject> EObj = EV.IsValid() ? EV->AsObject() : nullptr;
						if (!EObj.IsValid()) { continue; }
						FCWContentInteractionEffect E;
						E.EffectType = FName(*ReadString(EObj, TEXT("EffectType")));
						E.SubjectID = FName(*ReadString(EObj, TEXT("SubjectID")));
						E.TargetID = FName(*ReadString(EObj, TEXT("TargetID")));
						E.KeyOrItemID = FName(*ReadString(EObj, TEXT("KeyOrItemID")));
						E.StringValue = ReadString(EObj, TEXT("StringValue"));
						E.IntValue = ReadInt(EObj, TEXT("IntValue"), 1);
						E.FloatValue = ReadFloat(EObj, TEXT("FloatValue"), 0.2f);
						R.Effects.Add(E);
					}
				}
				Def->InteractionRules.Add(R);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* DlgArr = nullptr;
		if (Root->TryGetArrayField(TEXT("DialogueRules"), DlgArr) && DlgArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *DlgArr)
			{
				const TSharedPtr<FJsonObject> DObj = V.IsValid() ? V->AsObject() : nullptr;
				if (!DObj.IsValid()) { continue; }
				FCWContentDialogueRule D;
				D.RuleKey = FName(*ReadString(DObj, TEXT("RuleKey")));
				D.SpeakerID = FName(*ReadString(DObj, TEXT("SpeakerID")));
				D.SpeakerRoleTag = FName(*ReadString(DObj, TEXT("SpeakerRoleTag")));
				D.RequiredTruthKey = FName(*ReadString(DObj, TEXT("RequiredTruthKey")));
				D.ConditionGroups = ReadPredicateGroups(DObj, TEXT("ConditionGroups"));
				D.EmotionTag = FName(*ReadString(DObj, TEXT("EmotionTag")));
				D.Text = ReadString(DObj, TEXT("Text"));
				D.Priority = ReadInt(DObj, TEXT("Priority"), 0);
				D.CooldownTurns = ReadInt(DObj, TEXT("CooldownTurns"), 1);
				Def->DialogueRules.Add(D);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* WArr = nullptr;
		if (Root->TryGetArrayField(TEXT("EvidenceWeightRules"), WArr) && WArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *WArr)
			{
				const TSharedPtr<FJsonObject> WObj = V.IsValid() ? V->AsObject() : nullptr;
				if (!WObj.IsValid()) { continue; }
				FCWContentEvidenceWeightRule W;
				W.FactID = FName(*ReadString(WObj, TEXT("FactID")));
				W.SuspectNPCID = FName(*ReadString(WObj, TEXT("SuspectNPCID")));
				W.WeightBonus = ReadInt(WObj, TEXT("WeightBonus"), 1);
				Def->EvidenceWeightRules.Add(W);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* QArr = nullptr;
		if (Root->TryGetArrayField(TEXT("QuestFrames"), QArr) && QArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *QArr)
			{
				const TSharedPtr<FJsonObject> QObj = V.IsValid() ? V->AsObject() : nullptr;
				if (!QObj.IsValid()) { continue; }
				FCWContentQuestFrameSpec Q;
				Q.QuestID = FName(*ReadString(QObj, TEXT("QuestID")));
				Q.Title = ReadString(QObj, TEXT("Title"));
				Q.Summary = ReadString(QObj, TEXT("Summary"));
				Q.MainObjectiveText = ReadString(QObj, TEXT("MainObjectiveText"));
				Q.InitialLifecycle = FName(*ReadString(QObj, TEXT("InitialLifecycle"), TEXT("Active")));
				Q.InvolvedNPCs = ReadNameArray(QObj, TEXT("InvolvedNPCs"));
				if (Q.InvolvedNPCs.Num() == 0) { Q.InvolvedNPCs = ReadNameArray(QObj, TEXT("ScopeNPCs")); }
				Q.RequiredBeneficiaryNPCs = ReadNameArray(QObj, TEXT("RequiredBeneficiaryNPCs"));
				Q.InvolvedFactions = ReadNameArray(QObj, TEXT("InvolvedFactions"));
				if (Q.InvolvedFactions.Num() == 0) { Q.InvolvedFactions = ReadNameArray(QObj, TEXT("ScopeFactions")); }
				Q.KeyItemTags = ReadNameArray(QObj, TEXT("KeyItemTags"));
				if (Q.KeyItemTags.Num() == 0) { Q.KeyItemTags = ReadNameArray(QObj, TEXT("ScopeItemTags")); }
				Q.KeyZones = ReadNameArray(QObj, TEXT("KeyZones"));
				if (Q.KeyZones.Num() == 0) { Q.KeyZones = ReadNameArray(QObj, TEXT("ScopeZones")); }
				Q.WatchedFacts = ReadNameArray(QObj, TEXT("WatchedFacts"));
				const TSharedPtr<FJsonObject>* HintsObj = nullptr;
				if (QObj->TryGetObjectField(TEXT("NPCStakeHints"), HintsObj) && HintsObj && (*HintsObj).IsValid())
				{
					for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*HintsObj)->Values)
					{
						FString HintStr;
						if (!Pair.Key.IsEmpty() && Pair.Value.IsValid() && Pair.Value->TryGetString(HintStr) && !HintStr.IsEmpty())
						{
							Q.NPCStakeHints.Add(FName(*Pair.Key), HintStr);
						}
					}
				}
				const TSharedPtr<FJsonObject>* ResolvedHintsObj = nullptr;
				if (QObj->TryGetObjectField(TEXT("ResolvedNPCStakeHints"), ResolvedHintsObj) && ResolvedHintsObj && (*ResolvedHintsObj).IsValid())
				{
					for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*ResolvedHintsObj)->Values)
					{
						FString HintStr;
						if (!Pair.Key.IsEmpty() && Pair.Value.IsValid() && Pair.Value->TryGetString(HintStr) && !HintStr.IsEmpty())
						{
							Q.ResolvedNPCStakeHints.Add(FName(*Pair.Key), HintStr);
						}
					}
				}
				const TSharedPtr<FJsonObject>* FailedHintsObj = nullptr;
				if (QObj->TryGetObjectField(TEXT("FailedNPCStakeHints"), FailedHintsObj) && FailedHintsObj && (*FailedHintsObj).IsValid())
				{
					for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*FailedHintsObj)->Values)
					{
						FString HintStr;
						if (!Pair.Key.IsEmpty() && Pair.Value.IsValid() && Pair.Value->TryGetString(HintStr) && !HintStr.IsEmpty())
						{
							Q.FailedNPCStakeHints.Add(FName(*Pair.Key), HintStr);
						}
					}
				}
				const TArray<TSharedPtr<FJsonValue>>* BeliefUpdArr = nullptr;
				if (QObj->TryGetArrayField(TEXT("BeliefUpdatesOnResolve"), BeliefUpdArr) && BeliefUpdArr)
				{
					for (const TSharedPtr<FJsonValue>& BV : *BeliefUpdArr)
					{
						const TSharedPtr<FJsonObject> BObj = BV.IsValid() ? BV->AsObject() : nullptr;
						if (!BObj.IsValid()) { continue; }
						FCWContentBeliefUpdate B;
						B.NPCID = FName(*ReadString(BObj, TEXT("NPCID")));
						B.BeliefKey = FName(*ReadString(BObj, TEXT("BeliefKey")));
						B.Value = ReadString(BObj, TEXT("Value"), TEXT("false"));
						B.bPropagateToFaction = ReadBool(BObj, TEXT("bPropagateToFaction"), false);
						Q.BeliefUpdatesOnResolve.Add(MoveTemp(B));
					}
				}
				Q.HardInvariants = ReadStringArray(QObj, TEXT("HardInvariants"));
				Q.ResolutionPredicateGroups = ReadPredicateGroups(QObj, TEXT("ResolutionPredicateGroups"));
				if (Q.ResolutionPredicateGroups.Num() == 0)
				{
					Q.ResolutionPredicateGroups = ReadPredicateGroups(QObj, TEXT("ResolveConditionGroups"));
				}
				Q.FailConditionGroups = ReadPredicateGroups(QObj, TEXT("FailConditionGroups"));
				const TArray<TSharedPtr<FJsonValue>>* ConvFactsArr = nullptr;
				if (QObj->TryGetArrayField(TEXT("OnConvergeWorldFacts"), ConvFactsArr) && ConvFactsArr)
				{
					for (const TSharedPtr<FJsonValue>& FV : *ConvFactsArr)
					{
						if (!FV.IsValid()) { continue; }
						FCWSemanticEntry Fact;
						Fact.PayloadType = ECWPayloadType::WorldFact;
						if (FV->Type == EJson::String)
						{
							Fact.EntryID = FName(*FV->AsString());
						}
						else if (const TSharedPtr<FJsonObject> FObj = FV->AsObject(); FObj.IsValid())
						{
							Fact.EntryID = FName(*ReadString(FObj, TEXT("EntryID")));
							const FString Disp = ReadString(FObj, TEXT("DisplayName"));
							if (!Disp.IsEmpty()) { Fact.DisplayName = FText::FromString(Disp); }
						}
						if (!Fact.EntryID.IsNone())
						{
							Q.OnConvergeWorldFacts.Add(MoveTemp(Fact));
						}
					}
				}
				const TArray<TSharedPtr<FJsonValue>>* OArr = nullptr;
				if (QObj->TryGetArrayField(TEXT("Objectives"), OArr) && OArr)
				{
					for (const TSharedPtr<FJsonValue>& OV : *OArr)
					{
						const TSharedPtr<FJsonObject> OObj = OV.IsValid() ? OV->AsObject() : nullptr;
						if (!OObj.IsValid()) { continue; }
						FCWContentQuestObjectiveSpec O;
						O.ObjectiveID = FName(*ReadString(OObj, TEXT("ObjectiveID")));
						O.LogSummary = ReadString(OObj, TEXT("LogSummary"));
						O.JumpablePolicy = FName(*ReadString(OObj, TEXT("JumpablePolicy"), TEXT("Full")));
						O.CompletionPredicateGroups = ReadPredicateGroups(OObj, TEXT("CompletionPredicateGroups"));
						O.InvalidationPredicateGroups = ReadPredicateGroups(OObj, TEXT("InvalidationPredicateGroups"));
						const TArray<TSharedPtr<FJsonValue>>* HArr = nullptr;
						if (OObj->TryGetArrayField(TEXT("InteractionHooks"), HArr) && HArr)
						{
							for (const TSharedPtr<FJsonValue>& HV : *HArr)
							{
								const TSharedPtr<FJsonObject> HObj = HV.IsValid() ? HV->AsObject() : nullptr;
								if (!HObj.IsValid()) { continue; }
								FCWDynamicInteractionHook H;
								H.HookID = FName(*ReadString(HObj, TEXT("HookID")));
								H.QuestID = FName(*ReadString(HObj, TEXT("QuestID")));
								if (H.QuestID.IsNone()) { H.QuestID = Q.QuestID; }
								H.TargetNPCOrPropID = FName(*ReadString(HObj, TEXT("TargetNPCOrPropID")));
								H.PlayerOptionLabel = FText::FromString(ReadString(HObj, TEXT("PlayerOptionLabel")));
								H.RequiredSkillName = FName(*ReadString(HObj, TEXT("RequiredSkillName")));
								H.SkillCheckDC = ReadInt(HObj, TEXT("SkillCheckDC"), 0);
								H.BonusFactIDs = ReadNameArray(HObj, TEXT("BonusFactIDs"));
								H.EvidenceBonusPerFact = ReadInt(HObj, TEXT("EvidenceBonusPerFact"), 5);
								H.RequiredItemOrFactID = FName(*ReadString(HObj, TEXT("RequiredItemOrFactID")));
								const TSharedPtr<FJsonObject>* EffObj = nullptr;
								if (HObj->TryGetObjectField(TEXT("OnSelectEffectPredicate"), EffObj) && EffObj && (*EffObj).IsValid())
								{
									H.OnSelectEffectPredicate = ReadPredicate(*EffObj);
								}
								H.InvalidationPredicateGroups = ReadPredicateGroups(HObj, TEXT("InvalidationPredicateGroups"));
								H.ImmediateNPCReaction = FText::FromString(ReadString(HObj, TEXT("ImmediateNPCReaction")));
								H.bOneShot = ReadBool(HObj, TEXT("bOneShot"), true);
								H.bConsumed = ReadBool(HObj, TEXT("bConsumed"), false);
								O.InteractionHooks.Add(H);
							}
						}
						Q.Objectives.Add(O);
					}
				}
				Def->QuestFrames.Add(Q);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* POIArr = nullptr;
		if (Root->TryGetArrayField(TEXT("CompassPOIs"), POIArr) && POIArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *POIArr)
			{
				const TSharedPtr<FJsonObject> PObj = V.IsValid() ? V->AsObject() : nullptr;
				if (!PObj.IsValid()) { continue; }
				FCWContentCompassPOI P;
				P.POIID = FName(*ReadString(PObj, TEXT("POIID")));
				P.DisplayName = ReadString(PObj, TEXT("DisplayName"));
				P.Location = ReadVector(PObj, TEXT("Location"), FVector::ZeroVector);
				P.Color = ReadColor(PObj, TEXT("Color"), P.Color);
				P.TrackQuestObjectiveID = FName(*ReadString(PObj, TEXT("TrackQuestObjectiveID")));
				Def->CompassPOIs.Add(P);
			}
		}

		// [P0-2] SaveLandmarks（可选节，缺省为空——调用方回落到 MetadataStrings["Save.LocationName.Default"]）
		const TArray<TSharedPtr<FJsonValue>>* SavePOIArr = nullptr;
		if (Root->TryGetArrayField(TEXT("SaveLandmarks"), SavePOIArr) && SavePOIArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *SavePOIArr)
			{
				const TSharedPtr<FJsonObject> SObj = V.IsValid() ? V->AsObject() : nullptr;
				if (!SObj.IsValid()) { continue; }
				FCWContentSavePOI POI;
				POI.DisplayName = ReadString(SObj, TEXT("Name"));
				if (POI.DisplayName.IsEmpty()) { continue; }
				POI.Center = ReadVector(SObj, TEXT("Center"), FVector::ZeroVector);
				POI.Radius = ReadFloat(SObj, TEXT("Radius"), 500.0f);
				Def->SaveLandmarks.Add(MoveTemp(POI));
			}
		}
	}
}

UCWSceneDefinitionDataAsset* UCWSceneDefinitionDataAsset::LoadFromJsonFile(UObject* Outer, const FString& RelativePath, FString& OutError)
{
	OutError.Reset();
	if (RelativePath.IsEmpty() || RelativePath.Contains(TEXT("..")) || FPaths::IsRelative(RelativePath) == false)
	{
		OutError = FString::Printf(TEXT("非法的场景定义相对路径: %s"), *RelativePath);
		return nullptr;
	}
	const FString FullPath = FPaths::ProjectContentDir() / RelativePath;
	FString RawJson;
	if (!FFileHelper::LoadFileToString(RawJson, *FullPath))
	{
		OutError = FString::Printf(TEXT("场景定义文件不存在或无法读取: %s"), *FullPath);
		return nullptr;
	}

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(RawJson);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = FString::Printf(TEXT("场景定义 JSON 解析失败: %s"), *FullPath);
		return nullptr;
	}

	UCWSceneDefinitionDataAsset* Def = NewObject<UCWSceneDefinitionDataAsset>(Outer ? Outer : GetTransientPackage());
	Def->SceneName = CWSceneDefJson::ReadString(Root, TEXT("SceneName"), FString(TEXT("UnnamedScene")));

	const TSharedPtr<FJsonObject>* PlayerStartObj = nullptr;
	if (Root->TryGetObjectField(TEXT("PlayerStart"), PlayerStartObj) && PlayerStartObj)
	{
		Def->PlayerStartLocation = CWSceneDefJson::ReadVector(*PlayerStartObj, TEXT("Location"), Def->PlayerStartLocation);
		Def->PlayerStartYaw = CWSceneDefJson::ReadFloat(*PlayerStartObj, TEXT("Yaw"), Def->PlayerStartYaw);
	}

	const TSharedPtr<FJsonObject>* GroundObj = nullptr;
	if (Root->TryGetObjectField(TEXT("Ground"), GroundObj) && GroundObj)
	{
		Def->GroundCenter = CWSceneDefJson::ReadVector(*GroundObj, TEXT("Center"), Def->GroundCenter);
		Def->GroundExtent = CWSceneDefJson::ReadVector2D(*GroundObj, TEXT("Extent"), Def->GroundExtent);
		Def->FloorMaterialPath = CWSceneDefJson::ReadString(*GroundObj, TEXT("Material"));
	}

	Def->StartingCoins = CWSceneDefJson::ReadInt(Root, TEXT("StartingCoins"), Def->StartingCoins);
	Def->CrisisSeconds = CWSceneDefJson::ReadFloat(Root, TEXT("CrisisSeconds"), Def->CrisisSeconds);
	CWSceneDefJson::ReadStringMap(Root, TEXT("WorldTruth"), Def->WorldTruthSeeds);
	CWSceneDefJson::ReadContentPackSections(Root, Def);

	const TArray<TSharedPtr<FJsonValue>>* NPCSpecs = nullptr;
	if (Root->TryGetArrayField(TEXT("NPCs"), NPCSpecs) && NPCSpecs)
	{
		for (const TSharedPtr<FJsonValue>& Value : *NPCSpecs)
		{
			const TSharedPtr<FJsonObject> Obj = Value.IsValid() ? Value->AsObject() : nullptr;
			if (!Obj.IsValid()) { continue; }
			FCWSceneNPCSpec Spec;
			Spec.NPCID = FName(*CWSceneDefJson::ReadString(Obj, TEXT("NPCID")));
			Spec.DisplayName = FText::FromString(CWSceneDefJson::ReadString(Obj, TEXT("DisplayName")));
			Spec.FactionTag = FName(*CWSceneDefJson::ReadString(Obj, TEXT("Faction"), TEXT("Faction.Civilian")));
			Spec.Location = CWSceneDefJson::ReadVector(Obj, TEXT("Location"), FVector::ZeroVector);
			Spec.Yaw = CWSceneDefJson::ReadFloat(Obj, TEXT("Yaw"), 0.0f);
			Spec.AllowedVerbs = CWSceneDefJson::ReadNameArray(Obj, TEXT("AllowedVerbs"));
			Spec.ValidTargets = CWSceneDefJson::ReadNameArray(Obj, TEXT("ValidTargets"));
			CWSceneDefJson::ReadStringMap(Obj, TEXT("InitialBeliefs"), Spec.InitialBeliefs);

			const TArray<TSharedPtr<FJsonValue>>* PocketArr = nullptr;
			if (Obj->TryGetArrayField(TEXT("PocketItems"), PocketArr) && PocketArr)
			{
				for (const TSharedPtr<FJsonValue>& ItemValue : *PocketArr)
				{
					if (ItemValue.IsValid() && ItemValue->AsObject().IsValid())
					{
						FCWSceneItemSpec Item;
						CWSceneDefJson::ReadItem(ItemValue->AsObject(), Item);
						Spec.PocketItems.Add(Item);
					}
				}
			}
			CWSceneDefJson::ReadNPCv2(Obj, Spec);
			Def->NPCs.Add(Spec);
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* PropSpecs = nullptr;
	if (Root->TryGetArrayField(TEXT("Props"), PropSpecs) && PropSpecs)
	{
		for (const TSharedPtr<FJsonValue>& Value : *PropSpecs)
		{
			const TSharedPtr<FJsonObject> Obj = Value.IsValid() ? Value->AsObject() : nullptr;
			if (!Obj.IsValid()) { continue; }
			FCWScenePropSpec Spec;
			Spec.PropID = FName(*CWSceneDefJson::ReadString(Obj, TEXT("PropID")));
			Spec.Type = CWSceneDefJson::ReadInteractableType(CWSceneDefJson::ReadString(Obj, TEXT("Type"), TEXT("Chest")));
			Spec.DisplayName = FText::FromString(CWSceneDefJson::ReadString(Obj, TEXT("DisplayName")));
			Spec.InteractVerb = FText::FromString(CWSceneDefJson::ReadString(Obj, TEXT("InteractVerb")));
			Spec.Location = CWSceneDefJson::ReadVector(Obj, TEXT("Location"), FVector::ZeroVector);
			Spec.Yaw = CWSceneDefJson::ReadFloat(Obj, TEXT("Yaw"), 0.0f);
			Spec.bIsLocked = CWSceneDefJson::ReadBool(Obj, TEXT("bIsLocked"), false);
			Spec.RequiredKeyID = FName(*CWSceneDefJson::ReadString(Obj, TEXT("RequiredKeyID")));
			Spec.bAllowLockpickItem = CWSceneDefJson::ReadBool(Obj, TEXT("bAllowLockpickItem"), true);
			Spec.bRequireStealthCrouch = CWSceneDefJson::ReadBool(Obj, TEXT("bRequireStealthCrouch"), false);
			Spec.PrimaryItemDisplayName = FText::FromString(CWSceneDefJson::ReadString(Obj, TEXT("PrimaryItemName")));
			Spec.OwnerID = FName(*CWSceneDefJson::ReadString(Obj, TEXT("OwnerID")));
			Spec.InspectionLead = FText::FromString(CWSceneDefJson::ReadString(Obj, TEXT("InspectionLead")));
			Spec.InvestigationPrompt = FText::FromString(CWSceneDefJson::ReadString(Obj, TEXT("InvestigationPrompt")));
			Spec.InvestigationResult = FText::FromString(CWSceneDefJson::ReadString(Obj, TEXT("InvestigationResult")));
			Spec.InvestigationFactID = FName(*CWSceneDefJson::ReadString(Obj, TEXT("InvestigationFactID")));

			const TSharedPtr<FJsonObject>* PrimaryObj = nullptr;
			if (Obj->TryGetObjectField(TEXT("PrimaryItem"), PrimaryObj) && PrimaryObj)
			{
				CWSceneDefJson::ReadItem(*PrimaryObj, Spec.PrimaryItem);
			}

			const TArray<TSharedPtr<FJsonValue>>* ExtraArr = nullptr;
			if (Obj->TryGetArrayField(TEXT("ExtraItems"), ExtraArr) && ExtraArr)
			{
				for (const TSharedPtr<FJsonValue>& ItemValue : *ExtraArr)
				{
					if (ItemValue.IsValid() && ItemValue->AsObject().IsValid())
					{
						FCWSceneItemSpec Item;
						CWSceneDefJson::ReadItem(ItemValue->AsObject(), Item);
						Spec.ExtraItems.Add(Item);
					}
				}
			}
			CWSceneDefJson::ReadPropv2(Obj, Spec);
			Def->Props.Add(Spec);
		}
	}

	UE_LOG(LogCW, Display, TEXT("[SceneDef] 已从数据装配定义: %s (Schema v%d, NPC=%d, Props=%d, Items=%d, Rules=%d)"),
		*Def->SceneName, Def->SchemaVersion, Def->NPCs.Num(), Def->Props.Num(), Def->ItemOntologies.Num(), Def->InteractionRules.Num());
	return Def;
}
