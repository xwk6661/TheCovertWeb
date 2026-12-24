// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Combat/CWAnimNotifyStateWeaponTrace.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/ICWCombatEntityInterface.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "CollisionQueryParams.h"
#include "DrawDebugHelpers.h"

UCWAnimNotifyStateWeaponTrace::UCWAnimNotifyStateWeaponTrace()
{
	TraceRadius = 7.0f;
	DamageOverride = 0.0f;
	PoiseDamageOverride = 0.0f;

	SocketNames.Add(FName(TEXT("weapon_base")));
	SocketNames.Add(FName(TEXT("weapon_mid")));
	SocketNames.Add(FName(TEXT("weapon_tip")));
}

void UCWAnimNotifyStateWeaponTrace::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	if (!MeshComp) return;

	AActor* OwnerActor = MeshComp->GetOwner();
	if (!OwnerActor) return;

	// 获取武器网格体与插槽点
	USceneComponent* WeaponComp = nullptr;
	TArray<FName> ActiveSockets = SocketNames;

	UCWCombatComponent* CombatComp = OwnerActor->FindComponentByClass<UCWCombatComponent>();
	if (CombatComp && CombatComp->GetPendingAttackData().CustomTraceSockets.Num() > 0)
	{
		ActiveSockets = CombatComp->GetPendingAttackData().CustomTraceSockets;
	}
	else if (ICWCombatEntityInterface* Entity = Cast<ICWCombatEntityInterface>(OwnerActor))
	{
		WeaponComp = Entity->GetWeaponMeshComponent();
		TArray<FName> InterfaceSockets = Entity->GetWeaponTraceSockets();
		if (InterfaceSockets.Num() > 0)
		{
			ActiveSockets = InterfaceSockets;
		}
	}

	if (!WeaponComp)
	{
		WeaponComp = MeshComp;
	}

	// 清理已销毁的 MeshComp 弱引用记录，防止 Map 长期积累过期键
	for (auto It = PreviousSocketPositionsMap.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) { It.RemoveCurrent(); }
	}
	for (auto It = HitActorsMap.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) { It.RemoveCurrent(); }
	}
	for (auto It = LastLimbSocketMap.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) { It.RemoveCurrent(); }
	}

	FName SelectedLimb = NAME_None;
	TArray<FVector> StartPositions = SampleSocketLocations(WeaponComp, MeshComp, ActiveSockets, OwnerActor, SelectedLimb);
	PreviousSocketPositionsMap.Add(MeshComp, StartPositions);
	HitActorsMap.Add(MeshComp, TSet<TWeakObjectPtr<AActor>>());
	LastLimbSocketMap.Add(MeshComp, SelectedLimb);

	// 驱动战斗组件进入活跃判定状态
	if (CombatComp)
	{
		CombatComp->SetCombatState(ECWCombatActionState::ActiveDamage);
	}
}

