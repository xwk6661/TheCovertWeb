// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/CWSaveSerializer.h"
#include "Core/CWSaveManager.h"
#include "Core/CWGameModeBase.h"
#include "Character/CWCharacter.h"
#include "Character/CWNPCCharacter.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Inventory/CWItemActor.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldClockSubsystem.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Interaction/CWSmartObjectRegistrySubsystem.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "AI/CWNPCPlannerComponent.h"
#include "AI/CWNPCStrategyService.h"
#include "Dialogue/CWSemanticProvider.h"
#include "Interaction/CWInteractableActor.h"
#include "Core/CWHUD.h"
#include "EngineUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/DateTime.h"
#include "HAL/PlatformFileManager.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonReader.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Core/CWLog.h"


bool UCWSaveSerializer::SaveGame(UCWSaveManager* Manager, const FString& SlotName, ECWSaveSlotType SaveType, const FString& CustomDisplayName)
{
	if (!Manager) { return false; }

	UWorld* World = Manager->CachedWorld.IsValid() ? Manager->CachedWorld.Get() : (Manager->GetWorld() ? Manager->GetWorld() : nullptr);
	if (!World)
	{
		UE_LOG(LogCW, Warning, TEXT("[SaveManager] 保存失败：World 指针为空"));
		return false;
	}

	ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
	if (!GM || !GM->WorldSimulation || !GM->WorldState)
	{
		UE_LOG(LogCW, Warning, TEXT("[SaveManager] 保存失败：WorldSimulation 或 WorldState 尚未就绪"));
		return false;
	}

	APlayerController* PC = World->GetFirstPlayerController();
	ACWCharacter* PlayerChar = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;

	// Decision D3: block Manual/Quick/Auto saves while player is dead to prevent poisoning slots with HP=0.
	if ((PlayerChar && PlayerChar->IsDead()) || GM->WorldState->IsEntityDead(FName(TEXT("Player"))))
	{
		UE_LOG(LogCW, Warning, TEXT("[SaveManager] 保存被拒绝：玩家处于阵亡状态 (Slot=%s)"), *SlotName);
		return false;
	}

	// 1. 采集玩家核心状态与 SPECIAL 属性
	FCWPlayerSaveRecord PlayerRec;
	if (PlayerChar)
	{
		PlayerRec.Location = PlayerChar->GetActorLocation();
		PlayerRec.Rotation = PlayerChar->GetActorRotation();
		if (PlayerChar->GetCharacterMovement())
		{
			PlayerRec.MovementMode = static_cast<uint8>(PlayerChar->GetCharacterMovement()->MovementMode);
		}

		if (PlayerChar->SpecialStats)
		{
			PlayerRec.Strength = PlayerChar->SpecialStats->Strength;
			PlayerRec.Perception = PlayerChar->SpecialStats->Perception;
			PlayerRec.Endurance = PlayerChar->SpecialStats->Endurance;
			PlayerRec.Charisma = PlayerChar->SpecialStats->Charisma;
			PlayerRec.Intelligence = PlayerChar->SpecialStats->Intelligence;
			PlayerRec.Agility = PlayerChar->SpecialStats->Agility;
			PlayerRec.Luck = PlayerChar->SpecialStats->Luck;

			PlayerRec.CharacterLevel = PlayerChar->SpecialStats->CharacterLevel;
			PlayerRec.CurrentXP = PlayerChar->SpecialStats->CurrentXP;
			PlayerRec.UnassignedSkillPoints = PlayerChar->SpecialStats->UnassignedSkillPoints;

			PlayerRec.CurrentHealth = PlayerChar->SpecialStats->CurrentHealth;
			PlayerRec.CurrentActionPoints = PlayerChar->SpecialStats->CurrentActionPoints;
			PlayerRec.CurrentCarryWeight = PlayerChar->SpecialStats->CurrentCarryWeight;

			PlayerRec.SkillLevelUpPoints = PlayerChar->SpecialStats->SkillLevelUpPoints;
			PlayerRec.SkillModifiers = PlayerChar->SpecialStats->SkillModifiers;
		}

		PlayerRec.bIsStealthMode = PlayerChar->IsInStealthMode();

		// 同步更新 WorldSimulation 中 Player_Pawn 的位移增量快照
		FCWActorDeltaRecord PawnDelta;
		PawnDelta.ActorPersistentID = FName(TEXT("Player_Pawn"));
		PawnDelta.bPositionModified = true;
		PawnDelta.ModifiedLocation = PlayerRec.Location;
		PawnDelta.ModifiedRotation = PlayerRec.Rotation;

		GM->WorldSimulation->UpsertActorDelta(PawnDelta);
	}

	// 2. 导出因果权威世界模拟器增量快照
	FString WorldDeltaJson;
	if (!GM->WorldSimulation->ExportDeltaSave(WorldDeltaJson))
	{
		UE_LOG(LogCW, Error, TEXT("[SaveManager] 导出 WorldSimulation 增量存档失败"));
		return false;
	}

	TSharedPtr<FJsonObject> WorldDeltaObj;
	TSharedRef<TJsonReader<>> DeltaReader = TJsonReaderFactory<>::Create(WorldDeltaJson);
	FJsonSerializer::Deserialize(DeltaReader, WorldDeltaObj);

	// 3. 采集世界所有 NPC 的状态记录（位置、血量、存活、行为包、对话节点、着色）
	TArray<TSharedPtr<FJsonValue>> NPCArray;
	// 注：本文件内的 TActorIterator 均为「构建/装配期一次性扫描（非运行时热路径）」，
	// 按 WP-09 分批迁移策略保留（批3），不在每帧 Tick 中执行。
	for (TActorIterator<ACWNPCCharacter> NPCIt(World); NPCIt; ++NPCIt)
	{
		ACWNPCCharacter* NPC = *NPCIt;
		if (NPC)
		{
			TSharedRef<FJsonObject> NPCObj = MakeShared<FJsonObject>();
			NPCObj->SetStringField(TEXT("NPCID"), NPC->NPCID.ToString());
			NPCObj->SetStringField(TEXT("DisplayName"), NPC->DisplayName.ToString());
			NPCObj->SetNumberField(TEXT("LocX"), NPC->GetActorLocation().X);
			NPCObj->SetNumberField(TEXT("LocY"), NPC->GetActorLocation().Y);
			NPCObj->SetNumberField(TEXT("LocZ"), NPC->GetActorLocation().Z);
			NPCObj->SetNumberField(TEXT("Pitch"), NPC->GetActorRotation().Pitch);
			NPCObj->SetNumberField(TEXT("Yaw"), NPC->GetActorRotation().Yaw);
			NPCObj->SetNumberField(TEXT("Roll"), NPC->GetActorRotation().Roll);
			NPCObj->SetNumberField(TEXT("BehaviorPackage"), static_cast<int32>(NPC->CurrentBehaviorPackage));
			NPCObj->SetStringField(TEXT("CurrentDialogueNode"), NPC->CurrentDialogueNode.ToString());
			NPCObj->SetBoolField(TEXT("bIsDead"), NPC->IsDead());
			NPCObj->SetBoolField(TEXT("bHasYielded"), NPC->bHasYielded);

			float NPCHealth = NPC->SpecialStats ? NPC->SpecialStats->CurrentHealth : 100.0f;
			NPCObj->SetNumberField(TEXT("CurrentHealth"), NPCHealth);
			if (NPC->SpecialStats)
			{
				NPCObj->SetStringField(TEXT("NPCGuid"), NPC->SpecialStats->NPCGuid.ToString());
			}

			NPCObj->SetNumberField(TEXT("ColorR"), NPC->AvatarBaseColor.R);
			NPCObj->SetNumberField(TEXT("ColorG"), NPC->AvatarBaseColor.G);
			NPCObj->SetNumberField(TEXT("ColorB"), NPC->AvatarBaseColor.B);

			NPCArray.Add(MakeShared<FJsonValueObject>(NPCObj));
		}
	}

	// 4. 采集地面物理动态道具状态（休眠状态、坐标、原主）
	TArray<TSharedPtr<FJsonValue>> ItemArray;
	for (TActorIterator<ACWItemActor> ItemIt(World); ItemIt; ++ItemIt)
	{
		ACWItemActor* Item = *ItemIt;
		if (Item)
		{
			TSharedRef<FJsonObject> ItemObj = MakeShared<FJsonObject>();
			ItemObj->SetStringField(TEXT("ItemUniqueID"), Item->ItemUniqueId.ToString());
			ItemObj->SetStringField(TEXT("DisplayName"), Item->DisplayName.ToString());
			ItemObj->SetNumberField(TEXT("Count"), Item->Count);
			ItemObj->SetBoolField(TEXT("bIsStolen"), Item->bIsStolen);
			ItemObj->SetStringField(TEXT("OriginalOwnerID"), Item->OriginalOwnerID.ToString());
			ItemObj->SetNumberField(TEXT("LocX"), Item->GetActorLocation().X);
			ItemObj->SetNumberField(TEXT("LocY"), Item->GetActorLocation().Y);
			ItemObj->SetNumberField(TEXT("LocZ"), Item->GetActorLocation().Z);
			ItemObj->SetNumberField(TEXT("Pitch"), Item->GetActorRotation().Pitch);
			ItemObj->SetNumberField(TEXT("Yaw"), Item->GetActorRotation().Yaw);
			ItemObj->SetNumberField(TEXT("Roll"), Item->GetActorRotation().Roll);
			ItemObj->SetBoolField(TEXT("bIsAsleep"), Item->bIsAsleep);
			ItemObj->SetBoolField(TEXT("bHiddenInGame"), Item->IsHidden());
			ItemArray.Add(MakeShared<FJsonValueObject>(ItemObj));
		}
	}

	// 5. 采集关卡交互阻挡路障状态（支持多路障并保留首路障兼容字段）
	TSharedRef<FJsonObject> WorldPropsObj = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> BarriersObj = MakeShared<FJsonObject>();
	bool bGateBarrierRetracted = false;
	bool bFoundFirstBarrier = false;
	for (TActorIterator<AActor> ActIt(World); ActIt; ++ActIt)
	{
		if (ActIt->ActorHasTag(FName(TEXT("SceneBarrier"))) || ActIt->ActorHasTag(FName(TEXT("RetractableBarrier"))))
		{
			const bool bHidden = ActIt->IsHidden();
			if (!bFoundFirstBarrier)
			{
				bGateBarrierRetracted = bHidden;
				bFoundFirstBarrier = true;
			}
			BarriersObj->SetBoolField(ActIt->GetName(), bHidden);
		}
	}
	WorldPropsObj->SetBoolField(TEXT("SceneBarrier_Retracted"), bGateBarrierRetracted);
	WorldPropsObj->SetObjectField(TEXT("SceneBarriers"), BarriersObj);

	// 5b. 采集关卡内所有可交互实体状态（门禁/宝箱/尸体/告示板等的激活、开关、锁具与调查态）
	TArray<TSharedPtr<FJsonValue>> InteractableArray;
	for (TActorIterator<ACWInteractableActor> IntIt(World); IntIt; ++IntIt)
	{
		ACWInteractableActor* Interactable = *IntIt;
		if (!Interactable || Interactable->InteractableID.IsNone())
		{
			continue;
		}
		TSharedRef<FJsonObject> IntObj = MakeShared<FJsonObject>();
		IntObj->SetStringField(TEXT("InteractableID"), Interactable->InteractableID.ToString());
		IntObj->SetBoolField(TEXT("bIsActive"), Interactable->bIsActive);
		IntObj->SetBoolField(TEXT("bIsOpened"), Interactable->bIsOpened);
		IntObj->SetBoolField(TEXT("bIsLocked"), Interactable->bIsLocked);
		IntObj->SetBoolField(TEXT("bHasBeenInvestigated"), Interactable->bHasBeenInvestigated);
		IntObj->SetBoolField(TEXT("bHiddenInGame"), Interactable->IsHidden());
		InteractableArray.Add(MakeShared<FJsonValueObject>(IntObj));
	}

	// 6. 装配完整 Payload 数据包
	TSharedRef<FJsonObject> PayloadObj = MakeShared<FJsonObject>();
	if (WorldDeltaObj.IsValid())
	{
		PayloadObj->SetObjectField(TEXT("WorldDelta"), WorldDeltaObj);
	}

	TSharedRef<FJsonObject> PlayerObj = MakeShared<FJsonObject>();
	PlayerObj->SetNumberField(TEXT("LocX"), PlayerRec.Location.X);
	PlayerObj->SetNumberField(TEXT("LocY"), PlayerRec.Location.Y);
	PlayerObj->SetNumberField(TEXT("LocZ"), PlayerRec.Location.Z);
	PlayerObj->SetNumberField(TEXT("Pitch"), PlayerRec.Rotation.Pitch);
	PlayerObj->SetNumberField(TEXT("Yaw"), PlayerRec.Rotation.Yaw);
	PlayerObj->SetNumberField(TEXT("Roll"), PlayerRec.Rotation.Roll);
	PlayerObj->SetNumberField(TEXT("MovementMode"), PlayerRec.MovementMode);

	PlayerObj->SetNumberField(TEXT("Strength"), PlayerRec.Strength);
	PlayerObj->SetNumberField(TEXT("Perception"), PlayerRec.Perception);
	PlayerObj->SetNumberField(TEXT("Endurance"), PlayerRec.Endurance);
	PlayerObj->SetNumberField(TEXT("Charisma"), PlayerRec.Charisma);
	PlayerObj->SetNumberField(TEXT("Intelligence"), PlayerRec.Intelligence);
	PlayerObj->SetNumberField(TEXT("Agility"), PlayerRec.Agility);
	PlayerObj->SetNumberField(TEXT("Luck"), PlayerRec.Luck);

	PlayerObj->SetNumberField(TEXT("CharacterLevel"), PlayerRec.CharacterLevel);
	PlayerObj->SetNumberField(TEXT("CurrentXP"), PlayerRec.CurrentXP);
	PlayerObj->SetNumberField(TEXT("UnassignedSkillPoints"), PlayerRec.UnassignedSkillPoints);
	if (PlayerChar && PlayerChar->SpecialStats)
	{
		PlayerObj->SetNumberField(TEXT("UnassignedStatPoints"), PlayerChar->SpecialStats->UnassignedStatPoints);
	}
	PlayerObj->SetNumberField(TEXT("CurrentHealth"), PlayerRec.CurrentHealth);
	PlayerObj->SetNumberField(TEXT("CurrentActionPoints"), PlayerRec.CurrentActionPoints);
	PlayerObj->SetNumberField(TEXT("CurrentCarryWeight"), PlayerRec.CurrentCarryWeight);

	PlayerObj->SetBoolField(TEXT("bIsStealthMode"), PlayerRec.bIsStealthMode);

	TSharedRef<FJsonObject> SkillUpObj = MakeShared<FJsonObject>();
	for (const auto& Pair : PlayerRec.SkillLevelUpPoints)
	{
		SkillUpObj->SetNumberField(Pair.Key.ToString(), Pair.Value);
	}
	PlayerObj->SetObjectField(TEXT("SkillLevelUpPoints"), SkillUpObj);

	TSharedRef<FJsonObject> SkillModObj = MakeShared<FJsonObject>();
	for (const auto& Pair : PlayerRec.SkillModifiers)
	{
		SkillModObj->SetNumberField(Pair.Key.ToString(), Pair.Value);
	}
	PlayerObj->SetObjectField(TEXT("SkillModifiers"), SkillModObj);

	PayloadObj->SetObjectField(TEXT("Player"), PlayerObj);
	PayloadObj->SetArrayField(TEXT("NPCs"), NPCArray);
	PayloadObj->SetArrayField(TEXT("WorldItems"), ItemArray);
	PayloadObj->SetObjectField(TEXT("WorldProps"), WorldPropsObj);
	PayloadObj->SetArrayField(TEXT("Interactables"), InteractableArray);

	// 6b. [v2] 独立保存对话微树缓存段 Payload.DialogueMicroTrees（严禁放进 WorldDelta，避免双份平铺膨胀）
	{
		TSharedRef<FJsonObject> MicroTreesObj = MakeShared<FJsonObject>();
		for (TActorIterator<ACWNPCCharacter> TreeIt(World); TreeIt; ++TreeIt)
		{
			ACWNPCCharacter* TreeNPC = *TreeIt;
			if (!TreeNPC || TreeNPC->NPCID.IsNone()) { continue; }
			if (const UCWNPCCognitiveComponent* CogComp = TreeNPC->GetCognitiveComponent())
			{
				const FString& MicroTreeJson = CogComp->GetSerializedMicroTreeJson();
				if (!MicroTreeJson.IsEmpty())
				{
					TSharedPtr<FJsonObject> ParsedTree;
					TSharedRef<TJsonReader<>> TreeReader = TJsonReaderFactory<>::Create(MicroTreeJson);
					if (FJsonSerializer::Deserialize(TreeReader, ParsedTree) && ParsedTree.IsValid())
					{
						MicroTreesObj->SetObjectField(TreeNPC->NPCID.ToString(), ParsedTree);
					}
					else
					{
						MicroTreesObj->SetStringField(TreeNPC->NPCID.ToString(), MicroTreeJson);
					}
				}
			}
		}
		PayloadObj->SetObjectField(TEXT("DialogueMicroTrees"), MicroTreesObj);
	}
	if (const UCWWorldClockSubsystem* Clock = World->GetSubsystem<UCWWorldClockSubsystem>())
	{
		PayloadObj->SetNumberField(TEXT("WorldClockHour"), Clock->GetCurrentHour());
		PayloadObj->SetNumberField(TEXT("WorldClockDay"), Clock->GetCurrentDay());
		PayloadObj->SetNumberField(TEXT("WorldClockTimeScale"), Clock->GetTimeScaleHoursPerSecond());
		PayloadObj->SetBoolField(TEXT("WorldClockPaused"), Clock->IsClockPaused());
		PayloadObj->SetBoolField(TEXT("CrisisActive"), Clock->IsCrisisActive());
		PayloadObj->SetBoolField(TEXT("CrisisExpired"), Clock->IsCrisisExpired());
		PayloadObj->SetNumberField(TEXT("CrisisRemainingSeconds"), Clock->GetCrisisRemainingSeconds());
	}

	FString PayloadString;
	TSharedRef<TJsonWriter<>> PayloadWriter = TJsonWriterFactory<>::Create(&PayloadString);
	FJsonSerializer::Serialize(PayloadObj, PayloadWriter);

	// 7. 装配老滚式轻量级 Header 元数据块
	int64 NowUnix = FDateTime::UtcNow().ToUnixTimestamp();
	FString LocationName = Manager->ResolveLocationName(PlayerRec.Location);

	FString TypeStr = TEXT("Manual");
	if (SaveType == ECWSaveSlotType::Quick) TypeStr = TEXT("Quick");
	else if (SaveType == ECWSaveSlotType::Auto) TypeStr = TEXT("Auto");

	FString FinalDisplayName = CustomDisplayName;
	if (FinalDisplayName.IsEmpty())
	{
		if (SaveType == ECWSaveSlotType::Quick)
		{
			FinalDisplayName = FString::Printf(TEXT("快速存档 · %s"), *LocationName);
		}
		else if (SaveType == ECWSaveSlotType::Auto)
		{
			FinalDisplayName = FString::Printf(TEXT("自动存档 · %s"), *LocationName);
		}
		else
		{
			FinalDisplayName = FString::Printf(TEXT("%s · %s"), *SlotName, *LocationName);
		}
	}

	TSharedRef<FJsonObject> HeaderObj = MakeShared<FJsonObject>();
	HeaderObj->SetNumberField(TEXT("SaveVersion"), 2);
	HeaderObj->SetStringField(TEXT("SlotName"), SlotName);
	HeaderObj->SetStringField(TEXT("SaveType"), TypeStr);
	HeaderObj->SetStringField(TEXT("DisplayName"), FinalDisplayName);
	HeaderObj->SetNumberField(TEXT("RealTimestamp"), static_cast<double>(NowUnix));
	HeaderObj->SetStringField(TEXT("DateFormatted"), FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S")));
	HeaderObj->SetNumberField(TEXT("PlayTimeSeconds"), Manager->AccumulatedPlayTime);
	HeaderObj->SetStringField(TEXT("PlayTimeFormatted"), Manager->FormatPlayTime(Manager->AccumulatedPlayTime));
	HeaderObj->SetStringField(TEXT("CharacterName"),
		UCWContentRegistrySubsystem::ResolveMetadataString(
			Manager, FName(TEXT("Save.CharacterName.Default")), TEXT("Wanderer")));
	HeaderObj->SetNumberField(TEXT("CharacterLevel"), PlayerRec.CharacterLevel);
	HeaderObj->SetNumberField(TEXT("Health"), PlayerRec.CurrentHealth);
	HeaderObj->SetNumberField(TEXT("MaxHealth"), 80.0f + (PlayerRec.Endurance * 20.0f));
	HeaderObj->SetStringField(TEXT("LocationName"), LocationName);
	FString ResolvedQuestSummary;
	if (const UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World))
	{
		const TArray<FCWQuestRuntimeState> ActiveQuests = QuestWeb->GetActiveQuestsSnapshot(GM->WorldState);
		if (ActiveQuests.Num() > 0)
		{
			ResolvedQuestSummary = QuestWeb->GetQuestTitle(ActiveQuests[0].QuestID);
			if (ResolvedQuestSummary.IsEmpty())
			{
				ResolvedQuestSummary = ActiveQuests[0].QuestID.ToString();
			}
		}
	}
	if (ResolvedQuestSummary.IsEmpty())
	{
		ResolvedQuestSummary = UCWContentRegistrySubsystem::ResolveMetadataString(
			Manager, FName(TEXT("Save.ActiveQuestSummary.Default")), TEXT("Quest in progress"));
	}
	HeaderObj->SetStringField(TEXT("ActiveQuestSummary"), ResolvedQuestSummary);
	HeaderObj->SetStringField(TEXT("MapName"), UGameplayStatics::GetCurrentLevelName(World, true));
	FString ActivePackIDStr;
	if (const UCWContentRegistrySubsystem* ContentReg = UCWContentRegistrySubsystem::Get(World))
	{
		if (!ContentReg->GetActivePackID().IsNone())
		{
			ActivePackIDStr = ContentReg->GetActivePackID().ToString();
		}
	}
	HeaderObj->SetStringField(TEXT("PackID"), ActivePackIDStr);
	HeaderObj->SetNumberField(TEXT("Checksum"), static_cast<double>(Manager->ComputePayloadChecksum(PayloadString)));

	// 8. 组装根对象并执行原子磁盘写入 (.tmp -> .bak -> target)
	TSharedRef<FJsonObject> RootObject = MakeShared<FJsonObject>();
	RootObject->SetObjectField(TEXT("Header"), HeaderObj);
	RootObject->SetObjectField(TEXT("Payload"), PayloadObj);

	// 平铺镜像字段（向后兼容基准测试套件断言）
	if (WorldDeltaObj.IsValid())
	{
		for (const auto& Pair : WorldDeltaObj->Values)
		{
			RootObject->SetField(Pair.Key, Pair.Value);
		}
	}

	FString FullJsonString;
	TSharedRef<TJsonWriter<>> RootWriter = TJsonWriterFactory<>::Create(&FullJsonString);
	if (!FJsonSerializer::Serialize(RootObject, RootWriter))
	{
		UE_LOG(LogCW, Error, TEXT("[SaveManager] 序列化 RootObject 至 JSON 失败"));
		return false;
	}

	FString TargetFilePath = Manager->GetSaveFilePath(SlotName);
	FString TempFilePath = TargetFilePath + TEXT(".tmp");
	FString BakFilePath = TargetFilePath + TEXT(".bak");

	// 确保存档根目录存在
	IFileManager::Get().MakeDirectory(*Manager->GetSaveDirectory(), true);

	// 步骤一：先写入临时文件（强制 UTF-8 无 BOM，避免含中文时退化为 UTF-16 LE 破坏跨平台解析）
	if (!FFileHelper::SaveStringToFile(FullJsonString, *TempFilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogCW, Error, TEXT("[SaveManager] 写入临时存档文件失败: %s"), *TempFilePath);
		return false;
	}

	// 步骤二：校验临时文件完整性
	if (!FPaths::FileExists(TempFilePath) || IFileManager::Get().FileSize(*TempFilePath) <= 0)
	{
		UE_LOG(LogCW, Error, TEXT("[SaveManager] 临时存档文件校验失败 (%s)"), *TempFilePath);
		IFileManager::Get().Delete(*TempFilePath);
		return false;
	}

	// 步骤三：若已有旧存档，先行生成 .bak 备份副本
	if (FPaths::FileExists(TargetFilePath))
	{
		const uint32 CopyResult = IFileManager::Get().Copy(*BakFilePath, *TargetFilePath);
		if (CopyResult != COPY_OK)
		{
			UE_LOG(LogCW, Warning, TEXT("[SaveManager] 生成备份副本失败 (Err=%u): %s"), CopyResult, *BakFilePath);
		}
	}

	// 步骤四：原子移动覆盖正式存档文件
	if (!IFileManager::Get().Move(*TargetFilePath, *TempFilePath, true, true))
	{
		UE_LOG(LogCW, Error, TEXT("[SaveManager] 原子移动临时存档至正式目标失败: %s"), *TargetFilePath);
		IFileManager::Get().Delete(*TempFilePath);
		return false;
	}

	UE_LOG(LogCW, Display, TEXT("[SaveManager] 游戏进度成功保存至 %s (槽位: %s, 标题: %s, 大小: %lld 字节)"),
		*TargetFilePath, *SlotName, *FinalDisplayName, IFileManager::Get().FileSize(*TargetFilePath));

	if (ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
	{
		FString ToastMsg = FString::Printf(TEXT("【系统存档】游戏进度已成功储存：%s"), *FinalDisplayName);
		AIHUD->ShowNotification(ToastMsg, FLinearColor(0.2f, 1.0f, 0.45f));
	}

	return true;
}


bool UCWSaveSerializer::LoadAndValidateSaveRootJson(
	UCWSaveManager* Manager, UWorld* World, const FString& SlotName, TSharedPtr<FJsonObject>& OutRootObj, FString& OutJsonContent)
{
	FString TargetFilePath = Manager->GetSaveFilePath(SlotName);
	FString BakFilePath = TargetFilePath + TEXT(".bak");

	// 若主存档不存在，尝试从 .bak 备份中回溯恢复
	if (!FPaths::FileExists(TargetFilePath))
	{
		if (FPaths::FileExists(BakFilePath))
		{
			UE_LOG(LogCW, Warning, TEXT("[SaveManager] 主存档缺失，自动从备份副本 %s 中回溯恢复"), *BakFilePath);
			IFileManager::Get().Copy(*TargetFilePath, *BakFilePath);
		}
		else
		{
			UE_LOG(LogCW, Warning, TEXT("[SaveManager] 未找到存档文件: %s"), *TargetFilePath);
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				if (ACWHUD* AIHUD = Cast<ACWHUD>(PC->GetHUD()))
				{
					AIHUD->ShowNotification(TEXT("【系统读取】未找到该存档文件！"), FLinearColor(1.0f, 0.35f, 0.35f));
				}
			}
			return false;
		}
	}

	FString JsonContent;
	if (!FFileHelper::LoadFileToString(JsonContent, *TargetFilePath))
	{
		UE_LOG(LogCW, Error, TEXT("[SaveManager] 读取存档文件失败: %s"), *TargetFilePath);
		return false;
	}

	TSharedPtr<FJsonObject> OutRootObject;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonContent);
	bool bDeserializeSuccess = FJsonSerializer::Deserialize(Reader, OutRootObject) && OutRootObject.IsValid();

	// P0-3: 校验和检查 (Checksum Validation)
	bool bChecksumMatch = true;
	if (bDeserializeSuccess)
	{
		const TSharedPtr<FJsonObject>* HeaderCheckObj;
		double StoredChecksumVal = 0.0;
		const TSharedPtr<FJsonObject>* PayloadCheckObj = nullptr;
		if (!OutRootObject->TryGetObjectField(TEXT("Header"), HeaderCheckObj) || !HeaderCheckObj || !(*HeaderCheckObj).IsValid() ||
			!(*HeaderCheckObj)->TryGetNumberField(TEXT("Checksum"), StoredChecksumVal) ||
			!OutRootObject->TryGetObjectField(TEXT("Payload"), PayloadCheckObj) || !PayloadCheckObj || !(*PayloadCheckObj).IsValid())
		{
			UE_LOG(LogCW, Warning, TEXT("[SaveManager] 主存档缺少 Header/Checksum/Payload 字段，触发备份恢复: %s"), *SlotName);
			bChecksumMatch = false;
		}
		else
		{
			const uint32 StoredChecksum = static_cast<uint32>(StoredChecksumVal);
			FString LoadedPayloadString;
			TSharedRef<TJsonWriter<>> PayloadWriter = TJsonWriterFactory<>::Create(&LoadedPayloadString);
			FJsonSerializer::Serialize((*PayloadCheckObj).ToSharedRef(), PayloadWriter);
			const uint32 ComputedChecksum = Manager->ComputePayloadChecksum(LoadedPayloadString);
			if (ComputedChecksum != StoredChecksum)
			{
				UE_LOG(LogCW, Warning, TEXT("[SaveManager] 存档校验和不匹配 (存储值: %u, 计算值: %u)，触发备份恢复: %s"),
					StoredChecksum, ComputedChecksum, *SlotName);
				bChecksumMatch = false;
			}
		}
	}

	if (!bDeserializeSuccess || !bChecksumMatch)
	{
		// 主文件损坏或校验和失败时自动尝试从 .bak 容灾恢复
		if (FPaths::FileExists(BakFilePath))
		{
			UE_LOG(LogCW, Warning, TEXT("[SaveManager] 主存档已损坏或被篡改，启动自动容灾恢复: %s"), *BakFilePath);
			if (!FFileHelper::LoadFileToString(JsonContent, *BakFilePath))
			{
				UE_LOG(LogCW, Error, TEXT("[SaveManager] 无法读取备份镜像文件: %s"), *BakFilePath);
				return false;
			}
			Reader = TJsonReaderFactory<>::Create(JsonContent);
			if (!FJsonSerializer::Deserialize(Reader, OutRootObject) || !OutRootObject.IsValid())
			{
				UE_LOG(LogCW, Error, TEXT("[SaveManager] 备份镜像同样损坏，无法恢复！"));
				return false;
			}
			// 校验备份镜像校验和（缺失 Checksum 同样视为损坏），避免用损坏备份污染主文件。
			const TSharedPtr<FJsonObject>* BakHeaderObj = nullptr;
			const TSharedPtr<FJsonObject>* BakPayloadObj = nullptr;
			double BakChecksumVal = 0.0;
			if (!OutRootObject->TryGetObjectField(TEXT("Header"), BakHeaderObj) || !BakHeaderObj || !(*BakHeaderObj).IsValid() ||
				!(*BakHeaderObj)->TryGetNumberField(TEXT("Checksum"), BakChecksumVal) ||
				!OutRootObject->TryGetObjectField(TEXT("Payload"), BakPayloadObj) || !BakPayloadObj || !(*BakPayloadObj).IsValid())
			{
				UE_LOG(LogCW, Error, TEXT("[SaveManager] 备份镜像缺少必要头或校验和字段，拒绝恢复！"));
				return false;
			}
			FString BakPayloadStr;
			TSharedRef<TJsonWriter<>> BakWriter = TJsonWriterFactory<>::Create(&BakPayloadStr);
			FJsonSerializer::Serialize((*BakPayloadObj).ToSharedRef(), BakWriter);
			if (Manager->ComputePayloadChecksum(BakPayloadStr) != static_cast<uint32>(BakChecksumVal))
			{
				UE_LOG(LogCW, Error, TEXT("[SaveManager] 备份镜像校验和同样不匹配，拒绝恢复！"));
				return false;
			}
			// 自动修复主存档文件
			IFileManager::Get().Copy(*TargetFilePath, *BakFilePath, true);
		}
		else
		{
			UE_LOG(LogCW, Error, TEXT("[SaveManager] 反序列化 JSON 失败且无备份: %s"), *TargetFilePath);
			return false;
		}
	}

	// 0. 跨内容包安全校验（若存档头与当前场景均携带有效 PackID 且不一致，拒绝误读）
	{
		const TSharedPtr<FJsonObject>* PreCheckHeader = nullptr;
		FString SavedPackID;
		if (OutRootObject->TryGetObjectField(TEXT("Header"), PreCheckHeader) && PreCheckHeader && (*PreCheckHeader).IsValid())
		{
			(*PreCheckHeader)->TryGetStringField(TEXT("PackID"), SavedPackID);
		}
		if (!SavedPackID.IsEmpty())
		{
			if (const UCWContentRegistrySubsystem* ContentReg = UCWContentRegistrySubsystem::Get(World))
			{
				const FName ActivePack = ContentReg->GetActivePackID();
				if (!ActivePack.IsNone() && !ActivePack.ToString().Equals(SavedPackID, ESearchCase::IgnoreCase))
				{
					UE_LOG(LogCW, Warning, TEXT("[SaveManager] 拒绝跨内容包读档：存档=%s，当前场景=%s"),
						*SavedPackID, *ActivePack.ToString());
					if (APlayerController* GuardPC = World->GetFirstPlayerController())
					{
						if (ACWHUD* GuardHUD = Cast<ACWHUD>(GuardPC->GetHUD()))
						{
							GuardHUD->ShowNotification(
								FString::Printf(TEXT("【系统读取】存档所属场景（%s）与当前关卡不匹配，已拦截！"), *SavedPackID),
								FLinearColor(1.0f, 0.35f, 0.35f));
						}
					}
					return false;
				}
			}
		}
	}

	OutRootObj = OutRootObject;
	OutJsonContent = JsonContent;
	return true;
}

