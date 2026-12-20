// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Interfaces/IHttpRequest.h"
#include "CWLLMTransportClient.generated.h"

/**
 * @class UCWLLMTransportClient
 * @brief 通用 OpenAI 兼容异步 HTTP/JSON 传输客户端
 *
 * 职责严格限于传输层：连接配置加载、Bearer 鉴权、超时取消、Thinking 开关、
 * In-Flight 句柄管理与原始响应/错误回调；不含任何叙事 Prompt 或游戏玩法逻辑。
 */
UCLASS(BlueprintType)
class THECOVERTWEB_API UCWLLMTransportClient : public UObject
{
	GENERATED_BODY()

public:
	UCWLLMTransportClient();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LLM|Transport")
	FString ApiEndpoint = TEXT("https://api.openai.com/v1/chat/completions");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LLM|Transport")
	FString ModelName = TEXT("gpt-4o-mini");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LLM|Transport")
	float DefaultTimeoutSeconds = 10.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LLM|Transport")
	int32 DefaultMaxTokens = 1536;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LLM|Transport")
	float DefaultTemperature = 0.2f;

	/** @brief 仅针对支持 chat_template_kwargs.enable_thinking 的后端（如 vLLM/Qwen3/SGLang）启用；标准 OpenAI 兼容接口保持 false */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LLM|Transport")
	bool bDisableThinking = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LLM|Transport")
	FString ApiKeyOverride;

	/** @brief 按需加载 Config/aiworld_llm.json 与环境变量覆盖（仅加载一次） */
	void EnsureConfigLoaded(bool bForceReload = false);

	/** @brief 是否配置了可用的 API Key */
	UFUNCTION(BlueprintPure, Category = "LLM|Transport")
	bool HasConfiguredApiKey() const;

	/** @brief 选择有效 API Key：项目专用环境变量 > 项目配置 > 通用 OPENAI_API_KEY */
	static FString SelectEffectiveApiKey(
		const FString& ProjectEnvKey,
		const FString& ConfiguredKey,
		const FString& OpenAiEnvKey);

	/** @brief 当前未决传输请求数量 */
	UFUNCTION(BlueprintPure, Category = "LLM|Transport")
	int32 GetActiveRequestCount() const { return ActiveRequests.Num(); }

	/** @brief 取消指定请求 */
	void CancelRequest(const FGuid& RequestId);

	/** @brief 取消所有进行中的传输请求 */
	void CancelAllRequests();

	virtual void BeginDestroy() override;

	/**
	 * @brief 异步发起 Chat Completions HTTP POST 请求
	 * @param Callback (RequestId, bOk, HttpCode, ElapsedMs, ContentOrError)
	 */
	FGuid SendChatCompletionAsync(
		const FString& SystemPrompt,
		const FString& UserPrompt,
		float TimeoutSecOverride,
		int32 MaxTokensOverride,
		float TemperatureOverride,
		const FString& TraceTag,
		TFunction<void(const FGuid& /*ReqId*/, bool /*bOk*/, int32 /*HttpCode*/, int32 /*ElapsedMs*/, const FString& /*ContentOrError*/)> Callback);

	static void WriteInteractionTrace(const FString& Entry);

private:
	FString ResolveEffectiveApiKey() const;

	bool bConfigLoaded = false;
	TMap<FGuid, TSharedPtr<IHttpRequest, ESPMode::ThreadSafe>> ActiveRequests;
};