void UCWAnimNotifyStateWeaponTrace::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);

	if (!MeshComp) return;
	UWorld* World = MeshComp->GetWorld();
	if (!World) return;

	AActor* OwnerActor = MeshComp->GetOwner();
	if (!OwnerActor) return;

	USceneComponent* WeaponComp = nullptr;
	TArray<FName> ActiveSockets = SocketNames;

	UCWCombatComponent* CombatComp = OwnerActor->FindComponentByClass<UCWCombatComponent>();
	if (CombatComp && CombatComp->GetPendingAttackData().CustomTraceSockets.Num() > 0)
	{
		ActiveSockets = CombatComp->GetPendingAttackData().CustomTraceSockets;
	}
	else if (ICWCombatEntityInterface* Entity = Cast<ICWCombatEntityInterface>(OwnerActor))
	{
		WeaponComp = Entity->GetWeaponMeshComponent();
		TArray<FName> InterfaceSockets = Entity->GetWeaponTraceSockets();
		if (InterfaceSockets.Num() > 0)
		{
			ActiveSockets = InterfaceSockets;
		}
	}

	if (!WeaponComp)
	{
		WeaponComp = MeshComp;
	}

	FName SelectedLimb = NAME_None;
	TArray<FVector> CurrentPositions = SampleSocketLocations(WeaponComp, MeshComp, ActiveSockets, OwnerActor, SelectedLimb);
	TWeakObjectPtr<USkeletalMeshComponent> WeakMesh(MeshComp);
	if (!PreviousSocketPositionsMap.Contains(WeakMesh) || !HitActorsMap.Contains(WeakMesh))
	{
		return;
	}

	// 将上一帧坐标拷入局部数组，避免 ProcessPrecisionHit 重入触发 NotifyEnd/NotifyBegin 引起 TMap 重哈希悬空指针
	TArray<FVector> PrevPositions = PreviousSocketPositionsMap.FindChecked(WeakMesh);
	const FName PrevLimb = LastLimbSocketMap.FindRef(WeakMesh);
	if (PrevLimb != SelectedLimb)
	{
		// 左右拳/左右脚切换帧只重置锚点，禁止跨躯干拉线扫掠
		PrevPositions = CurrentPositions;
	}

	const FCWAttackData& PendingAtk = CombatComp ? CombatComp->GetPendingAttackData() : FCWAttackData();
	const float DefaultBaseDMG = (CombatComp && PendingAtk.BaseDamage > 0.0f) ? PendingAtk.BaseDamage : 25.0f;
	const float DefaultPoiseDMG = (CombatComp && PendingAtk.PoiseDamage > 0.0f) ? PendingAtk.PoiseDamage : 35.0f;
	const float BaseDMG = DamageOverride > 0.0f ? DamageOverride : DefaultBaseDMG;
	const float PoiseDMG = PoiseDamageOverride > 0.0f ? PoiseDamageOverride : DefaultPoiseDMG;

	auto PassesTorsoGate = [CombatComp](const FHitResult& Hit, AActor* Victim) -> bool
	{
		if (ACharacter* VictimChar = Cast<ACharacter>(Victim))
		{
			USkeletalMeshComponent* VictimMesh = VictimChar->GetMesh();
			const FVector CoreLoc = (VictimMesh && VictimMesh->DoesSocketExist(FName(TEXT("spine_03"))))
				? VictimMesh->GetSocketLocation(FName(TEXT("spine_03")))
				: VictimChar->GetActorLocation();
			const bool bIsKickAttack = CombatComp && CombatComp->IsAttackKickType(CombatComp->GetPendingAttackData());
			const float MaxDist = bIsKickAttack ? 110.0f : 75.0f;
			return FVector::Dist2D(Hit.ImpactPoint, CoreLoc) <= MaxDist;
		}
		return true;
	};

	FCollisionQueryParams QueryParams;
	QueryParams.AddIgnoredActor(OwnerActor);
	QueryParams.bTraceComplex = true;
	QueryParams.bReturnPhysicalMaterial = false;

	TWeakObjectPtr<UCWCombatComponent> WeakCombat(CombatComp);
	TWeakObjectPtr<AActor> WeakOwner(OwnerActor);

	// 对每一个插槽，从上一帧位置向当前帧位置扫掠球体
	for (int32 i = 0; i < CurrentPositions.Num(); ++i)
	{
		FVector StartPos = PrevPositions.IsValidIndex(i) ? PrevPositions[i] : CurrentPositions[i];
		FVector EndPos = CurrentPositions[i];
		FVector SwingDir = (EndPos - StartPos).GetSafeNormal();
		if (SwingDir.IsNearlyZero())
		{
			SwingDir = OwnerActor->GetActorForwardVector();
		}

		TArray<FHitResult> HitResults;
		bool bHit = World->SweepMultiByChannel(
			HitResults,
			StartPos,
			EndPos,
			FQuat::Identity,
			ECC_Pawn,
			FCollisionShape::MakeSphere(TraceRadius),
			QueryParams
		);

		if (bHit)
		{
			for (const FHitResult& Hit : HitResults)
			{
				AActor* Victim = Hit.GetActor();
				if (!Victim || Victim == WeakOwner.Get())
				{
					continue;
				}
				if (!PassesTorsoGate(Hit, Victim))
				{
					continue;
				}

				// 每次提交命中前重新查找 TMap，杜绝重入后的悬空引用
				TSet<TWeakObjectPtr<AActor>>* LiveHitActors = HitActorsMap.Find(WeakMesh);
				if (!LiveHitActors || LiveHitActors->Contains(Victim))
				{
					continue;
				}
				LiveHitActors->Add(Victim);

				if (UCWCombatComponent* LiveCombat = WeakCombat.Get())
				{
					LiveCombat->ProcessPrecisionHit(Hit, SwingDir, BaseDMG, PoiseDMG);
				}
			}
		}
	}

	// 插槽之间横向连线扫掠 (防止在两插槽之间的极薄刀锋穿透目标)
	for (int32 i = 0; i < CurrentPositions.Num() - 1; ++i)
	{
		FVector SegmentStart = CurrentPositions[i];
		FVector SegmentEnd = CurrentPositions[i + 1];
		FVector SwingDir = (SegmentEnd - SegmentStart).GetSafeNormal();
		if (SwingDir.IsNearlyZero() && WeakOwner.IsValid())
		{
			SwingDir = WeakOwner->GetActorForwardVector();
		}

		TArray<FHitResult> EdgeHits;
		bool bEdgeHit = World->SweepMultiByChannel(
			EdgeHits,
			SegmentStart,
			SegmentEnd,
			FQuat::Identity,
			ECC_Pawn,
			FCollisionShape::MakeSphere(TraceRadius * 0.8f),
			QueryParams
		);

		if (bEdgeHit)
		{
			for (const FHitResult& Hit : EdgeHits)
			{
				AActor* Victim = Hit.GetActor();
				if (!Victim || Victim == WeakOwner.Get())
				{
					continue;
				}
				if (!PassesTorsoGate(Hit, Victim))
				{
					continue;
				}

				TSet<TWeakObjectPtr<AActor>>* LiveHitActors = HitActorsMap.Find(WeakMesh);
				if (!LiveHitActors || LiveHitActors->Contains(Victim))
				{
					continue;
				}
				LiveHitActors->Add(Victim);

				if (UCWCombatComponent* LiveCombat = WeakCombat.Get())
				{
					LiveCombat->ProcessPrecisionHit(Hit, SwingDir, BaseDMG, PoiseDMG);
				}
			}
		}
	}

	// 动态扫掠轨迹与立体切削体积调试可视化 (按 B 键切换)
	const bool bDebugVisuals = UCWCombatComponent::IsGlobalCombatDebugEnabled() && !FParse::Param(FCommandLine::Get(), TEXT("aiwbench"));
	if (bDebugVisuals)
	{
		for (int32 i = 0; i < CurrentPositions.Num(); ++i)
		{
			const FVector StartPos = PrevPositions.IsValidIndex(i) ? PrevPositions[i] : CurrentPositions[i];
			const FVector EndPos = CurrentPositions[i];

			// 绘制当前帧采样球体 (留存 1.2s，慢放时清晰呈现动态立体打击弧面)
			DrawDebugSphere(World, EndPos, TraceRadius, 10, FColor::Cyan, false, 1.2f, 0, 1.2f);

			// 绘制帧间位移轨迹线
			DrawDebugLine(World, StartPos, EndPos, FColor(0, 240, 255), false, 1.2f, 0, 1.8f);

			// 绘制帧间扫掠立体胶囊线框 (呈现 3D 切削体积)
			const FVector Delta = EndPos - StartPos;
			const float DeltaLen = Delta.Size();
			if (DeltaLen > 1.0f)
			{
				const FVector Center = (StartPos + EndPos) * 0.5f;
				const FQuat CapsuleRot = FRotationMatrix::MakeFromZ(Delta.GetSafeNormal()).ToQuat();
				DrawDebugCapsule(World, Center, DeltaLen * 0.5f + TraceRadius, TraceRadius, CapsuleRot, FColor(0, 220, 255, 120), false, 1.2f, 0, 0.8f);
			}
		}

		// 绘制相邻采样点之间的横向切削线
		for (int32 i = 0; i < CurrentPositions.Num() - 1; ++i)
		{
			DrawDebugLine(World, CurrentPositions[i], CurrentPositions[i + 1], FColor::Cyan, false, 1.0f, 0, 1.8f);
		}
	}

	// 更新上一帧位置（仅在该次通知仍存活于 Map 中时写回，避免被重入 NotifyEnd 移除后重新写入残留）
	if (TArray<FVector>* LivePrevPositions = PreviousSocketPositionsMap.Find(WeakMesh))
	{
		*LivePrevPositions = MoveTemp(CurrentPositions);
	}
	if (FName* LiveLimb = LastLimbSocketMap.Find(WeakMesh))
	{
		*LiveLimb = SelectedLimb;
	}
}