bool UCWSaveSerializer::RestoreWorldSimulationState(
	UWorld* World, ACWGameModeBase* GM, const TSharedPtr<FJsonObject>& RootObj, const FString& JsonContent, const FString& TargetFilePath)
{
	// 1. 恢复 WorldSimulation 增量因果状态
	bool bWorldRestored = false;
	const TSharedPtr<FJsonObject>* PayloadObj = nullptr;
	if (RootObj->TryGetObjectField(TEXT("Payload"), PayloadObj) && PayloadObj && (*PayloadObj).IsValid())
	{
		const TSharedPtr<FJsonObject>* DeltaObj;
		if ((*PayloadObj)->TryGetObjectField(TEXT("WorldDelta"), DeltaObj))
		{
			FString DeltaJson;
			TSharedRef<TJsonWriter<>> DeltaWriter = TJsonWriterFactory<>::Create(&DeltaJson);
			FJsonSerializer::Serialize((*DeltaObj).ToSharedRef(), DeltaWriter);
			bWorldRestored = GM->WorldSimulation->ImportDeltaSave(DeltaJson);
		}
		if (UCWWorldClockSubsystem* Clock = World->GetSubsystem<UCWWorldClockSubsystem>())
		{
			double SavedHour = 14.0;
			int32 SavedDay = Clock->GetCurrentDay();
			if ((*PayloadObj)->TryGetNumberField(TEXT("WorldClockHour"), SavedHour))
			{
				(*PayloadObj)->TryGetNumberField(TEXT("WorldClockDay"), SavedDay);
				Clock->SetTimeOfDay(static_cast<float>(SavedHour), SavedDay);
			}
			double SavedScale = Clock->GetTimeScaleHoursPerSecond();
			if ((*PayloadObj)->TryGetNumberField(TEXT("WorldClockTimeScale"), SavedScale))
			{
				Clock->SetTimeScaleHoursPerSecond(static_cast<float>(SavedScale));
			}
			bool bSavedPaused = Clock->IsClockPaused();
			if ((*PayloadObj)->TryGetBoolField(TEXT("WorldClockPaused"), bSavedPaused))
			{
				Clock->SetClockPaused(bSavedPaused);
			}
			bool bSavedCrisisActive = false;
			bool bSavedCrisisExpired = false;
			double SavedCrisisRemaining = Clock->GetCrisisRemainingSeconds();
			if ((*PayloadObj)->TryGetBoolField(TEXT("CrisisActive"), bSavedCrisisActive))
			{
				(*PayloadObj)->TryGetBoolField(TEXT("CrisisExpired"), bSavedCrisisExpired);
				(*PayloadObj)->TryGetNumberField(TEXT("CrisisRemainingSeconds"), SavedCrisisRemaining);
				Clock->RestoreCrisisState(bSavedCrisisActive, static_cast<float>(SavedCrisisRemaining), bSavedCrisisExpired);
			}
		}
	}
	else
	{
		bWorldRestored = GM->WorldSimulation->ImportDeltaSave(JsonContent);
	}

	if (UCWSmartObjectRegistrySubsystem* Registry = World->GetSubsystem<UCWSmartObjectRegistrySubsystem>())
	{
		for (TActorIterator<ACWNPCCharacter> ResetSOIt(World); ResetSOIt; ++ResetSOIt)
		{
			if (ACWAIController* AI = (*ResetSOIt)->GetCWAIController())
			{
				AI->ReleaseActiveSmartObjectSlot();
			}
		}
	}

	if (!bWorldRestored)
	{
		UE_LOG(LogCW, Error, TEXT("[SaveManager] ImportDeltaSave 执行失败: %s"), *TargetFilePath);
		return false;
	}

	if (UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World))
	{
		QuestWeb->RebuildIndexFromWorldState(GM->WorldState, UCWContentRegistrySubsystem::Get(World), GM->WorldSimulation);
	}

	for (TActorIterator<ACWNPCCharacter> MemIt(World); MemIt; ++MemIt)
	{
		if (ACWNPCCharacter* LoadedNPC = *MemIt)
		{
			if (UCWNPCMemoryComponent* MemComp = LoadedNPC->GetMemoryComponent())
			{
				MemComp->LoadFromWorldState(GM->WorldState);
			}
			if (UCWNPCCognitiveComponent* CogComp = LoadedNPC->GetCognitiveComponent())
			{
				CogComp->ResetRuntimeStateForLoad();
			}
			if (UCWNPCPlannerComponent* PlannerComp = LoadedNPC->GetPlannerComponent())
			{
				PlannerComp->ResetPlannerState();
			}
		}
	}

	// 1b. [v2] 回灌 Payload.DialogueMicroTrees：严格排在 ResetRuntimeStateForLoad() 之后；旧档缺键时保持已 Reset 的空态
	if (PayloadObj && PayloadObj->IsValid())
	{
		const TSharedPtr<FJsonObject>* MicroTreesObj = nullptr;
		if ((*PayloadObj)->TryGetObjectField(TEXT("DialogueMicroTrees"), MicroTreesObj) && MicroTreesObj && (*MicroTreesObj).IsValid())
		{
			for (TActorIterator<ACWNPCCharacter> TreeIt(World); TreeIt; ++TreeIt)
			{
				ACWNPCCharacter* TreeNPC = *TreeIt;
				if (!TreeNPC || TreeNPC->NPCID.IsNone()) { continue; }
				UCWNPCCognitiveComponent* CogComp = TreeNPC->GetCognitiveComponent();
				if (!CogComp) { continue; }

				const FString KeyStr = TreeNPC->NPCID.ToString();
				const TSharedPtr<FJsonObject>* TreeValObj = nullptr;
				FString TreeValStr;
				if ((*MicroTreesObj)->TryGetObjectField(KeyStr, TreeValObj) && TreeValObj && (*TreeValObj).IsValid())
				{
					FString SerializedTree;
					TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> TreeWriter =
						TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&SerializedTree);
					if (FJsonSerializer::Serialize((*TreeValObj).ToSharedRef(), TreeWriter))
					{
						CogComp->SetSerializedMicroTreeJson(SerializedTree);
					}
				}
				else if ((*MicroTreesObj)->TryGetStringField(KeyStr, TreeValStr) && !TreeValStr.IsEmpty())
				{
					CogComp->SetSerializedMicroTreeJson(TreeValStr);
				}
			}
		}
	}


	return true;
}

