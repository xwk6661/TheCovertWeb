// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Character/CWCharacter.h"
#include "Character/CWInputConfigDataAsset.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "Engine/LocalPlayer.h"
#include "Character/CWLocomotionComponent.h"
#include "Character/CWCharacterAnimSetDataAsset.h"
#include "Core/CWProjectSettings.h"
#include "Core/CWAssetStreamingSubsystem.h"
#include "Templates/SubclassOf.h"
#include "HAL/IConsoleManager.h"
#include "Character/CWCharacterDebugLibrary.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWTargetingComponent.h"
#include "Core/CWSaveManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "EngineUtils.h"
#include "Simulation/CWWorldSimulation.h"
#include "Character/CWNPCCharacter.h"
#include "Interaction/CWInteractionComponent.h"
#include "Inventory/CWItemActor.h"
#include "Core/CWHUD.h"
#include "Core/CWGameModeBase.h"
#include "Simulation/CWWorldState.h"
#include "Core/CWLog.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimInstance.h"
#include "Combat/CWWeaponDataAsset.h"
#include "Kismet/GameplayStatics.h"

#if !UE_BUILD_SHIPPING
static FAutoConsoleCommand CCmdSetWalkSpeed(
	TEXT("cw.SetWalkSpeed"),
	TEXT("设置玩家步行基础速度 (cm/s). 示例: cw.SetWalkSpeed 220"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() > 0)
		{
			const float Val = FCString::Atof(*Args[0]);
			if (Val > 0.0f && GEngine)
			{
				for (const FWorldContext& Context : GEngine->GetWorldContexts())
				{
					if (UWorld* World = Context.World())
					{
						if (APlayerController* PC = World->GetFirstPlayerController())
						{
							if (ACWCharacter* CWChar = Cast<ACWCharacter>(PC->GetPawn()))
							{
								CWChar->SetWalkSpeed(Val);
								break;
							}
						}
					}
				}
			}
		}
	})
);

static FAutoConsoleCommand CCmdSetJogSpeed(
	TEXT("cw.SetJogSpeed"),
	TEXT("设置玩家慢跑基础速度 (cm/s). 示例: cw.SetJogSpeed 480"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() > 0)
		{
			const float Val = FCString::Atof(*Args[0]);
			if (Val > 0.0f && GEngine)
			{
				for (const FWorldContext& Context : GEngine->GetWorldContexts())
				{
					if (UWorld* World = Context.World())
					{
						if (APlayerController* PC = World->GetFirstPlayerController())
						{
							if (ACWCharacter* CWChar = Cast<ACWCharacter>(PC->GetPawn()))
							{
								CWChar->SetJogSpeed(Val);
								break;
							}
						}
					}
				}
			}
		}
	})
);

static FAutoConsoleCommand CCmdSetCrouchSpeed(
	TEXT("cw.SetCrouchSpeed"),
	TEXT("设置玩家潜行基础速度 (cm/s). 示例: cw.SetCrouchSpeed 160"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() > 0)
		{
			const float Val = FCString::Atof(*Args[0]);
			if (Val > 0.0f && GEngine)
			{
				for (const FWorldContext& Context : GEngine->GetWorldContexts())
				{
					if (UWorld* World = Context.World())
					{
						if (APlayerController* PC = World->GetFirstPlayerController())
						{
							if (ACWCharacter* CWChar = Cast<ACWCharacter>(PC->GetPawn()))
							{
								CWChar->SetCrouchSpeed(Val);
								break;
							}
						}
					}
				}
			}
		}
	})
);

static FAutoConsoleCommand CCmdToggleWalk(
	TEXT("cw.ToggleWalk"),
	TEXT("切换玩家步行/慢跑状态"),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		if (GEngine)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (UWorld* World = Context.World())
				{
					if (APlayerController* PC = World->GetFirstPlayerController())
					{
						if (ACWCharacter* CWChar = Cast<ACWCharacter>(PC->GetPawn()))
						{
							CWChar->ToggleWalkRun();
							break;
						}
					}
				}
			}
		}
	})
);
#endif