void UCWAnimNotifyStateWeaponTrace::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	if (!MeshComp) return;

	PreviousSocketPositionsMap.Remove(MeshComp);
	HitActorsMap.Remove(MeshComp);
	LastLimbSocketMap.Remove(MeshComp);

	AActor* OwnerActor = MeshComp->GetOwner();
	if (OwnerActor)
	{
		UCWCombatComponent* CombatComp = OwnerActor->FindComponentByClass<UCWCombatComponent>();
		if (CombatComp && CombatComp->CurrentCombatState == ECWCombatActionState::ActiveDamage)
		{
			CombatComp->SetCombatState(ECWCombatActionState::Recovery);
		}
	}
}

TArray<FVector> UCWAnimNotifyStateWeaponTrace::SampleSocketLocations(USceneComponent* WeaponComp, USkeletalMeshComponent* MeshComp, const TArray<FName>& InSocketNames, AActor* OwnerActor, FName& OutSelectedLimb) const
{
	OutSelectedLimb = NAME_None;
	TArray<FVector> Locations;

	// 1. 若配置了特定插槽名称，优先在武器组件与骨骼网格体中查找
	for (const FName& SName : InSocketNames)
	{
		if (WeaponComp && WeaponComp != MeshComp && WeaponComp->DoesSocketExist(SName))
		{
			Locations.Add(WeaponComp->GetSocketLocation(SName));
		}
		else if (MeshComp && MeshComp->DoesSocketExist(SName))
		{
			Locations.Add(MeshComp->GetSocketLocation(SName));
		}
	}

	// 1.5 若武器网格体拥有 Blade_Base 与 Blade_Tip 刀刃插槽，沿刃长插值生成连续完整的 5 点物理切削刃线
	if (WeaponComp && WeaponComp != MeshComp && WeaponComp->DoesSocketExist(FName(TEXT("Blade_Base"))) && WeaponComp->DoesSocketExist(FName(TEXT("Blade_Tip"))))
	{
		const FVector PBase = WeaponComp->GetSocketLocation(FName(TEXT("Blade_Base")));
		const FVector PTip  = WeaponComp->GetSocketLocation(FName(TEXT("Blade_Tip")));
		Locations.Empty();
		for (int32 i = 0; i < 5; ++i)
		{
			Locations.Add(FMath::Lerp(PBase, PTip, (float)i / 4.0f));
		}
	}

	// 2. 如果插槽列表未匹配到（例如徒手状态使用默认的 weapon_base/mid/tip，或空列表）
	// 则基于人体解剖学：自动识别当前是挥拳还是踢腿，沿骨骼发力轴采样 3 个立体判定球
	if (Locations.Num() == 0 && MeshComp && OwnerActor)
	{
		UCWCombatComponent* CombatComp = OwnerActor->FindComponentByClass<UCWCombatComponent>();
		const bool bIsKick = CombatComp && CombatComp->IsAttackKickType(CombatComp->GetPendingAttackData());
		const FVector Forward = OwnerActor->GetActorForwardVector();
		const FVector PelvisLoc = MeshComp->DoesSocketExist(FName(TEXT("pelvis")))
			? MeshComp->GetSocketLocation(FName(TEXT("pelvis")))
			: OwnerActor->GetActorLocation();

		if (bIsKick)
		{
			FName FootSocket = FName(TEXT("foot_r"));
			FName KneeSocket = FName(TEXT("calf_r"));
			FName BallSocket = FName(TEXT("ball_r"));

			// 左右腿伸展度自适应检测
			if (MeshComp->DoesSocketExist(FName(TEXT("foot_l"))))
			{
				const float DotR = FVector::DotProduct(MeshComp->GetSocketLocation(FName(TEXT("foot_r"))) - PelvisLoc, Forward);
				const float DotL = FVector::DotProduct(MeshComp->GetSocketLocation(FName(TEXT("foot_l"))) - PelvisLoc, Forward);
				if (DotL > DotR + 15.0f)
				{
					FootSocket = FName(TEXT("foot_l"));
					KneeSocket = FName(TEXT("calf_l"));
					BallSocket = FName(TEXT("ball_l"));
				}
			}

			if (MeshComp->DoesSocketExist(FootSocket))
			{
				OutSelectedLimb = FootSocket;
				const FVector FootLoc = MeshComp->GetSocketLocation(FootSocket);
				FVector LegDir = Forward;
				if (MeshComp->DoesSocketExist(KneeSocket))
				{
					const FVector KneeLoc = MeshComp->GetSocketLocation(KneeSocket);
					const FVector CalfDir = (FootLoc - KneeLoc).GetSafeNormal();
					if (!CalfDir.IsNearlyZero())
					{
						LegDir = CalfDir;
					}
				}

				if (MeshComp->DoesSocketExist(BallSocket))
				{
					const FVector BallLoc = MeshComp->GetSocketLocation(BallSocket);
					FVector ToeDir = (BallLoc - FootLoc).GetSafeNormal();
					if (ToeDir.IsNearlyZero())
					{
						ToeDir = LegDir;
					}
					// 沿踢击骨骼朝向：脚踝 -> 脚掌/脚背 -> 踢击杀伤延展面 (+20cm)
					Locations = { FootLoc, BallLoc, BallLoc + ToeDir * 20.0f };
				}
				else
				{
					Locations = { FootLoc, FootLoc + LegDir * 20.0f, FootLoc + LegDir * 45.0f };
				}
			}
		}
		else
		{
			// 徒手拳击判定：检测左右手伸展度，沿小臂->拳峰的真实出拳角度分布采样点
			FName HandSocket = MeshComp->DoesSocketExist(FName(TEXT("hand_r_socket"))) ? FName(TEXT("hand_r_socket")) : FName(TEXT("hand_r"));
			FName ElbowSocket = FName(TEXT("lowerarm_r"));

			if (MeshComp->DoesSocketExist(FName(TEXT("hand_l"))))
			{
				const FVector HandRLoc = MeshComp->GetSocketLocation(HandSocket);
				const FVector HandLLoc = MeshComp->GetSocketLocation(FName(TEXT("hand_l")));
				const float DotR = FVector::DotProduct(HandRLoc - PelvisLoc, Forward);
				const float DotL = FVector::DotProduct(HandLLoc - PelvisLoc, Forward);
				if (DotL > DotR + 15.0f)
				{
					HandSocket = FName(TEXT("hand_l"));
					ElbowSocket = FName(TEXT("lowerarm_l"));
				}
			}

			if (MeshComp->DoesSocketExist(HandSocket))
			{
				OutSelectedLimb = HandSocket;
				const FVector FistLoc = MeshComp->GetSocketLocation(HandSocket);
				FVector PunchDir = Forward;
				if (MeshComp->DoesSocketExist(ElbowSocket))
				{
					const FVector ElbowLoc = MeshComp->GetSocketLocation(ElbowSocket);
					const FVector ForearmDir = (FistLoc - ElbowLoc).GetSafeNormal();
					if (!ForearmDir.IsNearlyZero())
					{
						PunchDir = ForearmDir;
					}
				}

				// 采样点严格依附于真实骨骼姿态的斜向/前伸出拳矢量：
				// 0: 手腕/掌心, 1: 拳峰外缘 (+18cm), 2: 拳击震波杀伤面 (+36cm)
				Locations = { FistLoc, FistLoc + PunchDir * 18.0f, FistLoc + PunchDir * 36.0f };
			}
		}
	}

	// 3. 兜底：若骨骼也无匹配，沿 WeaponComp 自身朝向分布
	if (Locations.Num() == 0 && WeaponComp)
	{
		const FVector Base = WeaponComp->GetComponentLocation();
		const FVector Fwd = WeaponComp->GetForwardVector();
		Locations.Add(Base);
		Locations.Add(Base + Fwd * 20.0f);
		Locations.Add(Base + Fwd * 40.0f);
	}

	return Locations;
}
