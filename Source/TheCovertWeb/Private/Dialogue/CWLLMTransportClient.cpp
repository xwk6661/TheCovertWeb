// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Dialogue/CWLLMTransportClient.h"
#include "Core/CWLog.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Async/Async.h"
#include "Containers/Queue.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CoreDelegates.h"
#include "Misc/ScopeLock.h"
#include "Templates/Atomic.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Dom/JsonObject.h"

UCWLLMTransportClient::UCWLLMTransportClient()
{
}

namespace CWLLMTraceWriterDetail
{
	struct FTraceEntry
	{
		FString FilePath;
		FString Block;
	};

	/**
	 * 进程级串行异步日志落盘器：
	 * - 多生产者单消费者队列（MPSC）+ 单排空任务，严格保证 AI_Interactions.log 按调用顺序写入；
	 * - 退出前通过 FCoreDelegates::OnPreExit 同步刷盘；无头/自动化测试与退出期直写防丢日志；
	 * - 采用有意常驻堆对象（永不触发静态析构顺序竞态）。
	 */
	class FSerialTraceWriter
	{
	public:
		static FSerialTraceWriter& Get()
		{
			static FSerialTraceWriter* Instance = new FSerialTraceWriter();
			return *Instance;
		}

		void EnqueueOrWriteSync(const FString& FilePath, const FString& Block)
		{
			if (IsEngineExitRequested() || !GIsRunning || IsRunningCommandlet() || GIsAutomationTesting)
			{
				Pending.Enqueue(FTraceEntry{ FilePath, Block });
				FlushSync();
				return;
			}

			EnsurePreExitHook();
			Pending.Enqueue(FTraceEntry{ FilePath, Block });
			ScheduleDrain();
		}

		void FlushSync()
		{
			FScopeLock Lock(&FileMutex);
			DrainLocked();
		}

	private:
		void EnsurePreExitHook()
		{
			bool bExpected = false;
			if (bPreExitRegistered.CompareExchange(bExpected, true))
			{
				FCoreDelegates::OnPreExit.AddLambda([this]()
				{
					FlushSync();
				});
			}
		}

		void ScheduleDrain()
		{
			bool bExpected = false;
			if (!bDrainScheduled.CompareExchange(bExpected, true))
			{
				return;
			}

			Async(EAsyncExecution::ThreadPool, [this]()
			{
				for (;;)
				{
					{
						FScopeLock Lock(&FileMutex);
						DrainLocked();
					}
					bDrainScheduled.Store(false);
					if (Pending.IsEmpty() || IsEngineExitRequested())
					{
						break;
					}
					bool bRetryExpected = false;
					if (!bDrainScheduled.CompareExchange(bRetryExpected, true))
					{
						break;
					}
				}
			});
		}

		void DrainLocked()
		{
			FString CurrentPath;
			FString Combined;
			FTraceEntry Item;
			while (Pending.Dequeue(Item))
			{
				if (!CurrentPath.IsEmpty() && CurrentPath != Item.FilePath)
				{
					AppendToFile(CurrentPath, Combined);
					Combined.Reset();
				}
				CurrentPath = Item.FilePath;
				Combined += Item.Block;
			}
			if (!Combined.IsEmpty() && !CurrentPath.IsEmpty())
			{
				AppendToFile(CurrentPath, Combined);
			}
		}

		static void AppendToFile(const FString& FilePath, const FString& Content)
		{
			static constexpr int64 MaxTraceLogBytes = 2LL * 1024LL * 1024LL;
			IFileManager& FM = IFileManager::Get();
			if (FM.FileSize(*FilePath) > MaxTraceLogBytes)
			{
				const FString RotatedPath = FilePath + TEXT(".1");
				FM.Move(*RotatedPath, *FilePath, true, true);
			}
			FFileHelper::SaveStringToFile(
				Content,
				*FilePath,
				FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
				&IFileManager::Get(),
				FILEWRITE_Append);
		}

		TQueue<FTraceEntry, EQueueMode::Mpsc> Pending;
		FCriticalSection FileMutex;
		TAtomic<bool> bDrainScheduled{ false };
		TAtomic<bool> bPreExitRegistered{ false };
	};
}

