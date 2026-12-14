// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

class FSynapseMemoryStore
{
public:
	static FSynapseMemoryStore& Get();

	void InitializePaths();

	TSharedPtr<FJsonObject> ReadMemory();
	TSharedPtr<FJsonObject> WriteMemory(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	TSharedPtr<FJsonObject> AppendEvent(const FString& AgentName, const FString& Action, const FString& Summary, const TArray<FString>& Assets);
	TSharedPtr<FJsonObject> SearchMemory(const FString& Query);
	TSharedPtr<FJsonObject> ClearMemory();

private:
	TSharedPtr<FJsonObject> LoadUnsafe();
	bool SaveUnsafe(const TSharedPtr<FJsonObject>& Root);
	void WriteMarkdownMirrorUnsafe(const TSharedPtr<FJsonObject>& Root);

	FCriticalSection Mutex;
	FString JsonFilePath;
	FString MarkdownFilePath;
};