ACWCharacter::ACWCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	// 1. 初始化胶囊体碰撞：半径 42cm，半高 96cm，碰撞预设设为 Pawn
	GetCapsuleComponent()->InitCapsuleSize(42.0f, 96.0f);
	GetCapsuleComponent()->SetCollisionProfileName(TEXT("Pawn"));

	// 2. 玩家视角与移动解耦：禁止角色直接跟随控制器旋转（保持越肩自由度）
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	// 3. 移动组件参数配置：移动方向即朝向，转动角速率 540 deg/s，跳跃初速度 500
	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
	GetCharacterMovement()->JumpZVelocity = 500.0f;
	GetCharacterMovement()->AirControl = 0.2f;
	GetCharacterMovement()->GetNavAgentPropertiesRef().bCanCrouch = true;
	GetCharacterMovement()->SetCrouchedHalfHeight(56.0f);
	GetCharacterMovement()->bCrouchMaintainsBaseLocation = true;
	GetCharacterMovement()->MaxWalkSpeedCrouched = 180.0f;

	// 4. 越肩弹簧臂 (CameraBoom)
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 350.0f;
	CameraBoom->SocketOffset = FVector(0.f, 45.f, 55.f); // 越肩偏移：右偏 45cm，抬高 55cm
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bEnableCameraLag = false;

	// 5. 跟随摄像机 (FollowCamera)
	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	// 6. 交互探测组件 (InteractionComponent)
	InteractionComponent = CreateDefaultSubobject<UCWInteractionComponent>(TEXT("InteractionComponent"));
	InteractionComponent->TraceDistance = 400.0f;      // 400cm 视线探测
	InteractionComponent->MagneticSnapRadius = 50.0f;   // 50cm 磁吸对齐半径
	InteractionComponent->MagneticSnapMaxAngle = 15.0f; // 15度视锥对齐角

	// 7. SPECIAL 核心属性组件 (SpecialStats)
	SpecialStats = CreateDefaultSubobject<UCWSpecialStatsComponent>(TEXT("SpecialStats"));
	SpecialStats->NPCGuid = FGuid::NewGuid();
	SpecialStats->RoleName = FName(TEXT("Player"));
	SpecialStats->Strength = 6;
	SpecialStats->Perception = 6;
	SpecialStats->Endurance = 6;
	SpecialStats->Charisma = 6;
	SpecialStats->Intelligence = 6;
	SpecialStats->Agility = 6;
	SpecialStats->Luck = 6;
	// 初始分配口才点数：派生 Speech = 2 + (Charisma*2) + (Luck/2) + LevelUp = 2 + 12 + 3 + 15 = 32
	SpecialStats->SkillLevelUpPoints.Add(FName(TEXT("Speech")), 15);
	SpecialStats->CurrentHealth = SpecialStats->GetMaxHealth();
	SpecialStats->CurrentActionPoints = SpecialStats->GetMaxActionPoints();

	// 8. 白盒角色躯干网格体 (AvatarMesh)
	AvatarMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("AvatarMesh"));
	AvatarMesh->SetupAttachment(RootComponent);
	AvatarMesh->SetRelativeLocation(FVector(0.f, 0.f, 0.f));
	AvatarMesh->SetRelativeScale3D(FVector(0.85f, 0.85f, 1.92f));
	AvatarMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 白盒网格不再构造期硬编码加载：BeginPlay 时由 UCWProjectSettings::ResolveWhiteboxMesh 注入

	// 9. 白盒近战武器网格体 (MeleeWeaponMesh，仅用于纯胶囊几何白盒模式，默认隐藏)
	MeleeWeaponMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeleeWeaponMesh"));
	MeleeWeaponMesh->SetupAttachment(AvatarMesh);
	MeleeWeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MeleeWeaponMesh->SetVisibility(false);

	// 10. 类魂战斗组件 (构造期尚无骨骼网格，待 BeginPlay 确认网格挂载后再绑定 hand_r)
	EquippedWeaponMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("EquippedWeaponMesh"));
	EquippedWeaponMesh->SetupAttachment(GetMesh());
	EquippedWeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 规范骨骼网格体初始相对坐标与朝向 (96cm 胶囊体半高匹配 Z=-96cm，ECC_Visibility 忽略自身以避免 FootIK 自碰撞)
	GetMesh()->SetRelativeLocation(FVector(0.f, 0.f, -96.f));
	GetMesh()->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
	GetMesh()->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	GetMesh()->SetCollisionObjectType(ECC_Pawn);
	GetMesh()->SetCollisionResponseToAllChannels(ECR_Ignore);
	GetMesh()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	GetMesh()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);

	CombatComponent = CreateDefaultSubobject<UCWCombatComponent>(TEXT("CombatComponent"));

	// 动作资产（闪避/格挡/连招/受击/死亡/动画蓝图/默认招式）统一由 UCWCharacterAnimSetDataAsset 提供，
	// BeginPlay -> ApplyProjectAnimSet() 一次性解析；构造期零 ConstructorHelpers、零同步资产加载。

	// 11. 目标锁定镜头组件 (TargetingComponent)
	TargetingComponent = CreateDefaultSubobject<UCWTargetingComponent>(TEXT("TargetingComponent"));

	// 11.5 移动与潜行姿态组件 (LocomotionComponent)
	LocomotionComponent = CreateDefaultSubobject<UCWLocomotionComponent>(TEXT("LocomotionComponent"));

	// 12. 移动与姿态动画蓝图类（ABP_Unarmed / ABP_Crouch）由 ApplyProjectAnimSet() 从动作集注入。
}

