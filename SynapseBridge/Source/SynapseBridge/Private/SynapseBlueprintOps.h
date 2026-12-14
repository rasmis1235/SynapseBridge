// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

class UBlueprint;
class UEdGraph;

namespace SynapseBlueprintOps
{
	TSharedPtr<FJsonObject> CreateBlueprint(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	TSharedPtr<FJsonObject> InspectBlueprint(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	TSharedPtr<FJsonObject> ModifyBlueprint(const TSharedPtr<FJsonObject>& Params, FString& OutError);

	// Shared helpers reused by SynapseAnimOps
	UBlueprint* LoadBlueprintAsset(const FString& AssetPath, FString& OutError);
	UClass* ResolveClassByName(const FString& ClassNameOrPath);
	TSharedPtr<FJsonObject> SerializeGraphRecursive(
		UEdGraph* Graph,
		TSet<UEdGraph*>& VisitedGraphs,
		int32 Depth,
		int32 MaxDepth,
		bool bIncludeSubgraphs,
		bool bIncludeMacros);
	TSharedPtr<FJsonObject> AddCommentBoxToGraph(
		UEdGraph* Graph,
		const FString& Text,
		const TArray<FString>& TargetNodeIds,
		const TSharedPtr<FJsonObject>& ExplicitBounds,
		const FLinearColor& Color,
		FString& OutError);
	TSharedPtr<FJsonObject> CompileAndSummarizeBlueprint(UBlueprint* Blueprint, bool bSaveAsset);
}
