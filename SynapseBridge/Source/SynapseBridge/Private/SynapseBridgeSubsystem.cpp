// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.

#include "SynapseBridgeSubsystem.h"
#include "SynapseBridgeModule.h"
#include "SynapseBridgeJson.h"
#include "SynapseMemoryStore.h"
#include "SynapseBlueprintOps.h"
#include "SynapseAnimOps.h"
#include "SynapseWorldOps.h"
#include "SynapseMeshAssetOps.h"

#include "Async/Async.h"
#include "Editor.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HttpPath.h"
#include "HttpServerConstants.h"
#include "HttpServerModule.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "IHttpRouter.h"
#include "Misc/App.h"
#include "Misc/DateTime.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

namespace
{
	TUniquePtr<FHttpServerResponse> MakeJsonResponse(EHttpServerResponseCodes Code, const TSharedPtr<FJsonObject>& Obj)
	{
		TUniquePtr<FHttpServerResponse> Resp = FHttpServerResponse::Create(SynapseJson::Serialize(Obj, false), TEXT("application/json; charset=utf-8"));
		Resp->Code = Code;
		return Resp;
	}
}

void USynapseBridgeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	FSynapseMemoryStore::Get().InitializePaths();
	SessionToken = FGuid::NewGuid().ToString(EGuidFormats::Digits) + FGuid::NewGuid().ToString(EGuidFormats::Digits);

	if (!IsRunningCommandlet())
	{
		if (StartHttpBridge())
		{
			WriteEndpointDiscoveryFile();
			UE_LOG(LogSynapseBridge, Log, TEXT("SynapseBridge MCP bridge listening on 127.0.0.1:%d"), BoundPort);
		}
		else
		{
			UE_LOG(LogSynapseBridge, Warning, TEXT("SynapseBridge could not bind HTTP bridge port in range 39800..39832"));
		}
	}
}

void USynapseBridgeSubsystem::Deinitialize()
{
	RemoveEndpointDiscoveryFile();
	StopHttpBridge();
	Super::Deinitialize();
}

bool USynapseBridgeSubsystem::StartHttpBridge()
{
	FHttpServerModule& HttpModule = FHttpServerModule::Get();
	for (int32 Candidate = 39800; Candidate <= 39832; ++Candidate)
	{
		TSharedPtr<IHttpRouter> Router = HttpModule.GetHttpRouter(static_cast<uint32>(Candidate), true);
		if (Router.IsValid())
		{
			HttpRouter = Router;
			BoundPort = Candidate;
			break;
		}
	}

	if (!HttpRouter.IsValid())
	{
		return false;
	}

	HealthRouteHandle = HttpRouter->BindRoute(
		FHttpPath(TEXT("/synapse/health")),
		EHttpServerRequestVerbs::VERB_GET,
		FHttpRequestHandler::CreateUObject(this, &USynapseBridgeSubsystem::HandleHealthRequest));

	RpcRouteHandle = HttpRouter->BindRoute(
		FHttpPath(TEXT("/synapse/rpc")),
		EHttpServerRequestVerbs::VERB_POST,
		FHttpRequestHandler::CreateUObject(this, &USynapseBridgeSubsystem::HandleRpcRequest));

	HttpModule.StartAllListeners();
	return true;
}

void USynapseBridgeSubsystem::StopHttpBridge()
{
	if (HttpRouter.IsValid())
	{
		if (HealthRouteHandle.IsValid())
		{
			HttpRouter->UnbindRoute(HealthRouteHandle);
			HealthRouteHandle.Reset();
		}
		if (RpcRouteHandle.IsValid())
		{
			HttpRouter->UnbindRoute(RpcRouteHandle);
			RpcRouteHandle.Reset();
		}
		HttpRouter.Reset();
	}
	BoundPort = 0;
}