void ACWCharacter::ApplyProjectAnimSet()
{
	const UCWProjectSettings* Settings = UCWProjectSettings::Get();
	if (!Settings)
	{
		return;
	}

	// 1) 白盒占位网格（原先在构造函数里硬编码 /Engine/BasicShapes/Cylinder）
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

	// 2) 角色基础动作集
	const UCWCharacterAnimSetDataAsset* AnimSet = Settings->ResolveCharacterAnimSet();
	if (!AnimSet)
	{
		UE_LOG(LogCW, Warning,
			TEXT("[CWCharacter] 未配置 CharacterAnimSet（Project Settings -> Game -> TheCovertWeb），动作与招式将沿用蓝图内配置。"));
		return;
	}

	if (CombatComponent)
	{
		CombatComponent->ApplyAnimSetDefaults(AnimSet);
	}

	UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(this);
	if (!UnarmedAnimBPClass && !AnimSet->UnarmedAnimBPClass.IsNull())
	{
		UnarmedAnimBPClass = Streaming
			? Streaming->ResolveClassWithTrackedFallback(AnimSet->UnarmedAnimBPClass, TEXT("CWCharacter.UnarmedAnimBP"))
			: TSubclassOf<UAnimInstance>(AnimSet->UnarmedAnimBPClass.Get() ? AnimSet->UnarmedAnimBPClass.Get() : Cast<UClass>(UCWAssetStreamingSubsystem::ResolvePathStaticTracked(AnimSet->UnarmedAnimBPClass.ToSoftObjectPath(), TEXT("Character.Fallback"), this)));
	}
	if (!CrouchAnimBPClass && !AnimSet->CrouchAnimBPClass.IsNull())
	{
		CrouchAnimBPClass = Streaming
			? Streaming->ResolveClassWithTrackedFallback(AnimSet->CrouchAnimBPClass, TEXT("CWCharacter.CrouchAnimBP"))
			: TSubclassOf<UAnimInstance>(AnimSet->CrouchAnimBPClass.Get() ? AnimSet->CrouchAnimBPClass.Get() : Cast<UClass>(UCWAssetStreamingSubsystem::ResolvePathStaticTracked(AnimSet->CrouchAnimBPClass.ToSoftObjectPath(), TEXT("Character.Fallback"), this)));
	}
	if (!DefaultMovesetAsset && !AnimSet->DefaultMoveset.IsNull())
	{
		DefaultMovesetAsset = Streaming
			? Streaming->ResolveWithTrackedFallback(AnimSet->DefaultMoveset, TEXT("CWCharacter.DefaultMoveset"))
			: (AnimSet->DefaultMoveset.Get() ? AnimSet->DefaultMoveset.Get() : Cast<UCWWeaponDataAsset>(UCWAssetStreamingSubsystem::ResolvePathStaticTracked(AnimSet->DefaultMoveset.ToSoftObjectPath(), TEXT("Character.Fallback"), this)));
	}
	if (!DeathAnimSequence && !AnimSet->DeathAnim.IsNull())
	{
		DeathAnimSequence = Streaming
			? Streaming->ResolveWithTrackedFallback(AnimSet->DeathAnim, TEXT("CWCharacter.DeathAnim"))
			: AnimSet->DeathAnim.Get();
	}
}

