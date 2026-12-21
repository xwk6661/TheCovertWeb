// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Simulation/CWSpecialStatsComponent.h"

namespace CWQuestWebHelper
{
	inline int32 EvaluateSkillScore(const UCWSpecialStatsComponent* Stats, FName SkillName)
	{
		if (!Stats || SkillName.IsNone())
		{
			return 0;
		}
		const FString S = SkillName.ToString();
		if (S.Equals(TEXT("Strength"), ESearchCase::IgnoreCase)) return Stats->Strength * 10;
		if (S.Equals(TEXT("Perception"), ESearchCase::IgnoreCase)) return Stats->Perception * 10;
		if (S.Equals(TEXT("Endurance"), ESearchCase::IgnoreCase)) return Stats->Endurance * 10;
		if (S.Equals(TEXT("Charisma"), ESearchCase::IgnoreCase)) return Stats->Charisma * 10;
		if (S.Equals(TEXT("Intelligence"), ESearchCase::IgnoreCase)) return Stats->Intelligence * 10;
		if (S.Equals(TEXT("Agility"), ESearchCase::IgnoreCase)) return Stats->Agility * 10;
		if (S.Equals(TEXT("Luck"), ESearchCase::IgnoreCase)) return Stats->Luck * 10;
		return Stats->GetDerivedSkill(SkillName);
	}

	inline FName ParseDealCompletedFactKey(FName HookOrDealID)
	{
		return FName(*FString::Printf(TEXT("Fact.DealCompleted.%s"), *HookOrDealID.ToString()));
	}
}