void UCWLLMTransportClient::WriteInteractionTrace(const FString& Entry)
{
	const FString TraceLogFilePath = FPaths::ProjectSavedDir() / TEXT("Logs/AI_Interactions.log");
	const FString Timestamp = FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S"));
	const FString Block = FString::Printf(TEXT("[%s] %s\n"), *Timestamp, *Entry);
	CWLLMTraceWriterDetail::FSerialTraceWriter::Get().EnqueueOrWriteSync(TraceLogFilePath, Block);
}

void UCWLLMTransportClient::EnsureConfigLoaded(bool bForceReload)
{
	if (bConfigLoaded && !bForceReload)
	{
		return;
	}

	const FString ConfigPath = FPaths::ProjectConfigDir() / TEXT("aiworld_llm.json");
	FString JsonStr;
	if (FPaths::FileExists(ConfigPath) && FFileHelper::LoadFileToString(JsonStr, *ConfigPath))
	{
		TSharedPtr<FJsonObject> RootObj;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
		if (FJsonSerializer::Deserialize(Reader, RootObj) && RootObj.IsValid())
		{
			FString StrVal;
			if (RootObj->TryGetStringField(TEXT("endpoint"), StrVal) && !StrVal.IsEmpty())
			{
				ApiEndpoint = StrVal;
			}
			if (RootObj->TryGetStringField(TEXT("model"), StrVal) && !StrVal.IsEmpty())
			{
				ModelName = StrVal;
			}
			if (RootObj->TryGetStringField(TEXT("api_key"), StrVal) && !StrVal.IsEmpty() && ApiKeyOverride.IsEmpty())
			{
				ApiKeyOverride = StrVal;
			}
			double NumVal = 0.0;
			if (RootObj->TryGetNumberField(TEXT("timeout_seconds"), NumVal) && NumVal > 1.0)
			{
				DefaultTimeoutSeconds = static_cast<float>(NumVal);
			}
			int32 IntVal = 0;
			if (RootObj->TryGetNumberField(TEXT("max_tokens"), IntVal) && IntVal >= 64)
			{
				DefaultMaxTokens = IntVal;
			}
			bool bDisableThinkCfg = true;
			if (RootObj->TryGetBoolField(TEXT("disable_thinking"), bDisableThinkCfg))
			{
				bDisableThinking = bDisableThinkCfg;
			}
		}
	}

	const FString EnvEndpoint = FPlatformMisc::GetEnvironmentVariable(TEXT("CW_LLM_ENDPOINT"));
	if (!EnvEndpoint.IsEmpty())
	{
		ApiEndpoint = EnvEndpoint;
	}
	const FString EnvModel = FPlatformMisc::GetEnvironmentVariable(TEXT("CW_LLM_MODEL"));
	if (!EnvModel.IsEmpty())
	{
		ModelName = EnvModel;
	}
	const FString EnvDisableThinking = FPlatformMisc::GetEnvironmentVariable(TEXT("CW_LLM_DISABLE_THINKING")).TrimStartAndEnd();
	if (!EnvDisableThinking.IsEmpty())
	{
		if (EnvDisableThinking.Equals(TEXT("1")) || EnvDisableThinking.Equals(TEXT("true"), ESearchCase::IgnoreCase))
		{
			bDisableThinking = true;
		}
		else if (EnvDisableThinking.Equals(TEXT("0")) || EnvDisableThinking.Equals(TEXT("false"), ESearchCase::IgnoreCase))
		{
			bDisableThinking = false;
		}
	}

	bConfigLoaded = true;
}

FString UCWLLMTransportClient::ResolveEffectiveApiKey() const
{
	return SelectEffectiveApiKey(
		FPlatformMisc::GetEnvironmentVariable(TEXT("CW_LLM_API_KEY")),
		ApiKeyOverride,
		FPlatformMisc::GetEnvironmentVariable(TEXT("OPENAI_API_KEY")));
}

namespace
{
	static bool IsPlaceholderOrBlankApiKey(const FString& RawKey)
	{
		const FString Trimmed = RawKey.TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			return true;
		}
		const FString Lower = Trimmed.ToLower();
		return Lower.Equals(TEXT("sk-your-key-here"))
			|| Lower.Equals(TEXT("your-api-key"))
			|| Lower.Equals(TEXT("your_api_key"))
			|| Lower.Equals(TEXT("replace_me"))
			|| Lower.Equals(TEXT("changeme"))
			|| Lower.Contains(TEXT("your-key-here"))
			|| Lower.Contains(TEXT("your_api_key"));
	}
}