void ACWCharacter::BeginPlay()
{
	Super::BeginPlay();

	// 0. 应用 L1/L2 配置层的角色基础动作集（动作序列 / 蒙太奇 / 动画蓝图 / 默认招式 / 白盒网格）
	ApplyProjectAnimSet();

	// 强制对齐骨骼网格体相对坐标，防止蓝图 CDO 历史序列化偏移导致脚底陷地或悬空
	if (GetMesh())
	{
		GetMesh()->SetRelativeLocation(FVector(0.f, 0.f, -96.f));
		GetMesh()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
		if (EquippedWeaponMesh && GetMesh()->GetSkeletalMeshAsset() && GetMesh()->DoesSocketExist(FName(TEXT("hand_r"))))
		{
			EquippedWeaponMesh->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, FName(TEXT("hand_r")));
		}
	}

	// 视口输入焦点强制捕获：杜绝新窗口首次启动时因控制台抢占焦点导致的 WASD 移动无效
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		PC->bShowMouseCursor = false;
		FInputModeGameOnly InputMode;
		InputMode.SetConsumeCaptureMouseDown(false);
		PC->SetInputMode(InputMode);
		RegisterEnhancedInputMappingContext(PC);
	}

	// 自动骨骼模型适配：若挂载了真实角色模型 (如 Paladin)，自动隐藏白模圆柱体与外挂圆柱武器
	if (GetMesh() && GetMesh()->GetSkeletalMeshAsset())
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
	}

	// 动态着色：玩家角色默认设定为科技蓝 (0.2, 0.5, 0.85)
	if (AvatarMesh)
	{
		UMaterialInstanceDynamic* DynMat = AvatarMesh->CreateAndSetMaterialInstanceDynamic(0);
		if (DynMat)
		{
			DynMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.2f, 0.5f, 0.85f));
		}
	}

	// ===== 战斗组件初始化：指针自愈 → 精力特化 → 武器数据资产装配 =====
	// 组件指针自愈：蓝图 CDO 在类重命名 / CoreRedirects 重定向后可能把 CombatComponent 序列化为空指针，
	// 但组件本体依然存在于组件列表中 —— 这会导致鼠标左键与 X 键输入找不到战斗组件而完全静默失效。
	if (!CombatComponent)
	{
		CombatComponent = FindComponentByClass<UCWCombatComponent>();
		UE_LOG(LogCW, Warning, TEXT("[Combat] 角色 CombatComponent 指针为空（蓝图序列化残留），已按组件类自动回查修复。"));
	}

	if (CombatComponent)
	{
		// 玩家角色耐力数值特化：提升精力上限与极速回精，大幅降低耐力门槛便于测试连招
		CombatComponent->MaxStamina = 200.0f;
		CombatComponent->CurrentStamina = 200.0f;
		CombatComponent->StaminaRegenRate = 65.0f;
		CombatComponent->StaminaRegenDelay = 0.35f;
		CombatComponent->DodgeStaminaCost = 16.0f;
		CombatComponent->ParryStaminaCost = 10.0f;

		CombatComponent->OnWeaponEquipped.AddDynamic(this, &ACWCharacter::HandleWeaponEquipped);

		// 动作系统极简解耦：开局 100% 默认锁定纯徒手搏击招式体系 (DA_MannyCombat)
		// 物理武器挂载已剥离解耦（详见 docs/02_工程执行/武器系统剥离与重新装载指南.md）
		AvailableWeapons.Empty();
		if (DefaultMovesetAsset)
		{
			AvailableWeapons.Add(DefaultMovesetAsset);
		}
		CurrentWeaponIndex = 0;

		UCWWeaponDataAsset* WeaponToEquip = DefaultMovesetAsset ? DefaultMovesetAsset : (AvailableWeapons.Num() > 0 ? AvailableWeapons[0] : nullptr);
		if (WeaponToEquip)
		{
			CombatComponent->EquipWeapon(WeaponToEquip);
		}
		else
		{
			UE_LOG(LogCW, Error, TEXT("[Combat] 玩家角色未能装配任何徒手招式资产！"));
		}

		// 战斗就绪自检日志：一眼确认"武器数据资产 / 轻击招式表 / 重击蒙太奇 / 骨骼网格体"四项是否齐备
		UE_LOG(LogCW, Log,
			TEXT("[Combat] 玩家战斗就绪自检: 武器=%s | 轻击招式表=%d 段 | 重击蒙太奇=%s | 骨骼网格体=%s"),
			CombatComponent->GetCurrentWeapon() ? *CombatComponent->GetCurrentWeapon()->GetName() : TEXT("NONE"),
			CombatComponent->LightAttackCombo.Num(),
			CombatComponent->HeavyAttack.Montage ? *CombatComponent->HeavyAttack.Montage->GetName() : TEXT("NONE"),
			(GetMesh() && GetMesh()->GetSkeletalMeshAsset()) ? TEXT("已挂载") : TEXT("缺失"));

		UpdateLocomotionAnimInstance();
	}

	if (MeleeWeaponMesh)
	{
		UMaterialInstanceDynamic* WepMat = MeleeWeaponMesh->CreateAndSetMaterialInstanceDynamic(0);
		if (WepMat)
		{
			WepMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.85f, 0.92f, 1.0f));
		}
	}

	// 初始化世界里程碑事实状态校验与单写者玩家生命同步
	if (UWorld* MyWorld = GetWorld())
	{
		if (ACWGameModeBase* GM = MyWorld->GetAuthGameMode<ACWGameModeBase>())
		{
			if (SpecialStats && GM->WorldState)
			{
				const FName PlayerID(TEXT("Player"));
				if (GM->WorldState->HasEntityHealth(PlayerID))
				{
					SpecialStats->CurrentHealth = GM->WorldState->GetEntityHealth(PlayerID, SpecialStats->GetMaxHealth());
				}
				else
				{
					SpecialStats->CurrentHealth = SpecialStats->GetMaxHealth();
					if (GM->WorldSimulation)
					{
						GM->WorldSimulation->SyncEntityHealth(PlayerID, SpecialStats->CurrentHealth);
					}
				}
				SpecialStats->OnSpecialStatsChanged.Broadcast();
			}
		}
	}

	// 视口输入焦点保障已移至 BeginPlay 开头统一设置，此处仅保留 EndPlay 清理。
}

void ACWCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (!FMath::IsNearlyEqual(CurrentTimeDilation, 1.0f))
	{
		CurrentTimeDilation = 1.0f;
		if (UWorld* World = GetWorld())
		{
			UGameplayStatics::SetGlobalTimeDilation(World, 1.0f);
		}
	}
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (ULocalPlayer* LP = PC->GetLocalPlayer())
		{
			if (UEnhancedInputLocalPlayerSubsystem* EISubsystem = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			{
				if (const UCWProjectSettings* Cfg = UCWProjectSettings::Get())
				{
					if (const UCWInputConfigDataAsset* InputCfg = Cfg->ResolveInputConfig())
					{
						if (InputCfg->DefaultMappingContext)
						{
							EISubsystem->RemoveMappingContext(InputCfg->DefaultMappingContext);
						}
					}
				}
			}
		}
	}
	Super::EndPlay(EndPlayReason);
}

void ACWCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	if (APlayerController* PC = Cast<APlayerController>(NewController))
	{
		PC->bShowMouseCursor = false;
		FInputModeGameOnly InputMode;
		InputMode.SetConsumeCaptureMouseDown(false);
		PC->SetInputMode(InputMode);
		RegisterEnhancedInputMappingContext(PC);
	}
}

void ACWCharacter::PostLoad()
{
	Super::PostLoad();

	// 蓝图 CDO 序列化自愈：若蓝图资产历史序列化了 nullptr，按组件类回查挂接，保证编辑器 Details 面板正常展示配置项
	if (!CombatComponent)
	{
		CombatComponent = FindComponentByClass<UCWCombatComponent>();
	}
}