void UCWSaveSerializer::RestorePlayerState(
	UWorld* World, ACWGameModeBase* GM, const TSharedPtr<FJsonObject>& RootObj)
{
	const TSharedPtr<FJsonObject>* PayloadObj = nullptr;
	RootObj->TryGetObjectField(TEXT("Payload"), PayloadObj);

	// 2. 恢复玩家实体坐标与 SPECIAL 属性
	APlayerController* PC = World->GetFirstPlayerController();
	ACWCharacter* PlayerChar = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;

	if (PlayerChar)
	{
		bool bPlayerHandledFromPayload = false;
		if (PayloadObj && PayloadObj->IsValid())
		{
			const TSharedPtr<FJsonObject>* PlayerJson;
			if ((*PayloadObj)->TryGetObjectField(TEXT("Player"), PlayerJson) && PlayerJson->IsValid())
			{
				bPlayerHandledFromPayload = true;
				double PLocX = 0, PLocY = 0, PLocZ = 0;
				(*PlayerJson)->TryGetNumberField(TEXT("LocX"), PLocX);
				(*PlayerJson)->TryGetNumberField(TEXT("LocY"), PLocY);
				(*PlayerJson)->TryGetNumberField(TEXT("LocZ"), PLocZ);
				FVector Pos(PLocX, PLocY, PLocZ);

				double PPitch = 0, PYaw = 0, PRoll = 0;
				(*PlayerJson)->TryGetNumberField(TEXT("Pitch"), PPitch);
				(*PlayerJson)->TryGetNumberField(TEXT("Yaw"), PYaw);
				(*PlayerJson)->TryGetNumberField(TEXT("Roll"), PRoll);
				FRotator Rot(PPitch, PYaw, PRoll);
				PlayerChar->SetActorLocationAndRotation(Pos, Rot, false, nullptr, ETeleportType::ResetPhysics);

				if (PlayerChar->GetCharacterMovement())
				{
					int32 Mode = 1;
					if ((*PlayerJson)->TryGetNumberField(TEXT("MovementMode"), Mode))
					{
						PlayerChar->GetCharacterMovement()->SetMovementMode(static_cast<EMovementMode>(Mode));
					}
				}

				if (PlayerChar->SpecialStats)
				{
					(*PlayerJson)->TryGetNumberField(TEXT("Strength"), PlayerChar->SpecialStats->Strength);
					(*PlayerJson)->TryGetNumberField(TEXT("Perception"), PlayerChar->SpecialStats->Perception);
					(*PlayerJson)->TryGetNumberField(TEXT("Endurance"), PlayerChar->SpecialStats->Endurance);
					(*PlayerJson)->TryGetNumberField(TEXT("Charisma"), PlayerChar->SpecialStats->Charisma);
					(*PlayerJson)->TryGetNumberField(TEXT("Intelligence"), PlayerChar->SpecialStats->Intelligence);
					(*PlayerJson)->TryGetNumberField(TEXT("Agility"), PlayerChar->SpecialStats->Agility);
					(*PlayerJson)->TryGetNumberField(TEXT("Luck"), PlayerChar->SpecialStats->Luck);

					(*PlayerJson)->TryGetNumberField(TEXT("CharacterLevel"), PlayerChar->SpecialStats->CharacterLevel);
					(*PlayerJson)->TryGetNumberField(TEXT("CurrentXP"), PlayerChar->SpecialStats->CurrentXP);
					(*PlayerJson)->TryGetNumberField(TEXT("UnassignedSkillPoints"), PlayerChar->SpecialStats->UnassignedSkillPoints);
					(*PlayerJson)->TryGetNumberField(TEXT("UnassignedStatPoints"), PlayerChar->SpecialStats->UnassignedStatPoints);

					double PHPVal = 100.0, PAPVal = 100.0;
					if ((*PlayerJson)->TryGetNumberField(TEXT("CurrentHealth"), PHPVal))
					{
						PlayerChar->SpecialStats->CurrentHealth = static_cast<float>(PHPVal);
						if (GM && GM->WorldSimulation)
						{
							GM->WorldSimulation->SyncEntityHealth(FName(TEXT("Player")), PlayerChar->SpecialStats->CurrentHealth);
						}
						PlayerChar->SpecialStats->OnSpecialStatsChanged.Broadcast();
					}
					if ((*PlayerJson)->TryGetNumberField(TEXT("CurrentActionPoints"), PAPVal))
					{
						PlayerChar->SpecialStats->CurrentActionPoints = static_cast<float>(PAPVal);
					}

					const TSharedPtr<FJsonObject>* SkillUpObj;
					if ((*PlayerJson)->TryGetObjectField(TEXT("SkillLevelUpPoints"), SkillUpObj))
					{
						PlayerChar->SpecialStats->SkillLevelUpPoints.Empty();
						for (const auto& Pair : (*SkillUpObj)->Values)
						{
							PlayerChar->SpecialStats->SkillLevelUpPoints.Add(FName(*Pair.Key), static_cast<int32>(Pair.Value->AsNumber()));
						}
					}

					const TSharedPtr<FJsonObject>* SkillModObj;
					if ((*PlayerJson)->TryGetObjectField(TEXT("SkillModifiers"), SkillModObj))
					{
						PlayerChar->SpecialStats->SkillModifiers.Empty();
						for (const auto& Pair : (*SkillModObj)->Values)
						{
							PlayerChar->SpecialStats->SkillModifiers.Add(FName(*Pair.Key), static_cast<int32>(Pair.Value->AsNumber()));
						}
					}
				}
				if ((*PlayerJson)->HasField(TEXT("bIsStealthMode")))
				{
					PlayerChar->SetStealthMode((*PlayerJson)->GetBoolField(TEXT("bIsStealthMode")));
				}
			}
		}

		if (!bPlayerHandledFromPayload)
		{
			// 扁平回退：从 ActorDeltas 恢复
			const FCWActorDeltaRecord* PlayerDelta = GM->WorldState->GetActorDeltas().FindByPredicate([](const FCWActorDeltaRecord& R) {
				return R.ActorPersistentID == FName(TEXT("Player_Pawn"));
			});
			if (PlayerDelta && PlayerDelta->bPositionModified)
			{
				PlayerChar->SetActorLocationAndRotation(PlayerDelta->ModifiedLocation, PlayerDelta->ModifiedRotation, false, nullptr, ETeleportType::ResetPhysics);
			}
			if (PlayerChar->SpecialStats)
			{
				PlayerChar->SpecialStats->CurrentHealth = FMath::Max(PlayerChar->SpecialStats->CurrentHealth, 50.0f);
			}
		}

		// 若读档后玩家生命值大于 0，执行完整复活复位（清除阵亡态、恢复动画蓝图、碰撞与战斗组件）
		if (!PlayerChar->SpecialStats || !PlayerChar->SpecialStats->IsDead())
		{
			PlayerChar->ReviveFromLoad();
		}

		// 复位角色网格姿态与着色 (若处于潜行模式则保持半蹲偏移)
		if (PlayerChar->AvatarMesh)
		{
			if (!PlayerChar->IsInStealthMode())
			{
				PlayerChar->AvatarMesh->SetRelativeLocation(FVector::ZeroVector);
				PlayerChar->AvatarMesh->SetRelativeRotation(FRotator::ZeroRotator);
			}
			if (UMaterialInstanceDynamic* DynMat = Cast<UMaterialInstanceDynamic>(PlayerChar->AvatarMesh->GetMaterial(0)))
			{
				DynMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.2f, 0.5f, 0.85f));
			}
		}

		// 重新计算负重与移动约束
		if (PlayerChar->SpecialStats)
		{
			const FCWItemStackContainer* PlayerInv = GM->WorldState->FindContainer(FName(TEXT("Player_Inventory")));
			if (PlayerInv)
			{
				PlayerChar->SpecialStats->RecalculateCarryWeight(PlayerInv->Stacks);
			}
			else
			{
				PlayerChar->SpecialStats->RecalculateCarryWeight(TArray<FCWItemStack>());
			}
			PlayerChar->UpdateMovementConstraints();
		}
	}

}

