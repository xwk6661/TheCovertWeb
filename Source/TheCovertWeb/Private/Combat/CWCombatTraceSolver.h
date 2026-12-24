// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Core/CWTypes.h"
#include "Combat/CWCombatTypes.h"
#include "AI/CWAIPackageTypes.h"
#include "CWCombatTraceSolver.generated.h"

class UCWCombatComponent;
class AActor;
class UAnimSequenceBase;

/** @brief 战斗骨骼扫掠判定、命中结算、顿帧弹反与伤害提交工具库 */
UCLASS()
class THECOVERTWEB_API UCWCombatTraceSolver : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	static bool ExecuteAttack(UCWCombatComponent* Combat, const FCWAttackData& AttackData);
	static void ProcessPrecisionHit(UCWCombatComponent* Combat, const FHitResult& SweepHit, const FVector& SwingDirection, float Damage, float PoiseDamage);
	static void TriggerHitStop(UCWCombatComponent* Combat, float Duration, float TimeDilation);
	static void RestoreTimeDilation(UCWCombatComponent* Combat);
	static void TriggerDeflection(UCWCombatComponent* Combat, const FVector& ImpactPoint, const FVector& ImpactNormal);
	static void RecoverFromParry(UCWCombatComponent* Combat);
	static void RecoverFromStagger(UCWCombatComponent* Combat);
	static void RecoverFromRiposte(UCWCombatComponent* Combat);
	static void RecoverFromActiveDamage(UCWCombatComponent* Combat);
	static bool HasWeaponTraceNotify(const UCWCombatComponent* Combat, const UAnimSequenceBase* AnimAsset);
	static void ExecuteFallbackHitWindow(UCWCombatComponent* Combat);
	static void PerformNativeWeaponSweep(UCWCombatComponent* Combat, float Damage, float PoiseDamage);
	static void StopBlockMontage(UCWCombatComponent* Combat);
	static void StopParryMontage(UCWCombatComponent* Combat);
	static void CommitDamage(UCWCombatComponent* Combat, AActor* Victim, AActor* Attacker, float Damage, float PoiseDamage);
	static void TriggerRiposteImpactFeedback(UCWCombatComponent* Combat, AActor* Target, float DamageDealt);
	static void ConsumeBufferedCombatAction(UCWCombatComponent* Combat);
	static void FinishActiveAttackMontage(UCWCombatComponent* Combat);
};
