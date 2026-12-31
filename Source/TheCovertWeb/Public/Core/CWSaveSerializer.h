// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Core/CWSaveManager.h"
#include "CWSaveSerializer.generated.h"

class ACWGameModeBase;
class FJsonObject;
class UWorld;

/** @brief 存档全状态 JSON 序列化与容灾恢复工具库 */
UCLASS()
class THECOVERTWEB_API UCWSaveSerializer : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	static bool SaveGame(UCWSaveManager* Manager, const FString& SlotName, ECWSaveSlotType SaveType, const FString& CustomDisplayName);
	static bool LoadGame(UCWSaveManager* Manager, const FString& SlotName);

private:
	static bool LoadAndValidateSaveRootJson(UCWSaveManager* Manager, UWorld* World, const FString& SlotName, TSharedPtr<FJsonObject>& OutRootObj, FString& OutJsonContent);
	static bool RestoreWorldSimulationState(UWorld* World, ACWGameModeBase* GM, const TSharedPtr<FJsonObject>& RootObj, const FString& JsonContent, const FString& TargetFilePath);
	static void RestorePlayerState(UWorld* World, ACWGameModeBase* GM, const TSharedPtr<FJsonObject>& RootObj);
	static void RestoreNPCStates(UWorld* World, ACWGameModeBase* GM, const TSharedPtr<FJsonObject>& RootObj);
	static void RestoreWorldItemsState(UWorld* World, ACWGameModeBase* GM, const TSharedPtr<FJsonObject>& RootObj);
	static void RestoreBarricadesAndInteractables(UWorld* World, ACWGameModeBase* GM, const TSharedPtr<FJsonObject>& RootObj);
};
