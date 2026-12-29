// Copyright TheCovertWeb Project. All Rights Reserved.
// Split from CWNPCCharacter.cpp: component accessors, perception forwarding & combat/life-cycle.

#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacterAnimSetDataAsset.h"
#include "Character/CWActionPresentationDataAsset.h"
#include "Core/CWProjectSettings.h"
#include "Character/CWGestureLibraryDataAsset.h"
#include "Character/CWNPCVisualProfileDataAsset.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Character/CWNPCPerceptionComponent.h"
#include "Character/CWNPCCombatLibrary.h"
#include "AI/CWTerritoryEscalationComponent.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "AI/CWNPCPlannerComponent.h"
#include "Camera/CameraComponent.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWWeaponDataAsset.h"
#include "EngineUtils.h"
#include "Character/CWCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Interaction/CWSmartObjectComponent.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Interaction/CWActionRuleSetDataAsset.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "Dialogue/CWDialogueTypes.h"
#include "Dialogue/CWDialogueSession.h"
#include "DrawDebugHelpers.h"
#include "Core/CWLog.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCAIDataAsset.h"


UCWNPCPerceptionComponent* ACWNPCCharacter::GetPerceptionComponent() const
{
	if (PerceptionComponent)
	{
		return PerceptionComponent;
	}
	return FindComponentByClass<UCWNPCPerceptionComponent>();
}

UCWNPCCognitiveComponent* ACWNPCCharacter::GetCognitiveComponent() const
{
	if (CognitiveComponent)
	{
		return CognitiveComponent;
	}
	return FindComponentByClass<UCWNPCCognitiveComponent>();
}

UCWNPCMemoryComponent* ACWNPCCharacter::GetMemoryComponent() const
{
	if (MemoryComponent)
	{
		return MemoryComponent;
	}
	return FindComponentByClass<UCWNPCMemoryComponent>();
}

UCWNPCPlannerComponent* ACWNPCCharacter::GetPlannerComponent() const
{
	if (PlannerComponent)
	{
		return PlannerComponent;
	}
	return FindComponentByClass<UCWNPCPlannerComponent>();
}

// ==========================================
// 感知组件转发（由 UCWNPCPerceptionComponent 承载）
// ==========================================

bool ACWNPCCharacter::CanSeeLocation(const FVector& TargetLocation, float MaxSightDistance, float FieldOfViewDegrees, const AActor* ExtraIgnoreActor) const
{
	const UCWNPCPerceptionComponent* Perc = GetPerceptionComponent();
	return Perc ? Perc->CanSeeLocation(TargetLocation, MaxSightDistance, FieldOfViewDegrees, ExtraIgnoreActor) : false;
}

bool ACWNPCCharacter::CanSeeActor(const AActor* TargetActor, float MaxSightDistance, float FieldOfViewDegrees) const
{
	const UCWNPCPerceptionComponent* Perc = GetPerceptionComponent();
	return Perc ? Perc->CanSeeActor(TargetActor, MaxSightDistance, FieldOfViewDegrees) : false;
}

void ACWNPCCharacter::NotifyNearbyAlliesOfAttack(AActor* Attacker)
{
	if (UCWNPCPerceptionComponent* Perc = GetPerceptionComponent())
	{
		Perc->NotifyNearbyAlliesOfAttack(Attacker);
	}
}

void ACWNPCCharacter::DrawPerceptionDebug(float DeltaTime)
{
	if (UCWNPCPerceptionComponent* Perc = GetPerceptionComponent())
	{
		Perc->DrawPerceptionDebug(DeltaTime);
	}
}

// ==========================================
// 战斗与生命周期接口及工具库转发
// ==========================================

UCWCombatComponent* ACWNPCCharacter::GetCombatComponent() const
{
	// 指针自愈：蓝图 CDO 序列化残留时按组件类回查，确保 NPC 迎击/受击结算永远能拿到战斗组件
	if (CombatComponent)
	{
		return CombatComponent;
	}
	return FindComponentByClass<UCWCombatComponent>();
}

USceneComponent* ACWNPCCharacter::GetWeaponMeshComponent() const
{
	// 动作系统极简解耦：移除物理武器网格体挂载，返回 nullptr 触发纯人体解剖学骨骼扫掠 (拳峰/脚尖自适应追踪)
	return nullptr;
}

TArray<FName> ACWNPCCharacter::GetWeaponTraceSockets() const
{
	// 徒手攻击：由人体解剖学骨骼自适应判定（返回空让采样器自适应走人体解剖学精准骨骼采样）
	return TArray<FName>();
}


FVector ACWNPCCharacter::GetOverheadPromptLocation() const
{
	return GetActorLocation() + FVector(0.f, 0.f, 115.f);
}