void USynapseBridgeSubsystem::WriteEndpointDiscoveryFile()
{
	TSharedPtr<FJsonObject> Info = MakeShared<FJsonObject>();
	Info->SetNumberField(TEXT("pid"), static_cast<double>(FPlatformProcess::GetCurrentProcessId()));
	Info->SetNumberField(TEXT("port"), BoundPort);
	Info->SetStringField(TEXT("host"), TEXT("127.0.0.1"));
	Info->SetStringField(TEXT("token"), SessionToken);
	Info->SetStringField(TEXT("project"), FApp::GetProjectName());
	Info->SetStringField(TEXT("projectDir"), FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));
	Info->SetStringField(TEXT("engineVersion"), FEngineVersion::Current().ToString());
	Info->SetStringField(TEXT("startedAt"), FDateTime::UtcNow().ToIso8601());

	const FString Payload = SynapseJson::Serialize(Info, true);

	const FString ProjectSavedDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SynapseBridge"));
	IFileManager::Get().MakeDirectory(*ProjectSavedDir, true);
	EndpointFilePath = FPaths::Combine(ProjectSavedDir, TEXT("endpoint.json"));
	FFileHelper::SaveStringToFile(Payload, *EndpointFilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);

	const FString GlobalDir = FPaths::Combine(FPlatformProcess::UserSettingsDir(), TEXT("SynapseBridge"), TEXT("endpoints"));
	IFileManager::Get().MakeDirectory(*GlobalDir, true);
	GlobalDiscoveryFilePath = FPaths::Combine(GlobalDir, FString::Printf(TEXT("%u.json"), FPlatformProcess::GetCurrentProcessId()));
	FFileHelper::SaveStringToFile(Payload, *GlobalDiscoveryFilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void USynapseBridgeSubsystem::RemoveEndpointDiscoveryFile()
{
	if (!EndpointFilePath.IsEmpty())
	{
		IFileManager::Get().Delete(*EndpointFilePath);
	}
	if (!GlobalDiscoveryFilePath.IsEmpty())
	{
		IFileManager::Get().Delete(*GlobalDiscoveryFilePath);
	}
}

bool USynapseBridgeSubsystem::IsAuthorized(const FHttpServerRequest& Request) const
{
	const FString Expected = FString::Printf(TEXT("Bearer %s"), *SessionToken);
	for (const auto& Pair : Request.Headers)
	{
		if (Pair.Key.Equals(TEXT("Authorization"), ESearchCase::IgnoreCase))
		{
			for (const FString& Val : Pair.Value)
			{
				if (Val.TrimStartAndEnd().Equals(Expected, ESearchCase::CaseSensitive))
				{
					return true;
				}
			}
		}
	}
	return false;
}

bool USynapseBridgeSubsystem::HandleHealthRequest(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
{
	TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("ok"), true);
	Out->SetStringField(TEXT("project"), FApp::GetProjectName());
	Out->SetStringField(TEXT("engineVersion"), FEngineVersion::Current().ToString());
	Out->SetNumberField(TEXT("pid"), static_cast<double>(FPlatformProcess::GetCurrentProcessId()));
	Out->SetNumberField(TEXT("port"), BoundPort);
	if (GEditor && GEditor->GetEditorWorldContext().World())
	{
		Out->SetStringField(TEXT("map"), GEditor->GetEditorWorldContext().World()->GetMapName());
	}
	OnComplete(MakeJsonResponse(EHttpServerResponseCodes::Ok, Out));
	return true;
}

bool USynapseBridgeSubsystem::HandleRpcRequest(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
{
	if (!IsAuthorized(Request))
	{
		TSharedPtr<FJsonObject> Err = MakeShared<FJsonObject>();
		Err->SetBoolField(TEXT("ok"), false);
		Err->SetStringField(TEXT("error"), TEXT("Unauthorized"));
		OnComplete(MakeJsonResponse(EHttpServerResponseCodes::Denied, Err));
		return true;
	}

	FString BodyStr;
	if (Request.Body.Num() > 0)
	{
		FFileHelper::BufferToString(BodyStr, Request.Body.GetData(), Request.Body.Num());
	}
	TSharedPtr<FJsonObject> ReqJson = SynapseJson::ParseObject(BodyStr);
	if (!ReqJson.IsValid())
	{
		TSharedPtr<FJsonObject> Err = MakeShared<FJsonObject>();
		Err->SetBoolField(TEXT("ok"), false);
		Err->SetStringField(TEXT("error"), TEXT("Invalid JSON body"));
		OnComplete(MakeJsonResponse(EHttpServerResponseCodes::BadRequest, Err));
		return true;
	}

	FString Method;
	if (!ReqJson->TryGetStringField(TEXT("method"), Method) || Method.IsEmpty())
	{
		TSharedPtr<FJsonObject> Err = MakeShared<FJsonObject>();
		Err->SetBoolField(TEXT("ok"), false);
		Err->SetStringField(TEXT("error"), TEXT("Missing 'method' field"));
		OnComplete(MakeJsonResponse(EHttpServerResponseCodes::BadRequest, Err));
		return true;
	}

	const TSharedPtr<FJsonObject>* ParamsPtr = nullptr;
	TSharedPtr<FJsonObject> Params = (ReqJson->TryGetObjectField(TEXT("params"), ParamsPtr) && ParamsPtr) ? *ParamsPtr : MakeShared<FJsonObject>();

	FString DispatchError;
	TSharedPtr<FJsonObject> Result = DispatchMethod(Method, Params, DispatchError);

	TSharedPtr<FJsonObject> Resp = MakeShared<FJsonObject>();
	if (Result.IsValid() && DispatchError.IsEmpty())
	{
		Resp->SetBoolField(TEXT("ok"), true);
		Resp->SetObjectField(TEXT("result"), Result);
		OnComplete(MakeJsonResponse(EHttpServerResponseCodes::Ok, Resp));
	}
	else
	{
		Resp->SetBoolField(TEXT("ok"), false);
		Resp->SetStringField(TEXT("error"), DispatchError.IsEmpty() ? TEXT("Unknown error") : DispatchError);
		OnComplete(MakeJsonResponse(EHttpServerResponseCodes::BadRequest, Resp));
	}
	return true;
}

TSharedPtr<FJsonObject> USynapseBridgeSubsystem::DispatchMethod(const FString& Method, const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	// Blueprints
	if (Method == TEXT("blueprint.create"))
	{
		return SynapseBlueprintOps::CreateBlueprint(Params, OutError);
	}
	if (Method == TEXT("blueprint.inspect"))
	{
		return SynapseBlueprintOps::InspectBlueprint(Params, OutError);
	}
	if (Method == TEXT("blueprint.modify"))
	{
		return SynapseBlueprintOps::ModifyBlueprint(Params, OutError);
	}

	// Animation & Motion Matching
	if (Method == TEXT("anim.create_blueprint"))
	{
		return SynapseAnimOps::CreateAnimBlueprint(Params, OutError);
	}
	if (Method == TEXT("anim.inspect"))
	{
		return SynapseAnimOps::InspectAnimBlueprint(Params, OutError);
	}
	if (Method == TEXT("anim.add_state_machine"))
	{
		return SynapseAnimOps::AddStateMachine(Params, OutError);
	}
	if (Method == TEXT("anim.setup_motion_matching"))
	{
		return SynapseAnimOps::SetupMotionMatching(Params, OutError);
	}

	// World / Map
	if (Method == TEXT("world.inspect"))
	{
		return SynapseWorldOps::InspectWorld(Params, OutError);
	}
	if (Method == TEXT("world.spawn_actor"))
	{
		return SynapseWorldOps::SpawnActor(Params, OutError);
	}
	if (Method == TEXT("world.edit_actor"))
	{
		return SynapseWorldOps::EditActor(Params, OutError);
	}
	if (Method == TEXT("world.delete_actor"))
	{
		return SynapseWorldOps::DeleteActor(Params, OutError);
	}

	// Meshes & Assets
	if (Method == TEXT("mesh.inspect_static"))
	{
		return SynapseMeshAssetOps::InspectStaticMesh(Params, OutError);
	}
	if (Method == TEXT("mesh.edit_static"))
	{
		return SynapseMeshAssetOps::EditStaticMesh(Params, OutError);
	}
	if (Method == TEXT("mesh.inspect_skeletal"))
	{
		return SynapseMeshAssetOps::InspectSkeletalMesh(Params, OutError);
	}
	if (Method == TEXT("mesh.edit_skeletal"))
	{
		return SynapseMeshAssetOps::EditSkeletalMesh(Params, OutError);
	}
	if (Method == TEXT("asset.search"))
	{
		return SynapseMeshAssetOps::SearchAssets(Params, OutError);
	}
	if (Method == TEXT("asset.get_properties"))
	{
		return SynapseMeshAssetOps::GetObjectProperties(Params, OutError);
	}
	if (Method == TEXT("asset.set_property"))
	{
		return SynapseMeshAssetOps::SetObjectProperty(Params, OutError);
	}

	// Shared Cross-Agent Memory
	if (Method == TEXT("memory.read"))
	{
		return FSynapseMemoryStore::Get().ReadMemory();
	}
	if (Method == TEXT("memory.write"))
	{
		return FSynapseMemoryStore::Get().WriteMemory(Params, OutError);
	}
	if (Method == TEXT("memory.search"))
	{
		FString Query;
		if (Params.IsValid())
		{
			Params->TryGetStringField(TEXT("query"), Query);
		}
		return FSynapseMemoryStore::Get().SearchMemory(Query);
	}
	if (Method == TEXT("memory.clear"))
	{
		return FSynapseMemoryStore::Get().ClearMemory();
	}

	OutError = FString::Printf(TEXT("Unknown RPC method: %s"), *Method);
	return nullptr;
}
