// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Simulation/CWContentRegistrySubsystem.h"
#include "Engine/World.h"
#include "Character/CWNPCCharacter.h"
#include "Simulation/CWSpecialStatsComponent.h"

TWeakObjectPtr<UCWContentRegistrySubsystem> UCWContentRegistrySubsystem::ActiveRegistryWeak = nullptr;

void UCWContentRegistrySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ActiveRegistryWeak = this;
}

void UCWContentRegistrySubsystem::Deinitialize()
{
	if (ActiveRegistryWeak.Get() == this)
	{
		ActiveRegistryWeak = nullptr;
	}
	ClearRegistry();
	Super::Deinitialize();
}

UCWContentRegistrySubsystem* UCWContentRegistrySubsystem::Get(const UObject* WorldContext)
{
	if (WorldContext)
	{
		if (UWorld* World = WorldContext->GetWorld())
		{
			if (UCWContentRegistrySubsystem* Sub = World->GetSubsystem<UCWContentRegistrySubsystem>())
			{
				return Sub;
			}
		}
	}
	return ActiveRegistryWeak.Get();
}

void UCWContentRegistrySubsystem::ClearRegistry()
{
	bHasLoadedPack = false;
	ActivePackID = NAME_None;
	ActiveSceneName.Empty();
	ItemSpecs.Empty();
	NPCSpecs.Empty();
	ZoneSpecs.Empty();
	PropSpecs.Empty();
	FactionSpecs.Empty();
	EntityDisplayNames.Empty();
	FactionList.Empty();
	ZoneList.Empty();
	InteractionRules.Empty();
	DialogueRules.Empty();
	EvidenceWeightRules.Empty();
	QuestFrames.Empty();
	CompassPOIs.Empty();
	SaveLandmarks.Empty();
	ExposedWorldTruthKeys.Empty();
	PropagatableEventTagPrefixes.Empty();
	AuthorityRoleTags.Empty();
	LLMSystemPrompts.Empty();
	MetadataStrings.Empty();
	EntityFactionOverrides.Empty();
}

void UCWContentRegistrySubsystem::ApplyContentOverlay(const UCWSceneDefinitionDataAsset* Definition)
{
	// [P0-2] 叠加注入：不调用 ClearRegistry、不置 bHasLoadedPack，
	// 仅补齐遗留程序化场景缺失的文案/派系/地标元数据。
	if (!Definition)
	{
		return;
	}
	ActiveRegistryWeak = this;

	for (const TPair<FName, FString>& Pair : Definition->MetadataStrings)
	{
		MetadataStrings.Add(Pair.Key, Pair.Value);
	}
	for (const TPair<FName, FString>& Pair : Definition->EntityDisplayNames)
	{
		EntityDisplayNames.Add(Pair.Key, Pair.Value);
	}
	for (const FName& Tag : Definition->AuthorityRoleTags)
	{
		AuthorityRoleTags.AddUnique(Tag);
	}
	for (const FCWContentFactionSpec& F : Definition->Factions)
	{
		if (F.FactionID.IsNone())
		{
			continue;
		}
		FactionList.Add(F);
		FactionSpecs.Add(F.FactionID, F);
		if (!F.DisplayName.IsEmpty())
		{
			EntityDisplayNames.Add(F.FactionID, F.DisplayName);
		}
	}
	for (const FCWContentSavePOI& POI : Definition->SaveLandmarks)
	{
		SaveLandmarks.Add(POI);
	}
}