UCWLocomotionComponent* ACWCharacter::GetLocomotionComponent() const
{
	if (LocomotionComponent)
	{
		return LocomotionComponent;
	}
	return FindComponentByClass<UCWLocomotionComponent>();
}

// ==========================================
// 移动与潜行姿态转发（由 UCWLocomotionComponent 承载）
// ==========================================

void ACWCharacter::ToggleStealthMode() { if (IsDead()) return; if (UCWLocomotionComponent* L = GetLocomotionComponent()) { L->ToggleStealthMode(); } }
void ACWCharacter::SetStealthMode(bool bEnable) { if (UCWLocomotionComponent* L = GetLocomotionComponent()) { L->SetStealthMode(bEnable); } }
void ACWCharacter::UpdateStealthState(float DeltaTime) { if (UCWLocomotionComponent* L = GetLocomotionComponent()) { L->UpdateStealthState(DeltaTime); } }
void ACWCharacter::UpdateMovementConstraints() { if (UCWLocomotionComponent* L = GetLocomotionComponent()) { L->UpdateMovementConstraints(); } }
void ACWCharacter::ToggleWalkRun() { if (IsDead()) return; if (UCWLocomotionComponent* L = GetLocomotionComponent()) { L->ToggleWalkRun(); } }
void ACWCharacter::SetWalking(bool bEnable) { if (UCWLocomotionComponent* L = GetLocomotionComponent()) { L->SetWalking(bEnable); } }
void ACWCharacter::AdjustCurrentMovementSpeed(float DeltaSpeed) { if (UCWLocomotionComponent* L = GetLocomotionComponent()) { L->AdjustCurrentMovementSpeed(DeltaSpeed); } }
void ACWCharacter::OnSpeedDecreaseKey() { if (UCWLocomotionComponent* L = GetLocomotionComponent()) { L->OnSpeedDecreaseKey(); } }
void ACWCharacter::OnSpeedIncreaseKey() { if (UCWLocomotionComponent* L = GetLocomotionComponent()) { L->OnSpeedIncreaseKey(); } }
void ACWCharacter::SetWalkSpeed(float NewSpeed) { if (UCWLocomotionComponent* L = GetLocomotionComponent()) { L->SetWalkSpeed(NewSpeed); } }
void ACWCharacter::SetJogSpeed(float NewSpeed) { if (UCWLocomotionComponent* L = GetLocomotionComponent()) { L->SetJogSpeed(NewSpeed); } }
void ACWCharacter::SetCrouchSpeed(float NewSpeed) { if (UCWLocomotionComponent* L = GetLocomotionComponent()) { L->SetCrouchSpeed(NewSpeed); } }
void ACWCharacter::SetSpeedMultiplier(float NewMultiplier) { if (UCWLocomotionComponent* L = GetLocomotionComponent()) { L->SetSpeedMultiplier(NewMultiplier); } }
void ACWCharacter::ApplyRootMotionMode() { if (UCWLocomotionComponent* L = GetLocomotionComponent()) { L->ApplyRootMotionMode(); } }
void ACWCharacter::UpdateLocomotionAnimInstance() { if (UCWLocomotionComponent* L = GetLocomotionComponent()) { L->UpdateLocomotionAnimInstance(); } }

void ACWCharacter::OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	Super::OnStartCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
	if (UCWLocomotionComponent* L = GetLocomotionComponent())
	{
		L->HandleCrouchStateChanged(true);
	}
}

void ACWCharacter::OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	Super::OnEndCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
	if (UCWLocomotionComponent* L = GetLocomotionComponent())
	{
		L->HandleCrouchStateChanged(false);
	}
}