FString UCWLLMTransportClient::SelectEffectiveApiKey(
	const FString& ProjectEnvKey,
	const FString& ConfiguredKey,
	const FString& OpenAiEnvKey)
{
	if (!IsPlaceholderOrBlankApiKey(ProjectEnvKey))
	{
		return ProjectEnvKey.TrimStartAndEnd();
	}
	if (!IsPlaceholderOrBlankApiKey(ConfiguredKey))
	{
		return ConfiguredKey.TrimStartAndEnd();
	}
	if (!IsPlaceholderOrBlankApiKey(OpenAiEnvKey))
	{
		return OpenAiEnvKey.TrimStartAndEnd();
	}
	return FString();
}

bool UCWLLMTransportClient::HasConfiguredApiKey() const
{
	return !ResolveEffectiveApiKey().IsEmpty();
}

void UCWLLMTransportClient::BeginDestroy()
{
	CancelAllRequests();
	Super::BeginDestroy();
}

TSharedRef<FJsonObject> UCWLLMTransportClient::MakeEnumStringSchema(
	const TArray<FString>& AllowedValues,
	const FString& Description)
{
	TSharedRef<FJsonObject> FieldObj = MakeShared<FJsonObject>();
	FieldObj->SetStringField(TEXT("type"), TEXT("string"));
	if (!Description.IsEmpty())
	{
		FieldObj->SetStringField(TEXT("description"), Description);
	}
	TArray<TSharedPtr<FJsonValue>> EnumVals;
	EnumVals.Reserve(AllowedValues.Num());
	TSet<FString> Seen;
	for (const FString& Val : AllowedValues)
	{
		if (!Seen.Contains(Val))
		{
			Seen.Add(Val);
			EnumVals.Add(MakeShared<FJsonValueString>(Val));
		}
	}
	if (EnumVals.Num() > 0)
	{
		FieldObj->SetArrayField(TEXT("enum"), EnumVals);
	}
	return FieldObj;
}

FString UCWLLMTransportClient::BuildRequestBodyJson(
	const FString& InModelName,
	const FString& InApiEndpoint,
	const FString& SystemPrompt,
	const FString& UserPrompt,
	int32 MaxTokens,
	float Temperature,
	bool bInDisableThinking,
	const FString& ResponseSchemaName,
	const TSharedPtr<FJsonObject>& ResponseJsonSchema,
	bool bStrictSchema)
{
	TSharedRef<FJsonObject> BodyObj = MakeShared<FJsonObject>();
	BodyObj->SetStringField(TEXT("model"), InModelName);
	BodyObj->SetNumberField(TEXT("max_tokens"), MaxTokens);
	BodyObj->SetNumberField(TEXT("temperature"), Temperature);

	if (bInDisableThinking)
	{
		if (InApiEndpoint.Contains(TEXT("groq.com")) || InApiEndpoint.Contains(TEXT("cerebras.ai")))
		{
			BodyObj->SetStringField(TEXT("reasoning_effort"), TEXT("none"));
		}
		else if (InApiEndpoint.Contains(TEXT("googleapis.com")))
		{
			const FString Effort = InModelName.Contains(TEXT("gemini-3")) ? TEXT("minimal") : TEXT("none");
			BodyObj->SetStringField(TEXT("reasoning_effort"), Effort);
		}
		else if (InApiEndpoint.Contains(TEXT("bigmodel.cn")))
		{
			TSharedRef<FJsonObject> ThinkingObj = MakeShared<FJsonObject>();
			ThinkingObj->SetStringField(TEXT("type"), TEXT("disabled"));
			BodyObj->SetObjectField(TEXT("thinking"), ThinkingObj);
		}
		else
		{
			TSharedRef<FJsonObject> TemplateKwargs = MakeShared<FJsonObject>();
			TemplateKwargs->SetBoolField(TEXT("enable_thinking"), false);
			BodyObj->SetObjectField(TEXT("chat_template_kwargs"), TemplateKwargs);
		}
	}

	if (ResponseJsonSchema.IsValid())
	{
		TSharedRef<FJsonObject> FormatObj = MakeShared<FJsonObject>();
		FormatObj->SetStringField(TEXT("type"), TEXT("json_schema"));

		TSharedRef<FJsonObject> SchemaWrapper = MakeShared<FJsonObject>();
		SchemaWrapper->SetStringField(
			TEXT("name"),
			ResponseSchemaName.IsEmpty() ? TEXT("cw_structured_output") : ResponseSchemaName);
		SchemaWrapper->SetBoolField(TEXT("strict"), bStrictSchema);
		SchemaWrapper->SetObjectField(TEXT("schema"), ResponseJsonSchema.ToSharedRef());
		FormatObj->SetObjectField(TEXT("json_schema"), SchemaWrapper);
		BodyObj->SetObjectField(TEXT("response_format"), FormatObj);
	}

	TArray<TSharedPtr<FJsonValue>> Messages;
	{
		TSharedRef<FJsonObject> SysMsg = MakeShared<FJsonObject>();
		SysMsg->SetStringField(TEXT("role"), TEXT("system"));
		SysMsg->SetStringField(TEXT("content"), SystemPrompt);
		Messages.Add(MakeShared<FJsonValueObject>(SysMsg));

		TSharedRef<FJsonObject> UserMsg = MakeShared<FJsonObject>();
		UserMsg->SetStringField(TEXT("role"), TEXT("user"));
		UserMsg->SetStringField(TEXT("content"), UserPrompt);
		Messages.Add(MakeShared<FJsonValueObject>(UserMsg));
	}
	BodyObj->SetArrayField(TEXT("messages"), Messages);

	FString BodyStr;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&BodyStr);
	FJsonSerializer::Serialize(BodyObj, Writer);
	return BodyStr;
}