void UCWContentRegistrySubsystem::RegisterContentPack(const UCWSceneDefinitionDataAsset* Definition)
{
	ClearRegistry();
	if (!Definition)
	{
		return;
	}

	ActiveRegistryWeak = this;
	bHasLoadedPack = true;
	ActivePackID = Definition->PackID.IsNone() ? FName(*Definition->SceneName) : Definition->PackID;
	ActiveSceneName = Definition->SceneName;

	EntityDisplayNames = Definition->EntityDisplayNames;
	ExposedWorldTruthKeys = Definition->ExposedWorldTruthKeys;
	PropagatableEventTagPrefixes = Definition->PropagatableEventTags;
	AuthorityRoleTags = Definition->AuthorityRoleTags;
	InteractionRules = Definition->InteractionRules;
	DialogueRules = Definition->DialogueRules;
	EvidenceWeightRules = Definition->EvidenceWeightRules;
	QuestFrames = Definition->QuestFrames;
	CompassPOIs = Definition->CompassPOIs;
	SaveLandmarks = Definition->SaveLandmarks;   // [P0-2] 可选节，缺省为空
	LLMSystemPrompts = Definition->LLMSystemPrompts;
	MetadataStrings = Definition->MetadataStrings;

	FactionList = Definition->Factions;
	for (const FCWContentFactionSpec& F : FactionList)
	{
		if (F.FactionID.IsNone()) { continue; }
		FactionSpecs.Add(F.FactionID, F);
		if (!F.DisplayName.IsEmpty() && !EntityDisplayNames.Contains(F.FactionID))
		{
			EntityDisplayNames.Add(F.FactionID, F.DisplayName);
		}
	}

	ZoneList = Definition->Zones;
	for (const FCWContentZoneSpec& Z : ZoneList)
	{
		if (Z.ZoneID.IsNone()) { continue; }
		ZoneSpecs.Add(Z.ZoneID, Z);
		if (!Z.DisplayName.IsEmpty() && !EntityDisplayNames.Contains(Z.ZoneID))
		{
			EntityDisplayNames.Add(Z.ZoneID, Z.DisplayName);
		}
	}

	for (const FCWContentItemSpec& Item : Definition->ItemOntologies)
	{
		if (Item.ItemID.IsNone()) { continue; }
		ItemSpecs.Add(Item.ItemID, Item);
		if (!Item.DisplayName.IsEmpty() && !EntityDisplayNames.Contains(Item.ItemID))
		{
			EntityDisplayNames.Add(Item.ItemID, Item.DisplayName);
		}
	}

	for (const FCWSceneNPCSpec& NPC : Definition->NPCs)
	{
		if (NPC.NPCID.IsNone()) { continue; }
		NPCSpecs.Add(NPC.NPCID, NPC);
		if (!NPC.DisplayName.IsEmpty() && !EntityDisplayNames.Contains(NPC.NPCID))
		{
			EntityDisplayNames.Add(NPC.NPCID, NPC.DisplayName.ToString());
		}
	}

	for (const FCWScenePropSpec& Prop : Definition->Props)
	{
		if (Prop.PropID.IsNone()) { continue; }
		PropSpecs.Add(Prop.PropID, Prop);
		if (!Prop.DisplayName.IsEmpty() && !EntityDisplayNames.Contains(Prop.PropID))
		{
			EntityDisplayNames.Add(Prop.PropID, Prop.DisplayName.ToString());
		}
	}
}

