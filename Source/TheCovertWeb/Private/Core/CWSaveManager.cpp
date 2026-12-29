// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/CWSaveManager.h"
#include "Core/CWSaveSerializer.h"
#include "Core/CWGameModeBase.h"
#include "Character/CWCharacter.h"
#include "Character/CWNPCCharacter.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Inventory/CWItemActor.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWContentRegistrySubsystem.h"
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
#include "Core/CWLog.h"

UCWSaveManager::UCWSaveManager()
{
	AccumulatedPlayTime = 0.0f;
	AutoSaveIndex = 1;
	NextManualSlotIndex = 1;
}

UCWSaveManager* UCWSaveManager::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject)
	{
		return nullptr;
	}

	UWorld* World = WorldContextObject->GetWorld();
	if (!World)
	{
		return nullptr;
	}

	if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
	{
		if (GM->SaveManager)
		{
			return GM->SaveManager;
		}
	}

	// 针对无 GameMode 的独立单元测试或极早期调用的单例降级兜底（以 AddToRoot 防 GC 提前回收丢失累计时长与轮转索引）
	static TWeakObjectPtr<UCWSaveManager> FallbackManager;
	if (!FallbackManager.IsValid() || FallbackManager->CachedWorld != World)
	{
		if (UCWSaveManager* OldFallback = FallbackManager.Get())
		{
			OldFallback->RemoveFromRoot();
		}
		UCWSaveManager* NewManager = NewObject<UCWSaveManager>(GetTransientPackage());
		NewManager->AddToRoot();
		NewManager->Initialize(World);
		FallbackManager = NewManager;
	}
	return FallbackManager.Get();
}

void UCWSaveManager::Initialize(UWorld* InWorld)
{
	CachedWorld = InWorld;
	AccumulatedPlayTime = 0.0f;
	IFileManager::Get().MakeDirectory(*GetSaveDirectory(), true);
}

void UCWSaveManager::TickPlayTime(float DeltaSeconds)
{
	if (DeltaSeconds > 0.0f)
	{
		AccumulatedPlayTime += DeltaSeconds;
	}
}

FString UCWSaveManager::GetSaveDirectory() const
{
	return FPaths::ProjectSavedDir() / TEXT("SaveGames");
}

FString UCWSaveManager::GetSaveFilePath(const FString& SlotName) const
{
	FString CleanSlot = FPaths::GetCleanFilename(SlotName);
	if (CleanSlot.EndsWith(TEXT(".json")))
	{
		CleanSlot = FPaths::GetBaseFilename(CleanSlot);
	}
	CleanSlot.ReplaceInline(TEXT(".."), TEXT(""));
	CleanSlot.ReplaceInline(TEXT(":"), TEXT(""));
	CleanSlot.TrimStartAndEndInline();
	if (CleanSlot.IsEmpty())
	{
		CleanSlot = TEXT("InvalidSlot");
	}
	return GetSaveDirectory() / (CleanSlot + TEXT(".json"));
}

FString UCWSaveManager::FormatPlayTime(float TotalSeconds)
{
	int32 TotalSec = FMath::Max(0, FMath::FloorToInt(TotalSeconds));
	int32 Hours = TotalSec / 3600;
	int32 Minutes = (TotalSec % 3600) / 60;
	int32 Seconds = TotalSec % 60;
	return FString::Printf(TEXT("%02d:%02d:%02d"), Hours, Minutes, Seconds);
}

FString UCWSaveManager::FormatTimestamp(int64 UnixTimestamp)
{
	FDateTime DateTime = FDateTime::FromUnixTimestamp(UnixTimestamp);
	return DateTime.ToString(TEXT("%Y-%m-%d %H:%M:%S"));
}

uint32 UCWSaveManager::ComputePayloadChecksum(const FString& PayloadJson)
{
	return FCrc::StrCrc32(*PayloadJson);
}

FString UCWSaveManager::ResolveLocationName(const FVector& Location) const
{
	// [P0-2] 地标表来自内容包 SaveLandmarks（场景资产唯一来源），此处不再硬编码任何地名。
	FString BestName;
	float BestDistSq = MAX_FLT;

	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this))
	{
		for (const FCWContentSavePOI& POI : Registry->GetSaveLandmarks())
		{
			const float DistSq = static_cast<float>(FVector::DistSquared2D(Location, POI.Center));
			if (DistSq < FMath::Square(POI.Radius) && DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				BestName = POI.DisplayName;
			}
		}
	}

	// 未配置内容包或玩家在所有 POI 之外：回落到包级默认地名（locale 中性兜底）
	if (!BestName.IsEmpty())
	{
		return BestName;
	}
	return UCWContentRegistrySubsystem::ResolveMetadataString(
		this, FName(TEXT("Save.LocationName.Default")), TEXT("TownArea"));
}

