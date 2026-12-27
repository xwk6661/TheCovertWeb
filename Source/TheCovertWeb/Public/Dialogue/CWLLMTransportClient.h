// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Interfaces/IHttpRequest.h"
#include "CWLLMTransportClient.generated.h"

/**
 * @struct FCWLLMCompletionOptions
 * @brief 单次 LLM 传输请求的扩展选项（动态 json_schema、优先级、指数退避重试）
 */
struct THECOVERTWEB_API FCWLLMCompletionOptions
{
	float TimeoutSecOverride = -1.0f;
	int32 MaxTokensOverride = 0;
	float TemperatureOverride = -1.0f;
	FString TraceTag;

	/** @brief 非空且 ResponseJsonSchema 有效时，向请求体注入 response_format: json_schema */
	FString ResponseSchemaName;
	TSharedPtr<FJsonObject> ResponseJsonSchema;
	bool bStrictSchema = true;

	/** @brief 并发池调度优先级（数值越大越优先出队） */
	int32 Priority = 0;

	/** @brief 针对 HTTP 429/500/502/503/504 与瞬断的静默指数退避重试上限（0 表示不重试） */
	int32 MaxRetries = 2;
};

/**
 * @class UCWLLMTransportClient
 * @brief 通用 OpenAI 兼容异步 HTTP/JSON 传输客户端
 *
 * 职责严格限于传输层：连接配置加载、Bearer 鉴权、超时取消、Thinking 开关、
 * response_format(json_schema) 动态结构化约束、HTTP 429/503 指数退避重试、
 * 统一并发限流池与 In-Flight 句柄管理；不含任何叙事 Prompt 或游戏玩法逻辑。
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

	/** @brief 传输层并发池最大在途请求数（超出时按 Priority 降序排队） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LLM|Transport")
	int32 MaxConcurrentRequests = 4;

	/** @brief 默认可重试次数（HTTP 429/500/502/503/504 与瞬时断连） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LLM|Transport")
	int32 DefaultMaxRetries = 2;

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

	/** @brief 构造字符串动态枚举 JSON Schema 字段（用于运行时锁定当次合法对象 ID） */
	static TSharedRef<FJsonObject> MakeEnumStringSchema(
		const TArray<FString>& AllowedValues,
		const FString& Description = FString());

	/** @brief 构造完整的 OpenAI 兼容 Chat Completions JSON 请求体（纯函数，便于单测验证） */
	static FString BuildRequestBodyJson(
		const FString& InModelName,
		const FString& InApiEndpoint,
		const FString& SystemPrompt,
		const FString& UserPrompt,
		int32 MaxTokens,
		float Temperature,
		bool bInDisableThinking,
		const FString& ResponseSchemaName = FString(),
		const TSharedPtr<FJsonObject>& ResponseJsonSchema = nullptr,
		bool bStrictSchema = true);

	/** @brief 判定 HTTP 状态码/连接态是否属于可静默退避重试的瞬态错误 */
	static bool IsRetryableHttpCode(int32 HttpCode, bool bConnectedSuccessfully);

	/** @brief 计算指数退避等待秒数（优先遵循合法 Retry-After 秒数） */
	static float ComputeRetryDelaySeconds(int32 AttemptIndex, const FString& RetryAfterHeader = FString());

	/** @brief 当前在途 HTTP 请求数量 */
	UFUNCTION(BlueprintPure, Category = "LLM|Transport")
	int32 GetActiveRequestCount() const { return ActiveRequests.Num(); }

	/** @brief 当前在并发池中排队的请求数量 */
	UFUNCTION(BlueprintPure, Category = "LLM|Transport")
	int32 GetQueuedRequestCount() const { return QueuedRequests.Num(); }

	/** @brief 当前处于退避休眠等待重试的请求数量 */
	UFUNCTION(BlueprintPure, Category = "LLM|Transport")
	int32 GetPendingRetryCount() const { return PendingRetryHandles.Num(); }

	/** @brief 取消指定请求（同步清理在途 HTTP、排队项与重试定时器） */
	void CancelRequest(const FGuid& RequestId);

	/** @brief 取消所有进行中、排队中与等待重试的传输请求 */
	void CancelAllRequests();

	virtual void BeginDestroy() override;

	/**
	 * @brief 异步发起带完整传输选项（含 json_schema / 优先级 / 重试）的 Chat Completions 请求
	 * @param Callback (RequestId, bOk, HttpCode, ElapsedMs, ContentOrError)
	 */
	FGuid SendChatCompletionWithOptionsAsync(
		const FString& SystemPrompt,
		const FString& UserPrompt,
		const FCWLLMCompletionOptions& Options,
		TFunction<void(const FGuid& /*ReqId*/, bool /*bOk*/, int32 /*HttpCode*/, int32 /*ElapsedMs*/, const FString& /*ContentOrError*/)> Callback);

	/**
	 * @brief 异步发起 Chat Completions HTTP POST 请求（向后兼容便捷重载）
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
	using FCompletionCallback = TFunction<void(const FGuid&, bool, int32, int32, const FString&)>;

	struct FQueuedCompletionRequest
	{
		FGuid ReqId;
		FString SystemPrompt;
		FString UserPrompt;
		FCWLLMCompletionOptions Options;
		FCompletionCallback Callback;
		int32 AttemptIndex = 0;
		uint64 EnqueueOrder = 0;
		double FirstEnqueueSec = 0.0;
	};

	FString ResolveEffectiveApiKey() const;
	void DispatchOrQueueRequest(FQueuedCompletionRequest&& PendingReq);
	void StartHttpAttempt(FQueuedCompletionRequest PendingReq);
	void PumpRequestQueue();

	bool bConfigLoaded = false;
	uint64 NextEnqueueOrder = 1;
	TMap<FGuid, TSharedPtr<IHttpRequest, ESPMode::ThreadSafe>> ActiveRequests;
	TArray<FQueuedCompletionRequest> QueuedRequests;
	TMap<FGuid, FTSTicker::FDelegateHandle> PendingRetryHandles;
};
