// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

namespace SynapseAnimOps
{
	TSharedPtr<FJsonObject> CreateAnimBlueprint(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	TSharedPtr<FJsonObject> InspectAnimBlueprint(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	TSharedPtr<FJsonObject> AddStateMachine(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	TSharedPtr<FJsonObject> SetupMotionMatching(const TSharedPtr<FJsonObject>& Params, FString& OutError);
}