bool UCWSaveManager::ReadSaveHeader(const FString& FilePath, FCWSaveSlotMetadata& OutMeta)
{
	if (!FPaths::FileExists(FilePath))
	{
		return false;
	}

	FString JsonContent;
	if (!FFileHelper::LoadFileToString(JsonContent, *FilePath) || JsonContent.IsEmpty())
	{
		OutMeta.SlotName = FPaths::GetBaseFilename(FilePath);
		OutMeta.DisplayName = OutMeta.SlotName;
		OutMeta.bIsCorrupted = true;
		return false;
	}

	TSharedPtr<FJsonObject> RootObject;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonContent);
	if (!FJsonSerializer::Deserialize(Reader, RootObject) || !RootObject.IsValid())
	{
		OutMeta.SlotName = FPaths::GetBaseFilename(FilePath);
		OutMeta.DisplayName = OutMeta.SlotName;
		OutMeta.bIsCorrupted = true;
		return false;
	}

	OutMeta.FileSizeBytes = IFileManager::Get().FileSize(*FilePath);
	OutMeta.SlotName = FPaths::GetBaseFilename(FilePath);

	// 情况 A: 现代老滚式结构化 Header 头部解析
	const TSharedPtr<FJsonObject>* HeaderObj;
	if (RootObject->TryGetObjectField(TEXT("Header"), HeaderObj) && HeaderObj && (*HeaderObj).IsValid())
	{
		int32 SaveVer = 2;
		(*HeaderObj)->TryGetNumberField(TEXT("SaveVersion"), SaveVer);
		OutMeta.SaveVersion = SaveVer;

		(*HeaderObj)->TryGetStringField(TEXT("SlotName"), OutMeta.SlotName);
		FString TypeStr;
		(*HeaderObj)->TryGetStringField(TEXT("SaveType"), TypeStr);
		if (TypeStr == TEXT("Quick")) OutMeta.SaveType = ECWSaveSlotType::Quick;
		else if (TypeStr == TEXT("Auto")) OutMeta.SaveType = ECWSaveSlotType::Auto;
		else OutMeta.SaveType = ECWSaveSlotType::Manual;

		(*HeaderObj)->TryGetStringField(TEXT("DisplayName"), OutMeta.DisplayName);
		double RealTime = 0.0;
		(*HeaderObj)->TryGetNumberField(TEXT("RealTimestamp"), RealTime);
		OutMeta.RealTimestamp = static_cast<int64>(RealTime);
		(*HeaderObj)->TryGetStringField(TEXT("DateFormatted"), OutMeta.DateFormatted);

		double PlayTimeSec = 0.0;
		(*HeaderObj)->TryGetNumberField(TEXT("PlayTimeSeconds"), PlayTimeSec);
		OutMeta.PlayTimeSeconds = static_cast<float>(PlayTimeSec);
		(*HeaderObj)->TryGetStringField(TEXT("PlayTimeFormatted"), OutMeta.PlayTimeFormatted);

		(*HeaderObj)->TryGetStringField(TEXT("CharacterName"), OutMeta.CharacterName);
		int32 CharLevel = 1;
		(*HeaderObj)->TryGetNumberField(TEXT("CharacterLevel"), CharLevel);
		OutMeta.CharacterLevel = CharLevel;

		double HealthNum = 100.0, MaxHealthNum = 100.0;
		(*HeaderObj)->TryGetNumberField(TEXT("Health"), HealthNum);
		(*HeaderObj)->TryGetNumberField(TEXT("MaxHealth"), MaxHealthNum);
		OutMeta.Health = static_cast<float>(HealthNum);
		OutMeta.MaxHealth = static_cast<float>(MaxHealthNum);

		(*HeaderObj)->TryGetStringField(TEXT("LocationName"), OutMeta.LocationName);
		(*HeaderObj)->TryGetStringField(TEXT("ActiveQuestSummary"), OutMeta.ActiveQuestSummary);
		(*HeaderObj)->TryGetStringField(TEXT("MapName"), OutMeta.MapName);
		(*HeaderObj)->TryGetStringField(TEXT("PackID"), OutMeta.PackID);

		double StoredChecksumVal = 0.0;
		const TSharedPtr<FJsonObject>* PayloadObj = nullptr;
		const bool bHasChecksum = (*HeaderObj)->TryGetNumberField(TEXT("Checksum"), StoredChecksumVal);
		const bool bHasPayload = RootObject->TryGetObjectField(TEXT("Payload"), PayloadObj) && PayloadObj && (*PayloadObj).IsValid();
		if (!bHasChecksum || !bHasPayload)
		{
			OutMeta.bIsCorrupted = true;
			UE_LOG(LogCW, Warning, TEXT("[SaveManager] 存档缺少 Checksum 或 Payload 字段: %s"), *FilePath);
			return false;
		}
		FString SerializedPayload;
		TSharedRef<TJsonWriter<>> PayloadWriter = TJsonWriterFactory<>::Create(&SerializedPayload);
		FJsonSerializer::Serialize((*PayloadObj).ToSharedRef(), PayloadWriter);
		const uint32 ExpectedChecksum = ComputePayloadChecksum(SerializedPayload);
		if (ExpectedChecksum != static_cast<uint32>(StoredChecksumVal))
		{
			// Primary corrupt: still surface the slot if its .bak copy passes validation so LoadGame can recover it.
			const FString BakPath = FilePath + TEXT(".bak");
			if (!FilePath.EndsWith(TEXT(".bak")) && FPaths::FileExists(BakPath))
			{
				FCWSaveSlotMetadata BakMeta;
				if (ReadSaveHeader(BakPath, BakMeta))
				{
					OutMeta = BakMeta;
					OutMeta.SlotName = FPaths::GetBaseFilename(FilePath);
					OutMeta.bIsCorrupted = false;
					UE_LOG(LogCW, Warning, TEXT("[SaveManager] 主存档校验失败，已由有效 .bak 备份预检接管: %s"), *FilePath);
					return true;
				}
			}
			OutMeta.bIsCorrupted = true;
			UE_LOG(LogCW, Warning, TEXT("[SaveManager] 存档校验和不匹配 (Stored=%u Computed=%u): %s"),
				static_cast<uint32>(StoredChecksumVal), ExpectedChecksum, *FilePath);
			return false;
		}
		OutMeta.bIsCorrupted = false;
		return true;
	}

	// 情况 B: 缺少 Header/Checksum/Payload 的旧扁平文件或外部/基准残留文件；
	// LoadGame 已强制拒绝无头/无校验和存档，此处保持契约一致。
	OutMeta.SaveVersion = 1;
	OutMeta.DisplayName = OutMeta.SlotName;
	OutMeta.bIsCorrupted = true;
	UE_LOG(LogCW, Warning, TEXT("[SaveManager] 跳过缺少 Header/Checksum/Payload 的损坏或非标准存档: %s"), *FilePath);
	return false;
}

