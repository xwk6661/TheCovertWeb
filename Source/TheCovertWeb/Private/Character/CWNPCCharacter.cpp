// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacterAnimSetDataAsset.h"
#include "Character/CWActionPresentationDataAsset.h"
#include "Core/CWProjectSettings.h"
#include "Core/CWAssetStreamingSubsystem.h"
#include "Templates/SubclassOf.h"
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

// 全局感知可视化默认开启
bool ACWNPCCharacter::bGlobalPerceptionVisualizerEnabled = false;

void ACWNPCCharacter::ToggleGlobalPerceptionVisualizer()
{
	bGlobalPerceptionVisualizerEnabled = !bGlobalPerceptionVisualizerEnabled;
	UE_LOG(LogCW, Display, TEXT("[Perception Visualizer] 全局感知可视化切换为: %s"),
		bGlobalPerceptionVisualizerEnabled ? TEXT("开启 (ENABLED)") : TEXT("关闭 (DISABLED)"));
}

ACWNPCCharacter::ACWNPCCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	// 1. 初始化胶囊体碰撞：半径 42cm，半高 96cm，碰撞通道设为 Pawn
	GetCapsuleComponent()->InitCapsuleSize(42.0f, 96.0f);
	GetCapsuleComponent()->SetCollisionProfileName(TEXT("Pawn"));
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	AIControllerClass = ACWAIController::StaticClass();

	// 2. 白盒圆柱外观躯干 (AvatarMesh)
	AvatarMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("AvatarMesh"));
	AvatarMesh->SetupAttachment(RootComponent);

	DialogueCameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("DialogueCameraComponent"));
	DialogueCameraComponent->SetupAttachment(RootComponent);
	DialogueCameraComponent->SetRelativeLocation(FVector(180.0f, 45.0f, 155.0f));
	DialogueCameraComponent->SetRelativeRotation(FRotator(-4.0f, 165.0f, 0.0f));
	DialogueCameraComponent->FieldOfView = 65.0f;
	DialogueCameraComponent->bUsePawnControlRotation = false;
	AvatarMesh->SetRelativeLocation(FVector(0.f, 0.f, 0.f));
	AvatarMesh->SetRelativeScale3D(FVector(0.85f, 0.85f, 1.92f));
	AvatarMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 白盒圆柱网格由 BeginPlay -> ApplyProjectVisualProfile() 从配置层注入

	// 3. 白盒近战武器网格 (MeleeWeaponMesh)
	MeleeWeaponMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeleeWeaponMesh"));
	MeleeWeaponMesh->SetupAttachment(AvatarMesh);
	MeleeWeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MeleeWeaponMesh->SetRelativeLocation(FVector(20.f, 32.f, -10.f));
	MeleeWeaponMesh->SetRelativeRotation(FRotator(35.f, 15.f, -10.f));
	MeleeWeaponMesh->SetRelativeScale3D(FVector(0.14f, 0.14f, 1.05f));

	// 4. SPECIAL 核心属性组件 (UCWSpecialStatsComponent)
	SpecialStats = CreateDefaultSubobject<UCWSpecialStatsComponent>(TEXT("SpecialStats"));
	SpecialStats->NPCGuid = FGuid::NewGuid();
	SpecialStats->RoleName = FName(TEXT("Faction.Guard"));
	SpecialStats->Strength = 7;
	SpecialStats->Endurance = 6;
	SpecialStats->Charisma = 4;
	SpecialStats->Intelligence = 4;
	SpecialStats->Agility = 5;
	SpecialStats->Luck = 4;
	// 初始默认特质清空，由数据资产或关卡生成时按角色分配 (如守卫分配 Trait.Brave，平民分配 Trait.Craven)

	// 5. 智能对象组件 (SmartObject)
	SmartObject = CreateDefaultSubobject<UCWSmartObjectComponent>(TEXT("SmartObject"));
	SmartObject->SmartObjectID = NAME_None;
	SmartObject->SupportedActionTags.AddTag(FGameplayTag::RequestGameplayTag(FName(TEXT("SmartObject.Talk.Routine")), false));

	DisplayName = FText::FromString(TEXT("NPC"));
	BaseNegotiationDifficulty = 60;

	// 6. 类魂战斗组件 (CombatComponent)
	CombatComponent = CreateDefaultSubobject<UCWCombatComponent>(TEXT("CombatComponent"));
	PerceptionComponent = CreateDefaultSubobject<UCWNPCPerceptionComponent>(TEXT("PerceptionComponent"));
	TerritoryEscalation = CreateDefaultSubobject<UCWTerritoryEscalationComponent>(TEXT("TerritoryEscalation"));
	CognitiveComponent = CreateDefaultSubobject<UCWNPCCognitiveComponent>(TEXT("CognitiveComponent"));
	MemoryComponent = CreateDefaultSubobject<UCWNPCMemoryComponent>(TEXT("MemoryComponent"));
	PlannerComponent = CreateDefaultSubobject<UCWNPCPlannerComponent>(TEXT("PlannerComponent"));

	// 7. 骨骼网格由 BeginPlay -> ApplyProjectVisualProfile() 依据 NPCVisualProfile 视觉档案注入
	//    （构造期零 ConstructorHelpers、零同步加载）

	// 8. 骨骼网格体挂接的真实武器网格组件 (构造期尚无骨骼网格，待 ApplyProjectVisualProfile 挂载后再绑定 hand_r)
	EquippedWeaponMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("EquippedWeaponMesh"));
	EquippedWeaponMesh->SetupAttachment(GetMesh());
	EquippedWeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

}