FVector ACWNPCCharacter::GetLockOnTargetLocation() const
{
	return GetActorLocation() + FVector(0.f, 0.f, 45.f);
}

void ACWNPCCharacter::OnPoiseBreak(AActor* Attacker)
{
	const ACWNPCCharacter* AttackerNPC = Cast<ACWNPCCharacter>(Attacker);
	const FString AttackerLabel = AttackerNPC
		? FString::Printf(TEXT("%s(%s)"), *AttackerNPC->NPCID.ToString(), *AttackerNPC->DisplayName.ToString())
		: (Attacker ? Attacker->GetName() : TEXT("None"));
	UE_LOG(LogCW, Log, TEXT("[NPC %s(%s)] Poise broken by %s!"), *NPCID.ToString(), *DisplayName.ToString(), *AttackerLabel);
	SetBodyTelegraphTint(FLinearColor::White, false);
	TriggerBodyVisualFlash(FLinearColor(1.0f, 0.76f, 0.08f), 0.30f);
}

void ACWNPCCharacter::OnParrySuccess(AActor* Attacker)
{
	UE_LOG(LogCW, Log, TEXT("[NPC %s] Parried attack from %s!"), *NPCID.ToString(), Attacker ? *Attacker->GetName() : TEXT("None"));
	SetBodyTelegraphTint(FLinearColor::White, false);
	TriggerBodyVisualFlash(FLinearColor(1.0f, 0.85f, 0.20f), 0.24f);
}

void ACWNPCCharacter::OnDeflected(const FVector& HitPoint, const FVector& HitNormal)
{
	UE_LOG(LogCW, Log, TEXT("[NPC %s] Attack deflected at %s!"), *NPCID.ToString(), *HitPoint.ToString());
	SetBodyTelegraphTint(FLinearColor::White, false);
	TriggerBodyVisualFlash(FLinearColor(0.20f, 0.65f, 1.0f), 0.22f);
}

bool ACWNPCCharacter::IsInvulnerable() const
{
	return CombatComponent && CombatComponent->bIsIFrameActive;
}

bool ACWNPCCharacter::IsAttacking() const
{
	if (bIsNPCAttacking)
	{
		return true;
	}
	if (CombatComponent && CombatComponent->IsAttackMontagePlaying())
	{
		return true;
	}
	return false;
}

bool ACWNPCCharacter::RequestCombatLightAttack()
{
	return CombatComponent ? CombatComponent->RequestLightAttack() : false;
}

bool ACWNPCCharacter::RequestCombatHeavyAttack()
{
	return CombatComponent ? CombatComponent->RequestHeavyAttack() : false;
}

bool ACWNPCCharacter::RequestCombatWeaponArt()
{
	return CombatComponent ? CombatComponent->RequestWeaponArt() : false;
}

bool ACWNPCCharacter::RequestCombatDodge(const FVector& Direction)
{
	return CombatComponent ? CombatComponent->RequestDodge(Direction) : false;
}

void ACWNPCCharacter::RequestCombatBlock(bool bEnable)
{
	if (CombatComponent)
	{
		CombatComponent->RequestBlock(bEnable);
	}
}

bool ACWNPCCharacter::RequestCombatParry()
{
	return CombatComponent ? CombatComponent->RequestParry() : false;
}

FName ACWNPCCharacter::GetPocketContainerID() const
{
	return FName(*FString::Printf(TEXT("Pocket_%s"), *NPCID.ToString()));
}

void ACWNPCCharacter::ReceiveDamage(float DamageAmount, AActor* Attacker, float PoiseDamageOverride)
{
	UCWNPCCombatLibrary::ReceiveDamage(this, DamageAmount, Attacker, PoiseDamageOverride);
}

bool ACWNPCCharacter::TriggerMeleeAttack(AActor* TargetActor)
{
	return UCWNPCCombatLibrary::TriggerMeleeAttack(this, TargetActor);
}

void ACWNPCCharacter::Die()
{
	if (ACWAIController* AI = GetCWAIController())
	{
		AI->ReleaseActiveSmartObjectSlot();
	}
	UCWNPCCombatLibrary::Die(this);
}

void ACWNPCCharacter::InitializePocketContainer()
{
	UCWNPCCombatLibrary::InitializePocketContainer(this);
}

void ACWNPCCharacter::Revive()
{
	UCWNPCCombatLibrary::Revive(this);
}

void ACWNPCCharacter::EquipWeapon(UCWWeaponDataAsset* WeaponData)
{
	UCWNPCCombatLibrary::EquipWeapon(this, WeaponData);
}

void ACWNPCCharacter::HandleWeaponEquipped(UCWWeaponDataAsset* WeaponData)
{
	UCWNPCCombatLibrary::HandleWeaponEquipped(this, WeaponData);
}