bool UCWLLMTransportClient::IsRetryableHttpCode(int32 HttpCode, bool bConnectedSuccessfully)
{
	if (!bConnectedSuccessfully || HttpCode <= 0)
	{
		return true;
	}
	return HttpCode == 429 || HttpCode == 500 || HttpCode == 502 || HttpCode == 503 || HttpCode == 504;
}

float UCWLLMTransportClient::ComputeRetryDelaySeconds(int32 AttemptIndex, const FString& RetryAfterHeader)
{
	const FString Trimmed = RetryAfterHeader.TrimStartAndEnd();
	if (!Trimmed.IsEmpty() && Trimmed.IsNumeric())
	{
		const float ParsedSec = FCString::Atof(*Trimmed);
		if (FMath::IsFinite(ParsedSec) && ParsedSec > 0.0f)
		{
			return FMath::Clamp(ParsedSec, 0.25f, 10.0f);
		}
	}

	// 指数退避：Attempt 0 -> 0.6s, Attempt 1 -> 1.8s, Attempt 2+ -> 4.0s（上限 8.0s）
	const int32 ClampedAttempt = FMath::Clamp(AttemptIndex, 0, 5);
	const float BaseDelay = 0.6f * FMath::Pow(2.5f, static_cast<float>(ClampedAttempt));
	return FMath::Clamp(BaseDelay, 0.25f, 8.0f);
}

void UCWLLMTransportClient::CancelRequest(const FGuid& RequestId)
{
	QueuedRequests.RemoveAll([&RequestId](const FQueuedCompletionRequest& Item)
	{
		return Item.ReqId == RequestId;
	});

	FTSTicker::FDelegateHandle RetryHandle;
	if (PendingRetryHandles.RemoveAndCopyValue(RequestId, RetryHandle))
	{
		FTSTicker::GetCoreTicker().RemoveTicker(RetryHandle);
	}

	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> RequestToCancel;
	if (ActiveRequests.RemoveAndCopyValue(RequestId, RequestToCancel))
	{
		if (RequestToCancel.IsValid())
		{
			RequestToCancel->CancelRequest();
		}
		PumpRequestQueue();
	}
}