void ACWNPCCharacter::ApplyProjectVisualProfile()
{
	const UCWProjectSettings* Settings = UCWProjectSettings::Get();
	if (!Settings)
	{
		return;
	}

	// 1) 白盒占位圆柱（原先在构造函数硬编码 /Engine/BasicShapes/Cylinder）
	if (UStaticMesh* CylinderMesh = Settings->ResolveWhiteboxMesh(ECWWhiteboxShape::Cylinder))
	{
		if (AvatarMesh && !AvatarMesh->GetStaticMesh())
		{
			AvatarMesh->SetStaticMesh(CylinderMesh);
		}
		if (MeleeWeaponMesh && !MeleeWeaponMesh->GetStaticMesh())
		{
			MeleeWeaponMesh->SetStaticMesh(CylinderMesh);
		}
	}

	// 2) 骨骼网格：按 VisualArchetype 查视觉档案（未配置时保留白盒占位）
	const UCWNPCVisualProfileDataAsset* Registry = Settings->ResolveNPCVisualProfile();
	const FCWNPCVisualProfileRow* Profile = Registry ? Registry->FindProfile(VisualArchetype) : nullptr;
	if (!Profile || !Profile->bUseSkeletalMesh || Profile->SkeletalMesh.IsNull())
	{
		return;
	}

	UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(this);
	USkeletalMesh* LoadedMesh = Streaming
		? Streaming->ResolveWithTrackedFallback(Profile->SkeletalMesh, TEXT("CWNPCCharacter.SkeletalMesh"))
		: (Profile->SkeletalMesh.Get() ? Profile->SkeletalMesh.Get() : Cast<USkeletalMesh>(UCWAssetStreamingSubsystem::ResolvePathStaticTracked(Profile->SkeletalMesh.ToSoftObjectPath(), TEXT("Character.Fallback"), this)));
	if (!LoadedMesh || !GetMesh() || GetMesh()->GetSkeletalMeshAsset() == LoadedMesh)
	{
		return;
	}

	GetMesh()->SetSkeletalMeshAsset(LoadedMesh);
	GetMesh()->SetRelativeLocation(FVector(0.f, 0.f, -96.f));
	GetMesh()->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
	GetMesh()->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	GetMesh()->SetCollisionObjectType(ECC_Pawn);
	GetMesh()->SetCollisionResponseToAllChannels(ECR_Ignore);
	GetMesh()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	GetMesh()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	bUseSkeletalAnimation = true;

	if (UnarmedAnimBPClass && !GetMesh()->GetAnimInstance())
	{
		GetMesh()->SetAnimInstanceClass(UnarmedAnimBPClass);
	}
	if (EquippedWeaponMesh && GetMesh()->DoesSocketExist(FName(TEXT("hand_r"))))
	{
		EquippedWeaponMesh->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, FName(TEXT("hand_r")));
	}
}

