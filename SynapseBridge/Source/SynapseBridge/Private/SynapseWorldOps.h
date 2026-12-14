// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

namespace SynapseWorldOps
{
	TSharedPtr<FJsonObject> InspectWorld(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	TSharedPtr<FJsonObject> SpawnActor(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	TSharedPtr<FJsonObject> EditActor(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	TSharedPtr<FJsonObject> DeleteActor(const TSharedPtr<FJsonObject>& Params, FString& OutError);
}