// ==========================================
// 调试热键、测试道具与 Tick/受击转发
// ==========================================

void ACWCharacter::DropTestItem() { UCWCharacterDebugLibrary::DropTestItem(this); }
void ACWCharacter::OnTogglePerceptionDebug() { UCWCharacterDebugLibrary::TogglePerceptionDebug(this); }
void ACWCharacter::OnToggleCombatDebug() { UCWCharacterDebugLibrary::ToggleCombatDebug(this); }
void ACWCharacter::OnToggleSlomo() { UCWCharacterDebugLibrary::ToggleSlomo(this); }
void ACWCharacter::ReceiveDamage(float DamageAmount, AActor* Attacker, float PoiseDamageOverride)
{
	UCWCharacterDebugLibrary::ApplyCharacterDamage(this, DamageAmount, Attacker, PoiseDamageOverride);
}

void ACWCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!bRootMotionModeApplied)
	{
		ApplyRootMotionMode();
	}

	if (UCWSaveManager* SaveMgr = UCWSaveManager::Get(this))
	{
		SaveMgr->TickPlayTime(DeltaTime);
	}

	UCWCharacterDebugLibrary::TickFallbackMovement(this);
	UCWCharacterDebugLibrary::TickZoneEntryMilestones(this);

	if (bIsDead)
	{
		return;
	}

	if (SpecialStats)
	{
		SpecialStats->RegenerateActionPoints(DeltaTime, 12.0f);
	}

	UpdateStealthState(DeltaTime);

	if (DamageFlashTimer > 0.0f || bHasBodyFlashActive)
	{
		UpdateBodyVisualFlash(DeltaTime);
	}
	if (!FMath::IsNearlyZero(CurrentCameraFOVOffset, 0.02f))
	{
		UpdateCameraImpact(DeltaTime);
	}

	UCWCharacterDebugLibrary::TickWhiteboxMeleeSweep(this, DeltaTime);
}

void ACWCharacter::EnsureBodyFlashMaterials()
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

void ACWCharacter::TriggerBodyVisualFlash(const FLinearColor& FlashColor, float Duration)
{
	EnsureBodyFlashMaterials();
	ActiveBodyFlashColor = FlashColor;
	ActiveBodyFlashDuration = FMath::Max(0.05f, Duration);
	DamageFlashTimer = ActiveBodyFlashDuration;
	bHasBodyFlashActive = true;

	for (int32 i = 0; i < BodyFlashMaterials.Num(); ++i)
	{
		if (UMaterialInstanceDynamic* Dyn = BodyFlashMaterials[i])
		{
			const uint8 Mask = BodyFlashParamMask.IsValidIndex(i) ? BodyFlashParamMask[i] : 0;
			if (Mask & 1) { Dyn->SetVectorParameterValue(TEXT("Paint Tint"), FlashColor); }
			if (Mask & 2) { Dyn->SetVectorParameterValue(TEXT("BaseColor"), FlashColor); }
			if (Mask & 4) { Dyn->SetVectorParameterValue(TEXT("Tint"), FlashColor); }
			if (Mask & 8) { Dyn->SetVectorParameterValue(TEXT("LogoTint"), FlashColor); }
			if (Mask & 16)
			{
				const float BaseEmissive = BodyFlashBaseEmissivePowers.IsValidIndex(i) ? BodyFlashBaseEmissivePowers[i] : 1.0f;
				Dyn->SetScalarParameterValue(TEXT("EmissivePower"), FMath::Max(BaseEmissive, 18.0f));
			}
		}
	}
	if (AvatarMesh)
	{
		if (UMaterialInstanceDynamic* DynMat = Cast<UMaterialInstanceDynamic>(AvatarMesh->GetMaterial(0)))
		{
			DynMat->SetVectorParameterValue(TEXT("Color"), FlashColor);
		}
	}
}