void ACWNPCCharacter::ApplyProjectAnimSet()
{
	const UCWProjectSettings* Settings = UCWProjectSettings::Get();
	if (!Settings)
	{
		return;
	}

	const UCWCharacterAnimSetDataAsset* AnimSet = Settings->ResolveCharacterAnimSet();
	if (!AnimSet)
	{
		UE_LOG(LogCW, Warning,
			TEXT("[CWNPCCharacter] 未配置 CharacterAnimSet（Project Settings -> Game -> TheCovertWeb），NPC 动作沿用蓝图内配置。"));
		return;
	}

	UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(this);
	if (!UnarmedAnimBPClass && !AnimSet->UnarmedAnimBPClass.IsNull())
	{
		UnarmedAnimBPClass = Streaming
			? Streaming->ResolveClassWithTrackedFallback(AnimSet->UnarmedAnimBPClass, TEXT("CWNPCCharacter.UnarmedAnimBP"))
			: TSubclassOf<UAnimInstance>(AnimSet->UnarmedAnimBPClass.Get() ? AnimSet->UnarmedAnimBPClass.Get() : Cast<UClass>(UCWAssetStreamingSubsystem::ResolvePathStaticTracked(AnimSet->UnarmedAnimBPClass.ToSoftObjectPath(), TEXT("Character.Fallback"), this)));
		if (GetMesh() && UnarmedAnimBPClass && !GetMesh()->GetAnimInstance())
		{
			GetMesh()->SetAnimInstanceClass(UnarmedAnimBPClass);
		}
	}
	if (!AttackMontage && !AnimSet->ComboMontage.IsNull())
	{
		AttackMontage = Streaming
			? Streaming->ResolveWithTrackedFallback(AnimSet->ComboMontage, TEXT("CWNPCCharacter.ComboMontage"))
			: (AnimSet->ComboMontage.Get() ? AnimSet->ComboMontage.Get() : Cast<UAnimMontage>(UCWAssetStreamingSubsystem::ResolvePathStaticTracked(AnimSet->ComboMontage.ToSoftObjectPath(), TEXT("Character.Fallback"), this)));
	}
	if (!DeathAnimSequence && !AnimSet->DeathAnim.IsNull())
	{
		DeathAnimSequence = Streaming
			? Streaming->ResolveWithTrackedFallback(AnimSet->DeathAnim, TEXT("CWNPCCharacter.DeathAnim"))
			: (AnimSet->DeathAnim.Get() ? AnimSet->DeathAnim.Get() : Cast<UAnimSequence>(UCWAssetStreamingSubsystem::ResolvePathStaticTracked(AnimSet->DeathAnim.ToSoftObjectPath(), TEXT("Character.Fallback"), this)));
	}
	if (!HitReactAnimSequence && !AnimSet->HitReactLight.IsNull())
	{
		HitReactAnimSequence = Streaming
			? Streaming->ResolveWithTrackedFallback(AnimSet->HitReactLight, TEXT("CWNPCCharacter.HitReactLight"))
			: (AnimSet->HitReactLight.Get() ? AnimSet->HitReactLight.Get() : Cast<UAnimSequence>(UCWAssetStreamingSubsystem::ResolvePathStaticTracked(AnimSet->HitReactLight.ToSoftObjectPath(), TEXT("Character.Fallback"), this)));
	}
	if (!DefaultMovesetAsset && !AnimSet->DefaultMoveset.IsNull())
	{
		DefaultMovesetAsset = Streaming
			? Streaming->ResolveWithTrackedFallback(AnimSet->DefaultMoveset, TEXT("CWNPCCharacter.DefaultMoveset"))
			: (AnimSet->DefaultMoveset.Get() ? AnimSet->DefaultMoveset.Get() : Cast<UCWWeaponDataAsset>(UCWAssetStreamingSubsystem::ResolvePathStaticTracked(AnimSet->DefaultMoveset.ToSoftObjectPath(), TEXT("Character.Fallback"), this)));
	}
	if (CombatComponent)
	{
		CombatComponent->ApplyAnimSetDefaults(AnimSet);
	}
}