bool UCWSaveManager::IsSlotCompatibleWithCurrentWorld(const FCWSaveSlotMetadata& Meta) const
{
	if (Meta.bIsCorrupted)
	{
		return false;
	}
	if (!Meta.PackID.IsEmpty())
	{
		if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this))
		{
			const FName ActivePack = Registry->GetActivePackID();
			if (!ActivePack.IsNone() && !Meta.PackID.Equals(ActivePack.ToString(), ESearchCase::IgnoreCase))
			{
				return false;
			}
		}
	}
	return true;
}

void UCWSaveManager::EnumerateSaveSlots(TArray<FCWSaveSlotMetadata>& OutSlots, bool bSortByTimestamp)
{
	OutSlots.Empty();
	FString SaveDir = GetSaveDirectory();

	TArray<FString> FoundFiles;
	IFileManager::Get().FindFiles(FoundFiles, *SaveDir, TEXT("*.json"));

	for (const FString& FileName : FoundFiles)
	{
		// 忽略临时文件与备份文件
		if (FileName.Contains(TEXT(".tmp")) || FileName.Contains(TEXT(".bak")))
		{
			continue;
		}

		FString FullPath = SaveDir / FileName;
		FCWSaveSlotMetadata Meta;
		if (ReadSaveHeader(FullPath, Meta))
		{
			OutSlots.Add(Meta);
		}
	}

	// 按真实时间戳降序排序（最新存档居首）
	if (bSortByTimestamp)
	{
		OutSlots.Sort([](const FCWSaveSlotMetadata& A, const FCWSaveSlotMetadata& B) {
			return A.RealTimestamp > B.RealTimestamp;
		});
	}

	CachedMetadataList = OutSlots;
}