void ACWCharacter::UpdateBodyVisualFlash(float DeltaTime)
{
	DamageFlashTimer = FMath::Max(0.0f, DamageFlashTimer - DeltaTime);
	const float Alpha = (ActiveBodyFlashDuration > KINDA_SMALL_NUMBER)
		? FMath::Clamp(DamageFlashTimer / ActiveBodyFlashDuration, 0.0f, 1.0f)
		: 0.0f;
	const float Blend = Alpha * Alpha;
	for (int32 i = 0; i < BodyFlashMaterials.Num(); ++i)
	{
		if (UMaterialInstanceDynamic* Dyn = BodyFlashMaterials[i])
		{
			const uint8 Mask = BodyFlashParamMask.IsValidIndex(i) ? BodyFlashParamMask[i] : 0;
			const FLinearColor BaseTint = BodyFlashBaseTints.IsValidIndex(i) ? BodyFlashBaseTints[i] : FLinearColor::White;
			const FLinearColor BlendedTint = FMath::Lerp(BaseTint, ActiveBodyFlashColor, Blend);
			if (Mask & 1) { Dyn->SetVectorParameterValue(TEXT("Paint Tint"), BlendedTint); }
			if (Mask & 4) { Dyn->SetVectorParameterValue(TEXT("Tint"), BlendedTint); }
			if (Mask & 2)
			{
				const FLinearColor BaseCol = BodyFlashBaseColors.IsValidIndex(i) ? BodyFlashBaseColors[i] : FLinearColor::White;
				Dyn->SetVectorParameterValue(TEXT("BaseColor"), FMath::Lerp(BaseCol, ActiveBodyFlashColor, Blend));
			}
			if (Mask & 8)
			{
				const FLinearColor BaseLogo = BodyFlashBaseLogoTints.IsValidIndex(i) ? BodyFlashBaseLogoTints[i] : FLinearColor::White;
				Dyn->SetVectorParameterValue(TEXT("LogoTint"), FMath::Lerp(BaseLogo, ActiveBodyFlashColor, Blend));
			}
			if (Mask & 16)
			{
				const float BaseEmissive = BodyFlashBaseEmissivePowers.IsValidIndex(i) ? BodyFlashBaseEmissivePowers[i] : 1.0f;
				Dyn->SetScalarParameterValue(TEXT("EmissivePower"), FMath::Lerp(BaseEmissive, FMath::Max(BaseEmissive, 18.0f), Blend));
			}
		}
	}
	if (DamageFlashTimer <= 0.0f)
	{
		bHasBodyFlashActive = false;
		if (AvatarMesh)
		{
			if (UMaterialInstanceDynamic* DynMat = Cast<UMaterialInstanceDynamic>(AvatarMesh->GetMaterial(0)))
			{
				DynMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.2f, 0.5f, 0.85f));
			}
		}
	}
}

void ACWCharacter::TriggerCameraImpact(float FOVDelta, float BlendOutSpeed)
{
	if (!FollowCamera || !FMath::IsFinite(FOVDelta))
	{
		return;
	}
	if (FMath::IsNearlyZero(CurrentCameraFOVOffset, 0.05f))
	{
		BaseCameraFOV = FollowCamera->FieldOfView;
	}
	CurrentCameraFOVOffset = FMath::Clamp(CurrentCameraFOVOffset + FOVDelta, -8.0f, 8.0f);
	CameraFOVBlendSpeed = FMath::Max(2.0f, BlendOutSpeed);
	FollowCamera->SetFieldOfView(FMath::Clamp(BaseCameraFOV + CurrentCameraFOVOffset, 65.0f, 110.0f));
}

void ACWCharacter::UpdateCameraImpact(float DeltaTime)
{
	if (!FollowCamera)
	{
		CurrentCameraFOVOffset = 0.0f;
		return;
	}
	CurrentCameraFOVOffset = FMath::FInterpTo(CurrentCameraFOVOffset, 0.0f, DeltaTime, CameraFOVBlendSpeed);
	if (FMath::Abs(CurrentCameraFOVOffset) <= 0.02f)
	{
		CurrentCameraFOVOffset = 0.0f;
	}
	FollowCamera->SetFieldOfView(FMath::Clamp(BaseCameraFOV + CurrentCameraFOVOffset, 65.0f, 110.0f));
}