void UCWLLMTransportClient::CancelAllRequests()
{
	QueuedRequests.Empty();

	TMap<FGuid, FTSTicker::FDelegateHandle> RetriesToRemove = MoveTemp(PendingRetryHandles);
	PendingRetryHandles.Empty();
	for (auto& Pair : RetriesToRemove)
	{
		FTSTicker::GetCoreTicker().RemoveTicker(Pair.Value);
	}

	// 先搬移再取消，防止 HTTP 模块同步回调重入 ActiveRequests 导致误执行已取消回调或迭代器失效。
	TMap<FGuid, TSharedPtr<IHttpRequest, ESPMode::ThreadSafe>> Pending = MoveTemp(ActiveRequests);
	ActiveRequests.Empty();
	for (auto& Pair : Pending)
	{
		if (Pair.Value.IsValid())
		{
			Pair.Value->CancelRequest();
		}
	}
}

FGuid UCWLLMTransportClient::SendChatCompletionAsync(
	const FString& SystemPrompt,
	const FString& UserPrompt,
	float TimeoutSecOverride,
	int32 MaxTokensOverride,
	float TemperatureOverride,
	const FString& TraceTag,
	TFunction<void(const FGuid&, bool, int32, int32, const FString&)> Callback)
{
	FCWLLMCompletionOptions Opts;
	Opts.TimeoutSecOverride = TimeoutSecOverride;
	Opts.MaxTokensOverride = MaxTokensOverride;
	Opts.TemperatureOverride = TemperatureOverride;
	Opts.TraceTag = TraceTag;
	Opts.MaxRetries = DefaultMaxRetries;
	return SendChatCompletionWithOptionsAsync(SystemPrompt, UserPrompt, Opts, MoveTemp(Callback));
}

FGuid UCWLLMTransportClient::SendChatCompletionWithOptionsAsync(
	const FString& SystemPrompt,
	const FString& UserPrompt,
	const FCWLLMCompletionOptions& Options,
	TFunction<void(const FGuid&, bool, int32, int32, const FString&)> Callback)
{
	EnsureConfigLoaded();

	const FGuid ReqId = FGuid::NewGuid();
	const FString ApiKey = ResolveEffectiveApiKey();
	if (ApiKey.IsEmpty())
	{
		if (Callback)
		{
			Callback(ReqId, false, 0, 0, TEXT("NO_API_KEY"));
		}
		return ReqId;
	}

	FQueuedCompletionRequest Pending;
	Pending.ReqId = ReqId;
	Pending.SystemPrompt = SystemPrompt;
	Pending.UserPrompt = UserPrompt;
	Pending.Options = Options;
	Pending.Callback = MoveTemp(Callback);
	Pending.AttemptIndex = 0;
	Pending.EnqueueOrder = NextEnqueueOrder++;
	Pending.FirstEnqueueSec = FPlatformTime::Seconds();

	DispatchOrQueueRequest(MoveTemp(Pending));
	return ReqId;
}

void UCWLLMTransportClient::DispatchOrQueueRequest(FQueuedCompletionRequest&& PendingReq)
{
	const int32 EffectiveLimit = FMath::Max(1, MaxConcurrentRequests);
	if (ActiveRequests.Num() < EffectiveLimit)
	{
		StartHttpAttempt(MoveTemp(PendingReq));
		return;
	}

	QueuedRequests.Add(MoveTemp(PendingReq));
	QueuedRequests.Sort([](const FQueuedCompletionRequest& A, const FQueuedCompletionRequest& B)
	{
		if (A.Options.Priority != B.Options.Priority)
		{
			return A.Options.Priority > B.Options.Priority;
		}
		return A.EnqueueOrder < B.EnqueueOrder;
	});
}

void UCWLLMTransportClient::PumpRequestQueue()
{
	const int32 EffectiveLimit = FMath::Max(1, MaxConcurrentRequests);
	while (ActiveRequests.Num() < EffectiveLimit && QueuedRequests.Num() > 0)
	{
		FQueuedCompletionRequest NextReq = MoveTemp(QueuedRequests[0]);
		QueuedRequests.RemoveAt(0);
		StartHttpAttempt(MoveTemp(NextReq));
	}
}