FString UCWSaveManager::GenerateNewManualSlotName()
{
	TArray<FCWSaveSlotMetadata> Slots;
	EnumerateSaveSlots(Slots, false);

	int32 MaxIdx = 0;
	for (const FCWSaveSlotMetadata& Slot : Slots)
	{
		if (Slot.SaveType == ECWSaveSlotType::Manual && Slot.SlotName.StartsWith(TEXT("Save_")))
		{
			FString NumStr = Slot.SlotName.RightChop(5);
			int32 Val = FCString::Atoi(*NumStr);
			if (Val > MaxIdx)
			{
				MaxIdx = Val;
			}
		}
	}
	return FString::Printf(TEXT("Save_%03d"), MaxIdx + 1);
}


bool UCWSaveManager::DeleteSaveSlot(const FString& SlotName)
{
	FString TargetFilePath = GetSaveFilePath(SlotName);
	FString BakFilePath = TargetFilePath + TEXT(".bak");
	FString TempFilePath = TargetFilePath + TEXT(".tmp");

	bool bDeleted = false;
	if (FPaths::FileExists(TargetFilePath))
	{
		bDeleted = IFileManager::Get().Delete(*TargetFilePath);
	}
	if (FPaths::FileExists(BakFilePath))
	{
		IFileManager::Get().Delete(*BakFilePath);
	}
	if (FPaths::FileExists(TempFilePath))
	{
		IFileManager::Get().Delete(*TempFilePath);
	}

	UE_LOG(LogCW, Display, TEXT("[SaveManager] 删除存档槽位 %s (结果: %d)"), *SlotName, bDeleted);
	return bDeleted;
}

bool UCWSaveManager::QuickSave()
{
	return SaveGame(TEXT("QuickSave"), ECWSaveSlotType::Quick, TEXT("快速存档 (QuickSave)"));
}

bool UCWSaveManager::QuickLoad()
{
	TArray<FCWSaveSlotMetadata> Slots;
	EnumerateSaveSlots(Slots, true);

	TSet<FString> AttemptedSlots;
	for (const FCWSaveSlotMetadata& Slot : Slots)
	{
		if (Slot.bIsCorrupted || !IsSlotCompatibleWithCurrentWorld(Slot))
		{
			continue;
		}
		AttemptedSlots.Add(Slot.SlotName);
		if (LoadGame(Slot.SlotName))
		{
			return true;
		}
		UE_LOG(LogCW, Warning, TEXT("[SaveManager] QuickLoad 跳过不可用槽位: %s，继续尝试次新存档"), *Slot.SlotName);
	}

	if (!AttemptedSlots.Contains(TEXT("QuickSave")))
	{
		const FString QuickPath = GetSaveFilePath(TEXT("QuickSave"));
		if (FPaths::FileExists(QuickPath) || FPaths::FileExists(QuickPath + TEXT(".bak")))
		{
			if (LoadGame(TEXT("QuickSave")))
			{
				return true;
			}
		}
	}

	UE_LOG(LogCW, Warning, TEXT("[SaveManager] QuickLoad 失败：未检索到任何有效可用存档"));
	if (UWorld* World = CachedWorld.Get())
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
			{
				HUD->ShowNotification(TEXT("【系统读取】未找到可用的有效存档，可在暂停/阵亡界面重新开始本关。"),
					FLinearColor(1.0f, 0.40f, 0.25f), 4.5f);
			}
		}
	}
	return false;
}

bool UCWSaveManager::TriggerAutoSave(const FString& ContextReason)
{
	FString SlotName = FString::Printf(TEXT("AutoSave_%02d"), AutoSaveIndex);
	FString ReasonText = ContextReason.IsEmpty() ? TEXT("探索推进") : ContextReason;
	FString DisplayName = FString::Printf(TEXT("自动存档 %d · %s"), AutoSaveIndex, *ReasonText);

	bool bSuccess = SaveGame(SlotName, ECWSaveSlotType::Auto, DisplayName);
	if (bSuccess)
	{
		// 3 槽位 FIFO 自动轮转 (1 -> 2 -> 3 -> 1)
		AutoSaveIndex = (AutoSaveIndex % 3) + 1;
	}
	return bSuccess;
}

bool UCWSaveManager::SaveGame(const FString& SlotName, ECWSaveSlotType SaveType, const FString& CustomDisplayName)
{
	return UCWSaveSerializer::SaveGame(this, SlotName, SaveType, CustomDisplayName);
}
bool UCWSaveManager::LoadGame(const FString& SlotName)
{
	return UCWSaveSerializer::LoadGame(this, SlotName);
}