void UCWSaveSerializer::RestoreNPCStates(
	UWorld* World, ACWGameModeBase* GM, const TSharedPtr<FJsonObject>& RootObj)
{
	const TSharedPtr<FJsonObject>* PayloadObj = nullptr;
	RootObj->TryGetObjectField(TEXT("Payload"), PayloadObj);

	// 3. 恢复所有 NPC 状态记录
	if (PayloadObj && PayloadObj->IsValid())
	{
		const TArray<TSharedPtr<FJsonValue>>* NPCArray;
		if ((*PayloadObj)->TryGetArrayField(TEXT("NPCs"), NPCArray))
		{
			for (const auto& Val : *NPCArray)
			{
				TSharedPtr<FJsonObject> NPCObj = Val->AsObject();
				if (!NPCObj.IsValid()) continue;

				FString InIDStr;
				if (!NPCObj->TryGetStringField(TEXT("NPCID"), InIDStr)) continue;
				FName InID(*InIDStr);

				for (TActorIterator<ACWNPCCharacter> NPCIt(World); NPCIt; ++NPCIt)
				{
					ACWNPCCharacter* NPC = *NPCIt;
					if (NPC && NPC->NPCID == InID)
					{
						double NLocX = 0, NLocY = 0, NLocZ = 0;
						NPCObj->TryGetNumberField(TEXT("LocX"), NLocX);
						NPCObj->TryGetNumberField(TEXT("LocY"), NLocY);
						NPCObj->TryGetNumberField(TEXT("LocZ"), NLocZ);
						FVector Pos(NLocX, NLocY, NLocZ);

						double NPitch = 0, NYaw = 0, NRoll = 0;
						NPCObj->TryGetNumberField(TEXT("Pitch"), NPitch);
						NPCObj->TryGetNumberField(TEXT("Yaw"), NYaw);
						NPCObj->TryGetNumberField(TEXT("Roll"), NRoll);
						FRotator Rot(NPitch, NYaw, NRoll);
						NPC->SetActorLocationAndRotation(Pos, Rot, false, nullptr, ETeleportType::ResetPhysics);

						bool bDead = false;
						NPCObj->TryGetBoolField(TEXT("bIsDead"), bDead);
						if (bDead && !NPC->IsDead())
						{
							NPC->Die();
						}
						else if (!bDead && NPC->IsDead())
						{
							// P1-1: 读档复活同步权威世界状态
							NPC->Revive();
						}

						if (NPCObj->HasField(TEXT("CurrentHealth")) && NPC->SpecialStats)
						{
							double NpcHP = 100.0;
							if (NPCObj->TryGetNumberField(TEXT("CurrentHealth"), NpcHP))
							{
								NPC->SpecialStats->CurrentHealth = static_cast<float>(NpcHP);
								if (!bDead && GM && GM->WorldSimulation)
								{
									GM->WorldSimulation->SyncEntityHealth(NPC->NPCID, NPC->SpecialStats->CurrentHealth);
								}
								NPC->SpecialStats->OnSpecialStatsChanged.Broadcast();
							}
						}

						if (NPC->SpecialStats)
						{
							FString SavedGuidStr;
							if (NPCObj->TryGetStringField(TEXT("NPCGuid"), SavedGuidStr))
							{
								FGuid ParsedGuid;
								if (FGuid::Parse(SavedGuidStr, ParsedGuid))
								{
									NPC->SpecialStats->NPCGuid = ParsedGuid;
								}
							}
						}

						if (!bDead)
						{
							NPC->bIsCombatActive = false;
							NPC->bIsNPCAttacking = false;
							NPC->NPCAttackTimer = 0.0f;
							if (ACWAIController* AI = NPC->GetCWAIController())
							{
								AI->StopMovement();
								AI->ClearFocus(EAIFocusPriority::Gameplay);
								AI->ThreatActor = nullptr;
								AI->SetAlertLevel(ECWAlertLevel::Normal);
							}
						}
						if (!bDead && NPCObj->HasField(TEXT("BehaviorPackage")))
						{
							int32 PkgVal = 0;
							if (NPCObj->TryGetNumberField(TEXT("BehaviorPackage"), PkgVal))
							{
								ECWNPCBehaviorPackage Pkg = static_cast<ECWNPCBehaviorPackage>(PkgVal);
								NPC->DispatchBehaviorPackage(Pkg);
							}
						}

						if (NPCObj->HasField(TEXT("CurrentDialogueNode")))
						{
							FString NodeStr;
							if (NPCObj->TryGetStringField(TEXT("CurrentDialogueNode"), NodeStr))
							{
								NPC->CurrentDialogueNode = FName(*NodeStr);
							}
						}

						if (NPCObj->HasField(TEXT("bHasYielded")))
						{
							NPC->bHasYielded = NPCObj->GetBoolField(TEXT("bHasYielded"));
						}

						if (NPCObj->HasField(TEXT("ColorR")))
						{
							FLinearColor Color(
								NPCObj->GetNumberField(TEXT("ColorR")),
								NPCObj->GetNumberField(TEXT("ColorG")),
								NPCObj->GetNumberField(TEXT("ColorB"))
							);
							NPC->SetAvatarColor(Color);
						}
						break;
					}
				}
			}
		}
	}
	else
	{
		for (TActorIterator<ACWNPCCharacter> NPCIt(World); NPCIt; ++NPCIt)
		{
			ACWNPCCharacter* NPC = *NPCIt;
			if (NPC)
			{
				bool bDead = GM->WorldState->IsEntityDead(NPC->NPCID);
				if (bDead && !NPC->IsDead()) NPC->Die();
				else if (!bDead && NPC->IsDead()) NPC->Revive();
			}
		}
	}

}

