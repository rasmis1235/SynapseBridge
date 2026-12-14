// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

namespace SynapseMeshAssetOps
{
	TSharedPtr<FJsonObject> InspectStaticMesh(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	TSharedPtr<FJsonObject> EditStaticMesh(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	TSharedPtr<FJsonObject> InspectSkeletalMesh(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	TSharedPtr<FJsonObject> EditSkeletalMesh(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	TSharedPtr<FJsonObject> SearchAssets(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	TSharedPtr<FJsonObject> GetObjectProperties(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	TSharedPtr<FJsonObject> SetObjectProperty(const TSharedPtr<FJsonObject>& Params, FString& OutError);
}