void ACWNPCCharacter::BeginPlay()
{
	Super::BeginPlay();
	InitialSpawnLocation = GetActorLocation();

	// 0. 应用角色基础动作集（动画蓝图 / 连招蒙太奇 / 死亡 / 受击 / 默认招式）与视觉档案（骨骼网格）
	ApplyProjectAnimSet();
	ApplyProjectVisualProfile();

	// 组件指针自愈：防止蓝图 CDO 序列化残留导致 NPC 战斗组件指针为空
	if (!CombatComponent)
	{
		CombatComponent = FindComponentByClass<UCWCombatComponent>();
	}

	if (CombatComponent)
	{
		CombatComponent->OnWeaponEquipped.AddDynamic(this, &ACWNPCCharacter::HandleWeaponEquipped);
	}

	// 武器装配兜底：若尚未装配武器资产，自动装配默认招式资产 (与玩家同款)
	if (CombatComponent && !CombatComponent->GetCurrentWeapon() && DefaultMovesetAsset)
	{
		EquipWeapon(DefaultMovesetAsset);
	}
	else if (CombatComponent && CombatComponent->GetCurrentWeapon())
	{
		HandleWeaponEquipped(CombatComponent->GetCurrentWeapon());
	}

	// 骨骼动画模式下隐藏白盒圆柱与圆柱武器，避免双重外观
	if (bUseSkeletalAnimation)
	{
		if (AvatarMesh)
		{
			AvatarMesh->SetVisibility(false);
			AvatarMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		if (MeleeWeaponMesh)
		{
			MeleeWeaponMesh->SetVisibility(false);
			MeleeWeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		if (EquippedWeaponMesh)
		{
			EquippedWeaponMesh->SetStaticMesh(nullptr);
			EquippedWeaponMesh->SetVisibility(false);
			EquippedWeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}

	// 从内容包注册表自动补全角色样式与对话（若未由 SetupFromDefinition 提前注入）
	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this))
	{
		if (const FCWSceneNPCSpec* Spec = Registry->FindNPCSpec(NPCID))
		{
			bPreferDynamicDialogueContext = true;
			if (RoleTags.Num() == 0) { RoleTags = Spec->RoleTags; }
			if (Capabilities.Num() == 0) { Capabilities = Spec->Capabilities; }
			if (VisualRolePieces.Num() == 0)
			{
				VisualRolePieces = Spec->VisualRolePieces;
				if (Spec->bHasAvatarColor) { AvatarBaseColor = Spec->AvatarColor; }
			}
		}
	}

	InitializeDialogue();
	ApplyVisualRolePieces();

	if (!ActionRuleSet)
	{
		ActionRuleSet = UCWActionRuleSetDataAsset::CreateFromContentRegistry(this, NPCID, GetWorld());
	}

	// 初始化活体随身口袋容器 (Pocket_<NPCID>)，支持顺手牵羊窃取
	InitializePocketContainer();

	// 初始化并同步 AI 控制器通用行为包 (Elder Scrolls AI Package Stack)
	if (ACWAIController* CWAI = GetCWAIController())
	{
		if (AIDataAsset)
		{
			CWAI->AIDataAsset = AIDataAsset;
			CWAI->RegisterPackages(AIDataAsset->AIPackages);
		}
		if (InlineAIPackages.Num() > 0)
		{
			CWAI->RegisterPackages(InlineAIPackages);
		}
	}

	// 动态着色：初始化外观材质颜色
	if (AvatarMesh)
	{
		UMaterialInstanceDynamic* DynMat = AvatarMesh->CreateAndSetMaterialInstanceDynamic(0);
		if (DynMat)
		{
			DynMat->SetVectorParameterValue(TEXT("Color"), AvatarBaseColor);
		}
	}

	if (MeleeWeaponMesh)
	{
		UMaterialInstanceDynamic* WepMat = MeleeWeaponMesh->CreateAndSetMaterialInstanceDynamic(0);
		if (WepMat)
		{
			WepMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.7f, 0.75f, 0.85f));
		}
	}

	// 统一生命值上限与当前生命值 (RPG 框架统一)
	if (SpecialStats)
	{
		SpecialStats->CurrentHealth = SpecialStats->GetMaxHealth();
		SpecialStats->OnSpecialStatsChanged.Broadcast();
	}

	// 注册到 WorldState，确保 WorldSimulation 与全局因果模拟认可 NPC 真实血量
	if (ACWGameModeBase* GM = Cast<ACWGameModeBase>(GetWorld()->GetAuthGameMode()))
	{
		if (GM->WorldState && GM->WorldSimulation)
		{
			if (!GM->WorldState->HasEntityHealth(NPCID))
			{
				const float InitHP = SpecialStats ? SpecialStats->GetMaxHealth() : 100.0f;
				GM->WorldSimulation->SyncEntityHealth(NPCID, InitHP);
			}
		}
	}

	UpdateMovementConstraints();

	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		Spatial->RegisterNPC(this);
	}

	// [P2-5] 登记实体所属派系，供权威判定/赏金等结构化查询使用（不依赖 ActorID 字符串猜身份）
	if (UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this))
	{
		if (!NPCID.IsNone())
		{
			FName FactionID = NAME_None;
			if (SpecialStats && SpecialStats->FactionTag.IsValid())
			{
				FactionID = FName(*SpecialStats->FactionTag.ToString());
			}
			if (FactionID.IsNone() && SpecialStats)
			{
				FactionID = SpecialStats->RoleName;
			}
			Registry->RegisterEntityFaction(NPCID, FactionID);
		}
	}
}

void ACWNPCCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		Spatial->UnregisterNPC(this);
	}
	if (UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this))
	{
		Registry->UnregisterEntityFaction(NPCID);
	}
	Super::EndPlay(EndPlayReason);
}

void ACWNPCCharacter::UpdateMovementConstraints()
{
	if (!SpecialStats || !GetCharacterMovement())
	{
		return;
	}

	float TargetBaseSpeed = -1.0f;
	if (ACWAIController* CWAI = GetCWAIController())
	{
		if (CWAI->CurrentPackage.MovementSpeed > 0.0f)
		{
			TargetBaseSpeed = CWAI->CurrentPackage.MovementSpeed;
		}
	}

	const float DerivedSpeed = SpecialStats->CalculateDerivedMovementSpeed(TargetBaseSpeed, false);
	GetCharacterMovement()->MaxWalkSpeed = DerivedSpeed;

	if (SpecialStats->IsOverencumbered())
	{
		GetCharacterMovement()->JumpZVelocity = 0.0f;
	}
}

void ACWNPCCharacter::SetAvatarColor(FLinearColor NewColor)
{
	AvatarBaseColor = NewColor;
	if (AvatarMesh)
	{
		UMaterialInstanceDynamic* DynMat = Cast<UMaterialInstanceDynamic>(AvatarMesh->GetMaterial(0));
		if (!DynMat)
		{
			DynMat = AvatarMesh->CreateAndSetMaterialInstanceDynamic(0);
		}
		if (DynMat)
		{
			DynMat->SetVectorParameterValue(TEXT("Color"), NewColor);
		}
	}
}


void ACWNPCCharacter::InitializeDialogue()
{
	if (!DialogueSession)
	{
		DialogueSession = NewObject<UCWDialogueSession>(this);
	}
}

void ACWNPCCharacter::ApplyVisualRolePieces()
{
	if (!GetMesh())
	{
		return;
	}
	// 全槽位应用阵营着色（Manny 真实材质参数：Paint Tint / LogoTint / EmissivePower），
	// 不再额外挂载容易在跪姿/交互动作下穿模悬空的旧版方块披风与领饰。
	const FLinearColor AccentColor = FMath::Lerp(AvatarBaseColor, FLinearColor::White, 0.35f);
	for (int32 MatIdx = 0; MatIdx < GetMesh()->GetNumMaterials(); ++MatIdx)
	{
		if (UMaterialInstanceDynamic* SkelMat = GetMesh()->CreateAndSetMaterialInstanceDynamic(MatIdx))
		{
			SkelMat->SetVectorParameterValue(TEXT("Paint Tint"), AvatarBaseColor);
			SkelMat->SetVectorParameterValue(TEXT("LogoTint"), AccentColor);
			SkelMat->SetScalarParameterValue(TEXT("EmissivePower"), 3.5f);
			SkelMat->SetVectorParameterValue(TEXT("Tint"), AvatarBaseColor);
			SkelMat->SetVectorParameterValue(TEXT("BaseColor"), AvatarBaseColor);
		}
	}
	// 基色变更后重置动态材质缓存，确保受击/前摇闪烁结束时精准恢复到角色原色
	bBodyFlashMatsInitialized = false;
}


void ACWNPCCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// 绘制原生空间感知范围与调试信息
	DrawPerceptionDebug(DeltaTime);

	if (bIsDead)
	{
		return;
	}

	// 0. 受击高光 / 出招前摇警示 / 破防处决窗口脉冲着色管理
	UpdateBodyVisualFlash(DeltaTime);

	// 1. 近战攻击表现与伤害判定（骨骼动画由蒙太奇驱动，白盒模式回退到圆柱挥砍）
	if (bIsNPCAttacking)
	{
		NPCAttackTimer += DeltaTime;

		if (!bUseSkeletalAnimation)
		{
			const float LegacyDuration = 0.42f;
			const float Progress = FMath::Clamp(NPCAttackTimer / LegacyDuration, 0.0f, 1.0f);
			const float SwingAlpha = FMath::Sin(Progress * PI);

			const FRotator RestRot(75.f, 20.f, 0.f);
			const FRotator SlashRot(-25.f, -40.f, 65.f);
			const FVector RestLoc(30.f, 25.f, 20.f);
			const FVector SlashLoc(55.f, 10.f, -5.f);

			if (MeleeWeaponMesh)
			{
				MeleeWeaponMesh->SetRelativeRotation(FMath::Lerp(RestRot, SlashRot, SwingAlpha));
				MeleeWeaponMesh->SetRelativeLocation(FMath::Lerp(RestLoc, SlashLoc, SwingAlpha));
			}
		}

		// 在动画伤害判定时刻施加一次命中
		if (!bDamageDeliveredThisSwing && NPCAttackTimer >= NPCAttackDamageTime)
		{
			bDamageDeliveredThisSwing = true;
			float Dist = CombatTarget.IsValid() ? FVector::Dist2D(GetActorLocation(), CombatTarget->GetActorLocation()) : 999.0f;
			if (Dist <= 175.0f)
			{
				if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(CombatTarget.Get()))
				{
					PlayerChar->ReceiveDamage(12.0f, this);
					UE_LOG(LogCW, Log, TEXT("[NPC Combat] %s 命中玩家，发起 12 点近战判定！"), *NPCID.ToString());
				}
			}
		}

		if (NPCAttackTimer >= NPCAttackDuration)
		{
			bIsNPCAttacking = false;
			if (!bUseSkeletalAnimation && MeleeWeaponMesh)
			{
				MeleeWeaponMesh->SetRelativeRotation(FRotator(75.f, 20.f, 0.f));
				MeleeWeaponMesh->SetRelativeLocation(FVector(30.f, 25.f, 20.f));
			}
		}
	}

	// 2. 无 AIController 控制器挂载时的保底位移逻辑 (Fallback Locomotion)
	// 当挂载通用 AIController 时，由其全权单点掌控朝向与位移 (Single-Writer Locomotion Authority)，避免双向竞态冲突导致视角向左锁死与抽搐倒退
	if (!GetCWAIController())
	{
		if (CurrentBehaviorPackage == ECWNPCBehaviorPackage::Combat_Melee && CombatTarget.IsValid())
		{
			float Dist = FVector::Dist2D(GetActorLocation(), CombatTarget->GetActorLocation());
			FVector ToTarget = (CombatTarget->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
			if (!ToTarget.IsNearlyZero())
			{
				FRotator TargetRot = ToTarget.Rotation();
				SetActorRotation(FMath::RInterpTo(GetActorRotation(), TargetRot, DeltaTime, 10.0f));
			}

			// 移动追击
			if (!bIsNPCAttacking)
			{
				if (Dist > 140.0f)
				{
					const float MoveSpeed = 240.0f;
					FHitResult SweepHit;
					AddActorWorldOffset(ToTarget * (MoveSpeed * DeltaTime), true, &SweepHit);
					AddMovementInput(ToTarget, 1.0f);
				}
				else
				{
					MeleeAttackCooldown -= DeltaTime;
					if (MeleeAttackCooldown <= 0.0f)
					{
						TriggerMeleeAttack(CombatTarget.Get());
						MeleeAttackCooldown = 1.35f;
						UE_LOG(LogCW, Log, TEXT("[NPC Combat Fallback] %s 发动了近战劈砍！"), *NPCID.ToString());
					}
				}
			}
		}
		else if (CurrentBehaviorPackage == ECWNPCBehaviorPackage::Yield_OpenGate)
		{
			FVector YieldTarget = InitialSpawnLocation + FVector(0.f, 220.f, 0.f);
			if (FVector::Dist2D(GetActorLocation(), YieldTarget) > 15.0f)
			{
				FVector Dir = (YieldTarget - GetActorLocation()).GetSafeNormal2D();
				FHitResult SweepHit;
				AddActorWorldOffset(Dir * (180.0f * DeltaTime), true, &SweepHit);
				AddMovementInput(Dir, 0.5f);
				SetActorRotation(FMath::RInterpTo(GetActorRotation(), Dir.Rotation(), DeltaTime, 8.0f));
			}
		}
	}
}

void ACWNPCCharacter::CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult)
{
	if (DialogueCameraComponent && DialogueCameraComponent->IsActive())
	{
		DialogueCameraComponent->GetCameraView(DeltaTime, OutResult);
		return;
	}
	Super::CalcCamera(DeltaTime, OutResult);
}