void UCWLLMTransportClient::StartHttpAttempt(FQueuedCompletionRequest PendingReq)
{
	const FString ApiKey = ResolveEffectiveApiKey();
	if (ApiKey.IsEmpty())
	{
		if (PendingReq.Callback)
		{
			PendingReq.Callback(PendingReq.ReqId, false, 0, 0, TEXT("NO_API_KEY"));
		}
		PumpRequestQueue();
		return;
	}

	const float EffectiveTimeout = (PendingReq.Options.TimeoutSecOverride > 0.1f)
		? PendingReq.Options.TimeoutSecOverride
		: DefaultTimeoutSeconds;
	const int32 EffectiveMaxTokens = (PendingReq.Options.MaxTokensOverride > 0)
		? PendingReq.Options.MaxTokensOverride
		: DefaultMaxTokens;
	const float EffectiveTemp = (PendingReq.Options.TemperatureOverride >= 0.0f)
		? PendingReq.Options.TemperatureOverride
		: DefaultTemperature;

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(ApiEndpoint);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetHeader(TEXT("Authorization"), FString::Printf(TEXT("Bearer %s"), *ApiKey));
	Request->SetTimeout(EffectiveTimeout);

	const FString BodyStr = BuildRequestBodyJson(
		ModelName,
		ApiEndpoint,
		PendingReq.SystemPrompt,
		PendingReq.UserPrompt,
		EffectiveMaxTokens,
		EffectiveTemp,
		bDisableThinking,
		PendingReq.Options.ResponseSchemaName,
		PendingReq.Options.ResponseJsonSchema,
		PendingReq.Options.bStrictSchema);
	Request->SetContentAsString(BodyStr);

	const FString SafeTag = PendingReq.Options.TraceTag.IsEmpty() ? TEXT("LLM") : PendingReq.Options.TraceTag;
	WriteInteractionTrace(FString::Printf(
		TEXT("[%s-REQ] ReqId=%s | Attempt=%d | Schema=%s | Endpoint=%s | MaxTok=%d | Timeout=%.1fs | UserPrompt=%s"),
		*SafeTag,
		*PendingReq.ReqId.ToString(EGuidFormats::Short),
		PendingReq.AttemptIndex + 1,
		PendingReq.Options.ResponseJsonSchema.IsValid() ? *PendingReq.Options.ResponseSchemaName : TEXT("none"),
		*ApiEndpoint,
		EffectiveMaxTokens,
		EffectiveTimeout,
		*PendingReq.UserPrompt.Left(600)));

	const FGuid ReqId = PendingReq.ReqId;
	const TSharedRef<FQueuedCompletionRequest> SharedReq = MakeShared<FQueuedCompletionRequest>(MoveTemp(PendingReq));
	TWeakObjectPtr<UCWLLMTransportClient> WeakThis(this);

	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis, ReqId, SafeTag, SharedReq](FHttpRequestPtr /*Req*/, FHttpResponsePtr Resp, bool bConnectedSuccessfully)
		{
			// WeakThis 失效说明传输客户端已被销毁或进入 GC，绝不可再执行回调。
			if (!WeakThis.IsValid())
			{
				return;
			}
			const bool bWasActive = (WeakThis->ActiveRequests.Remove(ReqId) > 0);
			if (!bWasActive)
			{
				return;
			}

			const int32 ElapsedMs = FMath::RoundToInt((FPlatformTime::Seconds() - SharedReq->FirstEnqueueSec) * 1000.0);
			const int32 HttpCode = Resp.IsValid() ? Resp->GetResponseCode() : -1;
			FString RawContent;
			FString FinishReason = TEXT("unknown");
			bool bOk = false;

			if (bConnectedSuccessfully && Resp.IsValid() && EHttpResponseCodes::IsOk(HttpCode))
			{
				TSharedPtr<FJsonObject> RespObj;
				TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp->GetContentAsString());
				if (FJsonSerializer::Deserialize(Reader, RespObj) && RespObj.IsValid())
				{
					const TArray<TSharedPtr<FJsonValue>>* ChoicesArr = nullptr;
					if (RespObj->TryGetArrayField(TEXT("choices"), ChoicesArr) && ChoicesArr && ChoicesArr->Num() > 0)
					{
						TSharedPtr<FJsonObject> FirstChoice = (*ChoicesArr)[0]->AsObject();
						if (FirstChoice.IsValid())
						{
							FString ParsedReason;
							if (FirstChoice->TryGetStringField(TEXT("finish_reason"), ParsedReason) && !ParsedReason.IsEmpty())
							{
								FinishReason = ParsedReason;
							}
						}
						const TSharedPtr<FJsonObject>* MsgObj = nullptr;
						if (FirstChoice.IsValid() && FirstChoice->TryGetObjectField(TEXT("message"), MsgObj) && MsgObj)
						{
							bOk = (*MsgObj)->TryGetStringField(TEXT("content"), RawContent) && !RawContent.TrimStartAndEnd().IsEmpty();
							if (!bOk)
							{
								RawContent = TEXT("<EMPTY_OR_NULL_MESSAGE_CONTENT>");
							}
						}
					}
				}
				if (FinishReason.Equals(TEXT("length"), ESearchCase::IgnoreCase))
				{
					UE_LOG(LogCW, Warning, TEXT("[LLMTransport] [%s] 响应触发 finish_reason=length 截断 (MaxTok=%d, Len=%d)"),
						*SafeTag, SharedReq->Options.MaxTokensOverride > 0 ? SharedReq->Options.MaxTokensOverride : WeakThis->DefaultMaxTokens, RawContent.Len());
				}
			}
			else
			{
				// 针对 429/500/502/503/504 与瞬时断连走 FTSTicker 指数退避静默重试
				const int32 AllowedRetries = FMath::Max(0, SharedReq->Options.MaxRetries);
				if (IsRetryableHttpCode(HttpCode, bConnectedSuccessfully) &&
					SharedReq->AttemptIndex < AllowedRetries &&
					!IsEngineExitRequested())
				{
					const FString RetryAfter = Resp.IsValid() ? Resp->GetHeader(TEXT("Retry-After")) : FString();
					const float DelaySec = ComputeRetryDelaySeconds(SharedReq->AttemptIndex, RetryAfter);
					SharedReq->AttemptIndex += 1;

					WriteInteractionTrace(FString::Printf(
						TEXT("[%s-RETRY] ReqId=%s | HTTP=%d | NextAttempt=%d | Delay=%.2fs"),
						*SafeTag,
						*ReqId.ToString(EGuidFormats::Short),
						HttpCode,
						SharedReq->AttemptIndex + 1,
						DelaySec));

					FTSTicker::FDelegateHandle Handle = FTSTicker::GetCoreTicker().AddTicker(
						FTickerDelegate::CreateLambda([WeakThis, ReqId, SharedReq](float /*DeltaTime*/) -> bool
						{
							if (!WeakThis.IsValid())
							{
								return false;
							}
							if (WeakThis->PendingRetryHandles.Remove(ReqId) == 0)
							{
								return false;
							}
							WeakThis->DispatchOrQueueRequest(MoveTemp(*SharedReq));
							return false;
						}),
						DelaySec);
					WeakThis->PendingRetryHandles.Add(ReqId, Handle);
					WeakThis->PumpRequestQueue();
					return;
				}

				const FString ErrBody = Resp.IsValid() ? Resp->GetContentAsString() : TEXT("TimeoutOrNoResponse");
				RawContent = FString::Printf(TEXT("<HTTP_ERROR %d: %s>"), HttpCode, *ErrBody.Left(180));
			}

			WriteInteractionTrace(FString::Printf(
				TEXT("[%s-RESP] ReqId=%s | HTTP=%d | Finish=%s | Elapsed=%dms | Ok=%s | Content=%s"),
				*SafeTag,
				*ReqId.ToString(EGuidFormats::Short),
				HttpCode,
				*FinishReason,
				ElapsedMs,
				bOk ? TEXT("true") : TEXT("false"),
				*RawContent.Left(1600)));

			// 先释放并发槽并推进下一条排队请求，再通知调用方
			WeakThis->PumpRequestQueue();

			if (SharedReq->Callback)
			{
				SharedReq->Callback(ReqId, bOk, HttpCode, ElapsedMs, RawContent);
			}
		});

	ActiveRequests.Add(ReqId, Request);
	if (!Request->ProcessRequest())
	{
		ActiveRequests.Remove(ReqId);
		UE_LOG(LogCW, Warning, TEXT("[LLMTransport] HTTP ProcessRequest() returned false for ReqId=%s"), *ReqId.ToString(EGuidFormats::Short));
		PumpRequestQueue();
		if (SharedReq->Callback)
		{
			SharedReq->Callback(ReqId, false, -1, 0, TEXT("PROCESS_REQUEST_FAILED"));
		}
	}
}
