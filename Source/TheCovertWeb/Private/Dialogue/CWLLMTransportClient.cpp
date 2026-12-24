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

FString UCWLLMTransportClient::SelectEffectiveApiKey(
	const FString& ProjectEnvKey,
	const FString& ConfiguredKey,
	const FString& OpenAiEnvKey)
{
	if (!ProjectEnvKey.IsEmpty())
	{
		return ProjectEnvKey;
	}
	if (!ConfiguredKey.IsEmpty())
	{
		return ConfiguredKey;
	}
	return OpenAiEnvKey;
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

void UCWLLMTransportClient::CancelRequest(const FGuid& RequestId)
{
	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> RequestToCancel;
	if (ActiveRequests.RemoveAndCopyValue(RequestId, RequestToCancel))
	{
		if (RequestToCancel.IsValid())
		{
			RequestToCancel->CancelRequest();
		}
	}
}

void UCWLLMTransportClient::CancelAllRequests()
{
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

	const float EffectiveTimeout = (TimeoutSecOverride > 0.1f) ? TimeoutSecOverride : DefaultTimeoutSeconds;
	const int32 EffectiveMaxTokens = (MaxTokensOverride > 0) ? MaxTokensOverride : DefaultMaxTokens;
	const float EffectiveTemp = (TemperatureOverride >= 0.0f) ? TemperatureOverride : DefaultTemperature;

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(ApiEndpoint);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetHeader(TEXT("Authorization"), FString::Printf(TEXT("Bearer %s"), *ApiKey));
	Request->SetTimeout(EffectiveTimeout);

	TSharedRef<FJsonObject> BodyObj = MakeShared<FJsonObject>();
	BodyObj->SetStringField(TEXT("model"), ModelName);
	BodyObj->SetNumberField(TEXT("max_tokens"), EffectiveMaxTokens);
	BodyObj->SetNumberField(TEXT("temperature"), EffectiveTemp);
	if (bDisableThinking)
	{
		if (ApiEndpoint.Contains(TEXT("groq.com")) || ApiEndpoint.Contains(TEXT("cerebras.ai")))
		{
			BodyObj->SetStringField(TEXT("reasoning_effort"), TEXT("none"));
		}
		else if (ApiEndpoint.Contains(TEXT("googleapis.com")))
		{
			const FString Effort = ModelName.Contains(TEXT("gemini-3")) ? TEXT("minimal") : TEXT("none");
			BodyObj->SetStringField(TEXT("reasoning_effort"), Effort);
		}
		else if (ApiEndpoint.Contains(TEXT("bigmodel.cn")))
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
	Request->SetContentAsString(BodyStr);

	WriteInteractionTrace(FString::Printf(
		TEXT("[%s-REQ] ReqId=%s | Endpoint=%s | MaxTok=%d | Timeout=%.1fs | UserPrompt=%s"),
		TraceTag.IsEmpty() ? TEXT("LLM") : *TraceTag,
		*ReqId.ToString(EGuidFormats::Short),
		*ApiEndpoint,
		EffectiveMaxTokens,
		EffectiveTimeout,
		*UserPrompt.Left(600)));

	const double StartSec = FPlatformTime::Seconds();
	TWeakObjectPtr<UCWLLMTransportClient> WeakThis(this);
	const FString SafeTag = TraceTag.IsEmpty() ? TEXT("LLM") : TraceTag;

	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis, ReqId, StartSec, SafeTag, Callback](FHttpRequestPtr /*Req*/, FHttpResponsePtr Resp, bool bConnectedSuccessfully)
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

			const int32 ElapsedMs = FMath::RoundToInt((FPlatformTime::Seconds() - StartSec) * 1000.0);
			const int32 HttpCode = Resp.IsValid() ? Resp->GetResponseCode() : -1;
			FString RawContent;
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
			}
			else
			{
				const FString ErrBody = Resp.IsValid() ? Resp->GetContentAsString() : TEXT("TimeoutOrNoResponse");
				RawContent = FString::Printf(TEXT("<HTTP_ERROR %d: %s>"), HttpCode, *ErrBody.Left(180));
			}

			WriteInteractionTrace(FString::Printf(
				TEXT("[%s-RESP] ReqId=%s | HTTP=%d | Elapsed=%dms | Ok=%s | Content=%s"),
				*SafeTag,
				*ReqId.ToString(EGuidFormats::Short),
				HttpCode,
				ElapsedMs,
				bOk ? TEXT("true") : TEXT("false"),
				*RawContent.Left(800)));

			if (Callback)
			{
				Callback(ReqId, bOk, HttpCode, ElapsedMs, RawContent);
			}
		});

	ActiveRequests.Add(ReqId, Request);
	if (!Request->ProcessRequest())
	{
		ActiveRequests.Remove(ReqId);
		UE_LOG(LogCW, Warning, TEXT("[LLMTransport] HTTP ProcessRequest() returned false for ReqId=%s"), *ReqId.ToString(EGuidFormats::Short));
		if (Callback)
		{
			Callback(ReqId, false, -1, 0, TEXT("PROCESS_REQUEST_FAILED"));
		}
	}
	return ReqId;
}