void ACWNPCCharacter::EnsureBodyFlashMaterials()
{
	if (bBodyFlashMatsInitialized)
	{
		return;
	}
	bBodyFlashMatsInitialized = true;
	BodyFlashMaterials.Reset();
	BodyFlashBaseTints.Reset();
	BodyFlashBaseColors.Reset();
	BodyFlashBaseLogoTints.Reset();
	BodyFlashBaseEmissivePowers.Reset();
	BodyFlashParamMask.Reset();
	if (USkeletalMeshComponent* SkelMesh = GetMesh())
	{
		const int32 NumMats = SkelMesh->GetNumMaterials();
		BodyFlashMaterials.Reserve(NumMats);
		BodyFlashBaseTints.Reserve(NumMats);
		BodyFlashBaseColors.Reserve(NumMats);
		BodyFlashBaseLogoTints.Reserve(NumMats);
		BodyFlashBaseEmissivePowers.Reserve(NumMats);
		BodyFlashParamMask.Reserve(NumMats);
		for (int32 i = 0; i < NumMats; ++i)
		{
			UMaterialInstanceDynamic* Dyn = Cast<UMaterialInstanceDynamic>(SkelMesh->GetMaterial(i));
			if (!Dyn && SkelMesh->GetMaterial(i))
			{
				Dyn = SkelMesh->CreateAndSetMaterialInstanceDynamic(i);
			}
			if (Dyn)
			{
				FLinearColor BasePaintTint = FLinearColor::White;
				FLinearColor BaseCol = FLinearColor::White;
				FLinearColor BaseLogo = FLinearColor::White;
				float BaseEmissive = 1.0f;
				uint8 Mask = 0;
				if (Dyn->GetVectorParameterValue(FHashedMaterialParameterInfo(FName(TEXT("Paint Tint"))), BasePaintTint))
				{
					Mask |= 1;
				}
				if (Dyn->GetVectorParameterValue(FHashedMaterialParameterInfo(FName(TEXT("BaseColor"))), BaseCol))
				{
					Mask |= 2;
				}
				if (Dyn->GetVectorParameterValue(FHashedMaterialParameterInfo(FName(TEXT("Tint"))), BasePaintTint))
				{
					Mask |= 4;
				}
				if (Dyn->GetVectorParameterValue(FHashedMaterialParameterInfo(FName(TEXT("LogoTint"))), BaseLogo))
				{
					Mask |= 8;
				}
				if (Dyn->GetScalarParameterValue(FHashedMaterialParameterInfo(FName(TEXT("EmissivePower"))), BaseEmissive))
				{
					Mask |= 16;
				}
				BodyFlashMaterials.Add(Dyn);
				BodyFlashBaseTints.Add(BasePaintTint);
				BodyFlashBaseColors.Add(BaseCol);
				BodyFlashBaseLogoTints.Add(BaseLogo);
				BodyFlashBaseEmissivePowers.Add(BaseEmissive);
				BodyFlashParamMask.Add(Mask);
			}
		}
	}
}

void ACWNPCCharacter::ApplyBodyBlendColor(const FLinearColor& OverlayColor, float Alpha, float EmissiveBoost)
{
	const float Clamped = FMath::Clamp(Alpha, 0.0f, 1.0f);
	for (int32 i = 0; i < BodyFlashMaterials.Num(); ++i)
	{
		if (UMaterialInstanceDynamic* Dyn = BodyFlashMaterials[i])
		{
			const uint8 Mask = BodyFlashParamMask.IsValidIndex(i) ? BodyFlashParamMask[i] : 0;
			const FLinearColor BaseTint = BodyFlashBaseTints.IsValidIndex(i) ? BodyFlashBaseTints[i] : FLinearColor::White;
			const FLinearColor BlendedTint = FMath::Lerp(BaseTint, OverlayColor, Clamped);
			if (Mask & 1) { Dyn->SetVectorParameterValue(TEXT("Paint Tint"), BlendedTint); }
			if (Mask & 4) { Dyn->SetVectorParameterValue(TEXT("Tint"), BlendedTint); }
			if (Mask & 2)
			{
				const FLinearColor BaseCol = BodyFlashBaseColors.IsValidIndex(i) ? BodyFlashBaseColors[i] : FLinearColor::White;
				Dyn->SetVectorParameterValue(TEXT("BaseColor"), FMath::Lerp(BaseCol, OverlayColor, Clamped));
			}
			if (Mask & 8)
			{
				const FLinearColor BaseLogo = BodyFlashBaseLogoTints.IsValidIndex(i) ? BodyFlashBaseLogoTints[i] : FLinearColor::White;
				Dyn->SetVectorParameterValue(TEXT("LogoTint"), FMath::Lerp(BaseLogo, OverlayColor, Clamped));
			}
			if (Mask & 16)
			{
				const float BaseEmissive = BodyFlashBaseEmissivePowers.IsValidIndex(i) ? BodyFlashBaseEmissivePowers[i] : 1.0f;
				Dyn->SetScalarParameterValue(TEXT("EmissivePower"), FMath::Lerp(BaseEmissive, FMath::Max(BaseEmissive, EmissiveBoost), Clamped));
			}
		}
	}
}

