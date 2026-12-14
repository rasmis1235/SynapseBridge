// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.

#pragma once

#include "CoreMinimal.h"
#include "EditorSubsystem.h"
#include "HttpRouteHandle.h"
#include "HttpResultCallback.h"
#include "SynapseBridgeSubsystem.generated.h"

class FJsonObject;
class IHttpRouter;
struct FHttpServerRequest;

UCLASS()
class SYNAPSEBRIDGE_API USynapseBridgeSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintPure, Category = "SynapseBridge")
	int32 GetBoundPort() const { return BoundPort; }

	UFUNCTION(BlueprintPure, Category = "SynapseBridge")
	FString GetEndpointFilePath() const { return EndpointFilePath; }

private:
	bool StartHttpBridge();
	void StopHttpBridge();
	void WriteEndpointDiscoveryFile();
	void RemoveEndpointDiscoveryFile();

	bool HandleHealthRequest(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete);
	bool HandleRpcRequest(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete);
	bool IsAuthorized(const FHttpServerRequest& Request) const;

	TSharedPtr<FJsonObject> DispatchMethod(const FString& Method, const TSharedPtr<FJsonObject>& Params, FString& OutError);

	TSharedPtr<IHttpRouter> HttpRouter;
	FHttpRouteHandle HealthRouteHandle;
	FHttpRouteHandle RpcRouteHandle;

	int32 BoundPort = 0;
	FString SessionToken;
	FString EndpointFilePath;
	FString GlobalDiscoveryFilePath;
};