void UCWSaveSerializer::RestoreWorldItemsState(
	UWorld* World, ACWGameModeBase* GM, const TSharedPtr<FJsonObject>& RootObj)
{
	const TSharedPtr<FJsonObject>* PayloadObj = nullptr;
	RootObj->TryGetObjectField(TEXT("Payload"), PayloadObj);

	// 4. 恢复地面物品可见性与休眠
	TArray<FCWItemStack> GroundStacks;
	if (const FCWItemStackContainer* GroundCont = GM->WorldState->FindContainer(FName(TEXT("Ground"))))
	{
		GroundStacks = GroundCont->Stacks;
	}

	TMap<FName, TArray<TSharedPtr<FJsonObject>>> SavedWorldItemsByID;
	if (PayloadObj && PayloadObj->IsValid())
	{
		const TArray<TSharedPtr<FJsonValue>>* WorldItemsArr = nullptr;
		if ((*PayloadObj)->TryGetArrayField(TEXT("WorldItems"), WorldItemsArr) && WorldItemsArr)
		{
			for (const TSharedPtr<FJsonValue>& Val : *WorldItemsArr)
			{
				TSharedPtr<FJsonObject> ItemObj = Val.IsValid() ? Val->AsObject() : nullptr;
				FString IdStr;
				if (ItemObj.IsValid() && ItemObj->TryGetStringField(TEXT("ItemUniqueID"), IdStr) && !IdStr.IsEmpty())
				{
					SavedWorldItemsByID.FindOrAdd(FName(*IdStr)).Add(ItemObj);
				}
			}
		}
	}

	for (TActorIterator<ACWItemActor> It(World); It; ++It)
	{
		ACWItemActor* ItemActor = *It;
		if (ItemActor)
		{
			bool bStillOnGround = GroundStacks.ContainsByPredicate([ItemActor](const FCWItemStack& S) {
				return S.ItemID == ItemActor->ItemUniqueId && S.Count > 0;
			});
			bool bMatchedSavedActor = false;
			if (TArray<TSharedPtr<FJsonObject>>* SavedBucket = SavedWorldItemsByID.Find(ItemActor->ItemUniqueId); SavedBucket && SavedBucket->Num() > 0)
			{
				bMatchedSavedActor = true;
				const TSharedPtr<FJsonObject> ItemObj = (*SavedBucket)[0];
				SavedBucket->RemoveAt(0);
				double LocX = ItemActor->GetActorLocation().X;
				double LocY = ItemActor->GetActorLocation().Y;
				double LocZ = ItemActor->GetActorLocation().Z;
				ItemObj->TryGetNumberField(TEXT("LocX"), LocX);
				ItemObj->TryGetNumberField(TEXT("LocY"), LocY);
				ItemObj->TryGetNumberField(TEXT("LocZ"), LocZ);
				double Pitch = ItemActor->GetActorRotation().Pitch;
				double Yaw = ItemActor->GetActorRotation().Yaw;
				double Roll = ItemActor->GetActorRotation().Roll;
				ItemObj->TryGetNumberField(TEXT("Pitch"), Pitch);
				ItemObj->TryGetNumberField(TEXT("Yaw"), Yaw);
				ItemObj->TryGetNumberField(TEXT("Roll"), Roll);
				ItemActor->SetActorLocationAndRotation(
					FVector(LocX, LocY, LocZ), FRotator(Pitch, Yaw, Roll), false, nullptr, ETeleportType::ResetPhysics);
				if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
				{
					Spatial->UpdateItemLocation(ItemActor);
				}
				int32 SavedCount = ItemActor->Count;
				if (ItemObj->TryGetNumberField(TEXT("Count"), SavedCount)) { ItemActor->Count = SavedCount; }
				bool bStolen = ItemActor->bIsStolen;
				if (ItemObj->TryGetBoolField(TEXT("bIsStolen"), bStolen)) { ItemActor->bIsStolen = bStolen; }
				FString OwnerStr;
				if (ItemObj->TryGetStringField(TEXT("OriginalOwnerID"), OwnerStr)) { ItemActor->OriginalOwnerID = FName(*OwnerStr); }
				bool bAsleep = ItemActor->bIsAsleep;
				if (ItemObj->TryGetBoolField(TEXT("bIsAsleep"), bAsleep)) { ItemActor->bIsAsleep = bAsleep; }
				bool bSavedHidden = !bStillOnGround;
				if (ItemObj->TryGetBoolField(TEXT("bHiddenInGame"), bSavedHidden))
				{
					bStillOnGround = bStillOnGround && !bSavedHidden;
				}
			}
			if (!bStillOnGround && !bMatchedSavedActor && ItemActor->ActorHasTag(FName(TEXT("CWRuntimeDropped"))))
			{
				if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
				{
					Spatial->UnregisterItem(ItemActor);
				}
				ItemActor->Destroy();
				continue;
			}
			ItemActor->SetActorHiddenInGame(!bStillOnGround);
			ItemActor->SetActorEnableCollision(bStillOnGround);
		}
	}

}