void ACWNPCCharacter::RestoreBodyBaseMaterials()
{
	ApplyBodyBlendColor(FLinearColor::White, 0.0f);
	if (AvatarMesh)
	{
		if (UMaterialInstanceDynamic* DynMat = Cast<UMaterialInstanceDynamic>(AvatarMesh->GetMaterial(0)))
		{
			if (CurrentBehaviorPackage == ECWNPCBehaviorPackage::Combat_Melee)
			{
				DynMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.85f, 0.15f, 0.15f));
			}
			else if (CurrentBehaviorPackage == ECWNPCBehaviorPackage::Yield_OpenGate)
			{
				DynMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.2f, 0.65f, 0.35f));
			}
			else
			{
				DynMat->SetVectorParameterValue(TEXT("Color"), AvatarBaseColor);
			}
		}
	}
}

void ACWNPCCharacter::TriggerBodyVisualFlash(const FLinearColor& FlashColor, float Duration)
{
	EnsureBodyFlashMaterials();
	ActiveBodyFlashColor = FlashColor;
	ActiveBodyFlashDuration = FMath::Max(0.05f, Duration);
	DamageFlashTimer = ActiveBodyFlashDuration;
	bHasBodyFlashActive = true;
	ApplyBodyBlendColor(FlashColor, 1.0f);
	if (AvatarMesh)
	{
		if (UMaterialInstanceDynamic* DynMat = Cast<UMaterialInstanceDynamic>(AvatarMesh->GetMaterial(0)))
		{
			DynMat->SetVectorParameterValue(TEXT("Color"), FlashColor);
		}
	}
}

void ACWNPCCharacter::SetBodyTelegraphTint(const FLinearColor& TintColor, bool bEnable)
{
	if (!bEnable)
	{
		if (bHasTelegraphTint)
		{
			bHasTelegraphTint = false;
			if (!bHasBodyFlashActive && !bWasPoiseBreakPulsing)
			{
				RestoreBodyBaseMaterials();
			}
		}
		return;
	}
	EnsureBodyFlashMaterials();
	bHasTelegraphTint = true;
	ActiveTelegraphColor = TintColor;
	if (!bHasBodyFlashActive)
	{
		ApplyBodyBlendColor(TintColor, 0.85f);
		if (AvatarMesh)
		{
			if (UMaterialInstanceDynamic* DynMat = Cast<UMaterialInstanceDynamic>(AvatarMesh->GetMaterial(0)))
			{
				DynMat->SetVectorParameterValue(TEXT("Color"), TintColor);
			}
		}
	}
}

void ACWNPCCharacter::UpdateBodyVisualFlash(float DeltaTime)
{
	const bool bIsPoiseBroken = CombatComponent && CombatComponent->CurrentCombatState == ECWCombatActionState::PoiseBroken;
	if (DamageFlashTimer > 0.0f || bHasBodyFlashActive)
	{
		DamageFlashTimer = FMath::Max(0.0f, DamageFlashTimer - DeltaTime);
		const float Alpha = (ActiveBodyFlashDuration > KINDA_SMALL_NUMBER)
			? FMath::Clamp(DamageFlashTimer / ActiveBodyFlashDuration, 0.0f, 1.0f)
			: 0.0f;
		if (DamageFlashTimer > 0.0f)
		{
			ApplyBodyBlendColor(ActiveBodyFlashColor, Alpha * Alpha);
			return;
		}
		bHasBodyFlashActive = false;
		if (!bHasTelegraphTint && !bIsPoiseBroken)
		{
			RestoreBodyBaseMaterials();
		}
	}

	if (bIsPoiseBroken)
	{
		EnsureBodyFlashMaterials();
		bWasPoiseBreakPulsing = true;
		PoiseBreakPulseTime += DeltaTime;
		const float Pulse = 0.55f + 0.45f * FMath::Sin(PoiseBreakPulseTime * 14.0f);
		ApplyBodyBlendColor(FLinearColor(1.0f, 0.72f, 0.08f), Pulse, 22.0f);
		return;
	}

	if (bWasPoiseBreakPulsing)
	{
		bWasPoiseBreakPulsing = false;
		PoiseBreakPulseTime = 0.0f;
		if (!bHasTelegraphTint)
		{
			RestoreBodyBaseMaterials();
		}
	}

	if (bHasTelegraphTint)
	{
		ApplyBodyBlendColor(ActiveTelegraphColor, 0.85f);
	}
}