bool UCWContentRegistrySubsystem::ParseCausalPropertyName(FName PropName, ECWCausalProperty& OutProp)
{
	FString S = PropName.ToString();
	S.RemoveFromStart(TEXT("Prop."));

	if (S.Equals(TEXT("Toxic"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::Toxic; return true; }
	if (S.Equals(TEXT("UnknownSubstance"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::UnknownSubstance; return true; }
	if (S.Equals(TEXT("Contraband"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::Contraband; return true; }
	if (S.Equals(TEXT("OfficialSeal"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::OfficialSeal; return true; }
	if (S.Equals(TEXT("Fake"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::Fake; return true; }
	if (S.Equals(TEXT("Decoy"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::Decoy; return true; }
	if (S.Equals(TEXT("BlackmailLeverage"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::BlackmailLeverage; return true; }
	if (S.Equals(TEXT("Currency"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::Currency; return true; }
	if (S.Equals(TEXT("LockpickTool"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::LockpickTool; return true; }
	if (S.Equals(TEXT("Key"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::Key; return true; }
	if (S.Equals(TEXT("IncriminatingEvidence"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::IncriminatingEvidence; return true; }
	if (S.Equals(TEXT("HighValue"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::HighValue; return true; }
	if (S.Equals(TEXT("Confession"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::Confession; return true; }
	if (S.Equals(TEXT("SmugglingRecord"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::SmugglingRecord; return true; }
	if (S.Equals(TEXT("MedicalRecord"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::MedicalRecord; return true; }
	if (S.Equals(TEXT("CorpseLink"), ESearchCase::IgnoreCase)) { OutProp = ECWCausalProperty::CorpseLink; return true; }
	return false;
}

bool UCWContentRegistrySubsystem::ParseNPCCapabilityName(FName CapName, ECWNPCCapability& OutCap)
{
	FString S = CapName.ToString();
	S.RemoveFromStart(TEXT("Cap."));

	if (S.Equals(TEXT("EnforceLaw"), ESearchCase::IgnoreCase) || S.Equals(TEXT("CanArrest"), ESearchCase::IgnoreCase)) { OutCap = ECWNPCCapability::EnforceLaw; return true; }
	if (S.Equals(TEXT("AnalyzeSubstance"), ESearchCase::IgnoreCase)) { OutCap = ECWNPCCapability::AnalyzeSubstance; return true; }
	if (S.Equals(TEXT("ForgeDocument"), ESearchCase::IgnoreCase)) { OutCap = ECWNPCCapability::ForgeDocument; return true; }
	if (S.Equals(TEXT("TradeTools"), ESearchCase::IgnoreCase)) { OutCap = ECWNPCCapability::TradeTools; return true; }
	if (S.Equals(TEXT("UnlockAccess"), ESearchCase::IgnoreCase) || S.Equals(TEXT("CanUnlock"), ESearchCase::IgnoreCase)) { OutCap = ECWNPCCapability::UnlockAccess; return true; }
	if (S.Equals(TEXT("BlackmailTarget"), ESearchCase::IgnoreCase)) { OutCap = ECWNPCCapability::BlackmailTarget; return true; }
	if (S.Equals(TEXT("HostileRival"), ESearchCase::IgnoreCase)) { OutCap = ECWNPCCapability::HostileRival; return true; }
	return false;
}

TArray<ECWCausalProperty> UCWContentRegistrySubsystem::GetEntityProperties(FName EntityID) const
{
	TArray<ECWCausalProperty> Props;
	if (EntityID.IsNone() || EntityID == FName(TEXT("None")))
	{
		return Props;
	}

	if (const FCWContentItemSpec* Spec = ItemSpecs.Find(EntityID))
	{
		for (const FName& PropName : Spec->CausalProperties)
		{
			ECWCausalProperty Parsed;
			if (ParseCausalPropertyName(PropName, Parsed))
			{
				Props.AddUnique(Parsed);
			}
		}
		for (const FString& TagStr : Spec->CausalTags)
		{
			ECWCausalProperty Parsed;
			if (ParseCausalPropertyName(FName(*TagStr), Parsed))
			{
				Props.AddUnique(Parsed);
			}
		}
		if (Spec->bContraband)
		{
			Props.AddUnique(ECWCausalProperty::Contraband);
		}
		return Props;
	}

	if (EntityID.ToString().Contains(TEXT("Key")))
	{
		Props.AddUnique(ECWCausalProperty::Key);
	}
	return Props;
}

bool UCWContentRegistrySubsystem::ItemHasCausalTag(FName ItemID, const FString& TagName) const
{
	if (const FCWContentItemSpec* Spec = ItemSpecs.Find(ItemID))
	{
		for (const FName& TagNameEntry : Spec->CausalProperties)
		{
			const FString TagStr = TagNameEntry.ToString();
			FString CleanTag = TagStr;
			CleanTag.RemoveFromStart(TEXT("Prop."));
			if (CleanTag.Equals(TagName, ESearchCase::IgnoreCase) || TagStr.Equals(TagName, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		for (const FString& CustomTag : Spec->CausalTags)
		{
			FString CleanCustom = CustomTag;
			CleanCustom.RemoveFromStart(TEXT("Prop."));
			if (CleanCustom.Equals(TagName, ESearchCase::IgnoreCase) || CustomTag.Equals(TagName, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
	}
	ECWCausalProperty Parsed;
	if (ParseCausalPropertyName(FName(*TagName), Parsed))
	{
		return GetEntityProperties(ItemID).Contains(Parsed);
	}
	return false;
}

TArray<ECWNPCCapability> UCWContentRegistrySubsystem::GetNPCCapabilities(FName NPCID) const
{
	TArray<ECWNPCCapability> Caps;
	if (const FCWSceneNPCSpec* Spec = NPCSpecs.Find(NPCID))
	{
		for (const FName& CapName : Spec->Capabilities)
		{
			ECWNPCCapability Parsed;
			if (ParseNPCCapabilityName(CapName, Parsed))
			{
				Caps.AddUnique(Parsed);
			}
		}
	}
	return Caps;
}

bool UCWContentRegistrySubsystem::CanPlantItem(FName ItemID) const
{
	if (const FCWContentItemSpec* Spec = ItemSpecs.Find(ItemID))
	{
		return Spec->bCanPlant;
	}
	return false;
}

bool UCWContentRegistrySubsystem::IsContrabandItem(FName ItemID) const
{
	if (const FCWContentItemSpec* Spec = ItemSpecs.Find(ItemID))
	{
		if (Spec->bContraband)
		{
			return true;
		}
	}
	const TArray<ECWCausalProperty> Props = GetEntityProperties(ItemID);
	return Props.Contains(ECWCausalProperty::Contraband) || Props.Contains(ECWCausalProperty::Toxic);
}

int32 UCWContentRegistrySubsystem::GetHostileRelationThreshold(FName NPCID) const
{
	if (const FCWSceneNPCSpec* Spec = NPCSpecs.Find(NPCID))
	{
		for (const FName& RoleTag : Spec->RoleTags)
		{
			const FString TagStr = RoleTag.ToString();
			if (TagStr.Equals(TEXT("Role.Outlaw"), ESearchCase::IgnoreCase) ||
				TagStr.Equals(TEXT("Role.Fence"), ESearchCase::IgnoreCase) ||
				TagStr.Equals(TEXT("Role.Smuggler"), ESearchCase::IgnoreCase))
			{
				return -75;
			}
		}
	}
	return -50;
}

bool UCWContentRegistrySubsystem::IsRelationHostileForNPC(FName NPCID, int32 RelationScore) const
{
	return RelationScore <= GetHostileRelationThreshold(NPCID);
}

bool UCWContentRegistrySubsystem::IsAuthorityRole(FName RoleTag) const
{
	// [P2-5] 唯一权威入口：标签表 + 派系能力位。删除按 "Guard"/"Authority"/"Law" 子串猜身份的双轨兜底。
	if (RoleTag.IsNone())
	{
		return false;
	}
	if (AuthorityRoleTags.Contains(RoleTag))
	{
		return true;
	}
	if (const FCWContentFactionSpec* Faction = FactionSpecs.Find(RoleTag))
	{
		return Faction->AuthorityCapabilityTags.Num() > 0;
	}
	return false;
}

bool UCWContentRegistrySubsystem::IsAuthorityNPC(const ACWNPCCharacter* NPC)
{
	if (!NPC)
	{
		return false;
	}
	const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(NPC);
	if (!Registry)
	{
		return false;
	}
	const FName RoleTag = NPC->SpecialStats ? NPC->SpecialStats->RoleName : NAME_None;
	return Registry->IsNPCAuthority(NPC->NPCID, RoleTag, NPC->Capabilities);
}

const FCWContentFactionSpec* UCWContentRegistrySubsystem::FindFactionOfEntity(FName EntityID) const
{
	if (EntityID.IsNone())
	{
		return nullptr;
	}
	if (const FCWContentFactionSpec* Direct = FactionSpecs.Find(EntityID))
	{
		return Direct;
	}
	if (const FCWSceneNPCSpec* NPC = NPCSpecs.Find(EntityID))
	{
		if (!NPC->FactionTag.IsNone())
		{
			return FactionSpecs.Find(NPC->FactionTag);
		}
	}
	// [P2-5] 程序化生成的 NPC（不在内容包 NPCSpecs 内）经运行时登记解析派系
	if (const FName* RegisteredFaction = EntityFactionOverrides.Find(EntityID))
	{
		return FactionSpecs.Find(*RegisteredFaction);
	}
	return nullptr;
}

void UCWContentRegistrySubsystem::RegisterEntityFaction(FName EntityID, FName FactionID)
{
	if (EntityID.IsNone() || FactionID.IsNone())
	{
		return;
	}
	EntityFactionOverrides.Add(EntityID, FactionID);
}

void UCWContentRegistrySubsystem::UnregisterEntityFaction(FName EntityID)
{
	if (EntityID.IsNone())
	{
		return;
	}
	EntityFactionOverrides.Remove(EntityID);
}

bool UCWContentRegistrySubsystem::IsNPCAuthority(FName NPCID, FName RoleTag, const TArray<FName>& ExtraCapabilities) const
{
	if (IsAuthorityRole(RoleTag))
	{
		return true;
	}
	if (const FCWSceneNPCSpec* Spec = NPCSpecs.Find(NPCID))
	{
		for (const FName& Tag : Spec->RoleTags)
		{
			if (Tag == FName(TEXT("Role.Authority")) || Tag == FName(TEXT("Role.Guard")) || AuthorityRoleTags.Contains(Tag))
			{
				return true;
			}
		}
		for (const FName& Cap : Spec->Capabilities)
		{
			ECWNPCCapability Parsed;
			if (ParseNPCCapabilityName(Cap, Parsed) && Parsed == ECWNPCCapability::EnforceLaw)
			{
				return true;
			}
		}
	}
	for (const FName& Extra : ExtraCapabilities)
	{
		ECWNPCCapability Parsed;
		if (ParseNPCCapabilityName(Extra, Parsed) && Parsed == ECWNPCCapability::EnforceLaw)
		{
			return true;
		}
	}
	return false;
}

FString UCWContentRegistrySubsystem::ResolveEntityDisplayName(FName EntityID) const
{
	if (EntityID.IsNone())
	{
		return TEXT("");
	}
	if (const FString* Direct = EntityDisplayNames.Find(EntityID))
	{
		return *Direct;
	}
	if (const FCWContentItemSpec* Item = ItemSpecs.Find(EntityID))
	{
		if (!Item->DisplayName.IsEmpty()) { return Item->DisplayName; }
	}
	if (const FCWSceneNPCSpec* NPC = NPCSpecs.Find(EntityID))
	{
		if (!NPC->DisplayName.IsEmpty()) { return NPC->DisplayName.ToString(); }
	}
	if (const FCWContentZoneSpec* Zone = ZoneSpecs.Find(EntityID))
	{
		if (!Zone->DisplayName.IsEmpty()) { return Zone->DisplayName; }
	}
	if (const FCWScenePropSpec* Prop = PropSpecs.Find(EntityID))
	{
		if (!Prop->DisplayName.IsEmpty()) { return Prop->DisplayName.ToString(); }
	}
	if (const FCWContentFactionSpec* Faction = FactionSpecs.Find(EntityID))
	{
		if (!Faction->DisplayName.IsEmpty()) { return Faction->DisplayName; }
	}
	return EntityID.ToString();
}

bool UCWContentRegistrySubsystem::TryFindZoneArchwayWaypoint(FName ZoneID, const FVector& ActorLocation, FVector& OutWaypoint) const
{
	if (const FCWContentZoneSpec* Zone = ZoneSpecs.Find(ZoneID))
	{
		for (const FCWContentZoneArchway& Arch : Zone->ArchwayFallbacks)
		{
			const bool bMatchX = (Arch.AxisRangeMax.X <= Arch.AxisRangeMin.X) ||
				(ActorLocation.X >= Arch.AxisRangeMin.X && ActorLocation.X <= Arch.AxisRangeMax.X);
			const bool bMatchY = (Arch.AxisRangeMax.Y <= Arch.AxisRangeMin.Y) ||
				(ActorLocation.Y >= Arch.AxisRangeMin.Y && ActorLocation.Y <= Arch.AxisRangeMax.Y);
			if (bMatchX && bMatchY)
			{
				OutWaypoint = Arch.Location;
				return true;
			}
		}
		if (Zone->ArchwayFallbacks.Num() > 0)
		{
			OutWaypoint = Zone->ArchwayFallbacks[0].Location;
			return true;
		}
		OutWaypoint = Zone->Center;
		return !Zone->Center.IsNearlyZero();
	}
	return false;
}

bool UCWContentRegistrySubsystem::IsPropagatableEventTag(const FGameplayTag& EventTag) const
{
	if (!EventTag.IsValid())
	{
		return false;
	}
	const FString TagStr = EventTag.ToString();
	if (PropagatableEventTagPrefixes.Num() > 0)
	{
		for (const FString& Prefix : PropagatableEventTagPrefixes)
		{
			if (!Prefix.IsEmpty() && TagStr.StartsWith(Prefix))
			{
				return true;
			}
		}
		return false;
	}
	return TagStr.StartsWith(TEXT("Act.Crime")) ||
		TagStr.StartsWith(TEXT("Act.Combat.Eliminated")) ||
		TagStr.StartsWith(TEXT("Act.Combat.Death")) ||
		TagStr.StartsWith(TEXT("Act.Item.Planted"));
}

const FCWContentInteractionRule* UCWContentRegistrySubsystem::FindInteractionRule(
	FName TriggerAction,
	FName ActorNPCID,
	FName TargetID,
	FName RequiredItemOrFactID) const
{
	for (const FCWContentInteractionRule& Rule : InteractionRules)
	{
		if (Rule.TriggerAction != TriggerAction) { continue; }
		if (!Rule.ActorNPCID.IsNone() && !ActorNPCID.IsNone() && Rule.ActorNPCID != ActorNPCID) { continue; }
		if (!Rule.TargetID.IsNone() && !TargetID.IsNone() && Rule.TargetID != TargetID) { continue; }
		if (!Rule.RequiredItemOrFactID.IsNone() && !RequiredItemOrFactID.IsNone() && Rule.RequiredItemOrFactID != RequiredItemOrFactID) { continue; }
		return &Rule;
	}
	return nullptr;
}

FString UCWContentRegistrySubsystem::GetLLMPrompt(const FString& Key, const FString& DefaultValue) const
{
	if (const FString* Found = LLMSystemPrompts.Find(Key))
	{
		return *Found;
	}
	return DefaultValue;
}

FString UCWContentRegistrySubsystem::GetMetadataString(FName Key, const FString& DefaultValue) const
{
	if (const FString* Found = MetadataStrings.Find(Key))
	{
		return *Found;
	}
	return DefaultValue;
}

FString UCWContentRegistrySubsystem::ResolveMetadataString(const UObject* WorldContext, FName Key, const FString& DefaultValue)
{
	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(WorldContext))
	{
		return Registry->GetMetadataString(Key, DefaultValue);
	}
	return DefaultValue;
}

FString UCWContentRegistrySubsystem::ResolveEntityDisplayName(const UObject* WorldContext, FName EntityID, const FString& DefaultValue)
{
	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(WorldContext))
	{
		if (const FString* Found = Registry->EntityDisplayNames.Find(EntityID))
		{
			if (!Found->IsEmpty())
			{
				return *Found;
			}
		}
	}
	return DefaultValue;
}