void UCWSaveSerializer::RestoreBarricadesAndInteractables(
	UWorld* World, ACWGameModeBase* GM, const TSharedPtr<FJsonObject>& RootObj)
{
	const TSharedPtr<FJsonObject>* PayloadObj = nullptr;
	RootObj->TryGetObjectField(TEXT("Payload"), PayloadObj);

	// 5. 恢复关卡交互路障状态（支持多路障映射与旧版单路障字段回退）
	if (PayloadObj && PayloadObj->IsValid())
	{
		const TSharedPtr<FJsonObject>* PropsObj;
		if ((*PayloadObj)->TryGetObjectField(TEXT("WorldProps"), PropsObj) && PropsObj->IsValid())
		{
			const TSharedPtr<FJsonObject>* BarriersObj = nullptr;
			const bool bHasBarrierMap = (*PropsObj)->TryGetObjectField(TEXT("SceneBarriers"), BarriersObj) && BarriersObj && (*BarriersObj).IsValid();
			const bool bHasLegacyBarrier = (*PropsObj)->HasField(TEXT("SceneBarrier_Retracted"));
			const bool bLegacyRetracted = bHasLegacyBarrier ? (*PropsObj)->GetBoolField(TEXT("SceneBarrier_Retracted")) : false;
			if (bHasBarrierMap || bHasLegacyBarrier)
			{
				for (TActorIterator<AActor> ActIt(World); ActIt; ++ActIt)
				{
					if (ActIt->ActorHasTag(FName(TEXT("SceneBarrier"))) || ActIt->ActorHasTag(FName(TEXT("RetractableBarrier"))))
					{
						bool bRetracted = bLegacyRetracted;
						if (bHasBarrierMap)
						{
							(*BarriersObj)->TryGetBoolField(ActIt->GetName(), bRetracted);
						}
						ActIt->SetActorHiddenInGame(bRetracted);
						ActIt->SetActorEnableCollision(!bRetracted);
					}
				}
			}
		}
	}

	// 5b. 恢复关卡内所有可交互实体状态（门禁/宝箱/尸体/告示板等）
	if (PayloadObj && PayloadObj->IsValid())
	{
		const TArray<TSharedPtr<FJsonValue>>* InteractableArray = nullptr;
		if ((*PayloadObj)->TryGetArrayField(TEXT("Interactables"), InteractableArray) && InteractableArray)
		{
			TMap<FName, TSharedPtr<FJsonObject>> SavedInteractables;
			for (const TSharedPtr<FJsonValue>& Val : *InteractableArray)
			{
				TSharedPtr<FJsonObject> IntObj = Val.IsValid() ? Val->AsObject() : nullptr;
				FString IntIDStr;
				if (IntObj.IsValid() && IntObj->TryGetStringField(TEXT("InteractableID"), IntIDStr) && !IntIDStr.IsEmpty())
				{
					SavedInteractables.Add(FName(*IntIDStr), IntObj);
				}
			}

			for (TActorIterator<ACWInteractableActor> IntIt(World); IntIt; ++IntIt)
			{
				ACWInteractableActor* Interactable = *IntIt;
				if (!Interactable)
				{
					continue;
				}
				if (const TSharedPtr<FJsonObject>* FoundObj = SavedInteractables.Find(Interactable->InteractableID); FoundObj && FoundObj->IsValid())
				{
					bool bSavedActive = Interactable->bIsActive;
					bool bSavedOpened = Interactable->bIsOpened;
					bool bSavedLocked = Interactable->bIsLocked;
					bool bSavedInvestigated = Interactable->bHasBeenInvestigated;
					(*FoundObj)->TryGetBoolField(TEXT("bIsActive"), bSavedActive);
					(*FoundObj)->TryGetBoolField(TEXT("bIsOpened"), bSavedOpened);
					(*FoundObj)->TryGetBoolField(TEXT("bIsLocked"), bSavedLocked);
					(*FoundObj)->TryGetBoolField(TEXT("bHasBeenInvestigated"), bSavedInvestigated);
					Interactable->ApplySavedState(bSavedActive, bSavedOpened, bSavedLocked, bSavedInvestigated);
					bool bHidden = false;
					if ((*FoundObj)->TryGetBoolField(TEXT("bHiddenInGame"), bHidden))
					{
						Interactable->SetActorHiddenInGame(bHidden);
						Interactable->SetActorEnableCollision(!bHidden);
					}
				}
				if (Interactable->IsContainerLikeType())
				{
					Interactable->SyncOpenedStateFromContainer(GM->WorldState);
				}
			}
		}
	}

}

