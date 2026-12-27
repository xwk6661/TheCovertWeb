// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Core/CWTypes.h"
#include "CWSemanticProvider.generated.h"

class UCWLLMTransportClient;
struct FCWCognitiveSnapshot;

UINTERFACE(BlueprintType)
class THECOVERTWEB_API UCWSemanticProvider : public UInterface
{
	GENERATED_BODY()
};

/**
 * @class ICWSemanticProvider
 * @brief 异步大模型调用传输抽象接口（负责生命周期取消管理，由 UCWHttpSemanticProvider 实现）
 */
class THECOVERTWEB_API ICWSemanticProvider
{
	GENERATED_BODY()

public:
	/** @brief 取消指定异步请求（超时或中止撤回） */
	virtual void CancelRequest(const FGuid& RequestId) = 0;

	/** @brief 取消所有进行中的异步请求 */
	virtual void CancelAllRequests() = 0;

	// [P1-4] 从 UCWHttpSemanticProvider 提升为接口方法：
	// 消费方（NPCStrategy / MicroTreeEngine / Benchmark）仅依赖接口，GameMode 不再编译耦合 HTTP 实现。
	// 传输客户端本身是稳定的底层设施，故仍以具体类型返回，不再多抽一层。
	virtual UCWLLMTransportClient* GetOrCreateTransportClient() = 0;
	virtual bool HasConfiguredApiKey() const = 0;

	/** @brief 异步 NPC 认知规划请求（仅输出 JSON 提案，绝不暴露 WorldTruth） */
	virtual FGuid RequestCognitivePlanAsync(
		const FCWCognitiveSnapshot& Snapshot,
		float TimeoutSecOverride,
		TFunction<void(const FGuid& /*ReqId*/, bool /*bHttpOk*/, int32 /*ElapsedMs*/, const FString& /*RawJson*/)> Callback) = 0;
};