bool UCWSaveSerializer::LoadGame(UCWSaveManager* Manager, const FString& SlotName)
{
	if (!Manager) { return false; }

	UWorld* World = Manager->CachedWorld.IsValid() ? Manager->CachedWorld.Get() : (Manager->GetWorld() ? Manager->GetWorld() : nullptr);
	if (!World)
	{
		UE_LOG(LogCW, Warning, TEXT("[SaveManager] 读取失败：World 为空"));
		return false;
	}

	ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
	if (!GM || !GM->WorldSimulation || !GM->WorldState)
	{
		UE_LOG(LogCW, Warning, TEXT("[SaveManager] 读取失败：WorldSimulation 或 WorldState 尚未就绪"));
		return false;
	}

	TSharedPtr<FJsonObject> RootObj;
	FString JsonContent;
	if (!LoadAndValidateSaveRootJson(Manager, World, SlotName, RootObj, JsonContent))
	{
		return false;
	}

	// 校验通过后再取消全部在途异步 LLM 请求并复位模态，防止旧档回调污染新世界状态
	if (GM->SemanticProvider)
	{
		GM->SemanticProvider->CancelAllRequests();
	}
	if (UCWNPCStrategyService* StrategySvc = World->GetSubsystem<UCWNPCStrategyService>())
	{
		StrategySvc->CancelAllInFlightForLoad();
	}
	APlayerController* PC = World->GetFirstPlayerController();
	if (PC)
	{
		if (ACWHUD* PreHUD = Cast<ACWHUD>(PC->GetHUD()); PreHUD && PreHUD->IsAnyModalOpen())
		{
			PreHUD->CloseAllModalStates();
			PC->bShowMouseCursor = false;
			FInputModeGameOnly GameOnlyMode;
			PC->SetInputMode(GameOnlyMode);
			UGameplayStatics::SetGamePaused(World, false);
		}
	}

	const FString TargetFilePath = Manager->GetSaveFilePath(SlotName);
	if (!RestoreWorldSimulationState(World, GM, RootObj, JsonContent, TargetFilePath))
	{
		return false;
	}
	RestorePlayerState(World, GM, RootObj);
	RestoreNPCStates(World, GM, RootObj);
	RestoreWorldItemsState(World, GM, RootObj);
	RestoreBarricadesAndInteractables(World, GM, RootObj);

	// 6. 恢复累计游玩时间
	const TSharedPtr<FJsonObject>* HeaderObj = nullptr;
	FString DisplayName = SlotName;
	if (RootObj->TryGetObjectField(TEXT("Header"), HeaderObj) && HeaderObj && (*HeaderObj).IsValid())
	{
		Manager->AccumulatedPlayTime = static_cast<float>((*HeaderObj)->GetNumberField(TEXT("PlayTimeSeconds")));
		DisplayName = (*HeaderObj)->GetStringField(TEXT("DisplayName"));
	}

	UE_LOG(LogCW, Display, TEXT("[SaveManager] 游戏进度成功读取恢复: %s (标题: %s)"), *TargetFilePath, *DisplayName);

	if (ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
	{
		FString ToastMsg = FString::Printf(TEXT("【系统读取】进度加载成功：%s"), *DisplayName);
		AIHUD->ShowNotification(ToastMsg, FLinearColor(1.0f, 0.85f, 0.25f));
	}

	return true;
}


