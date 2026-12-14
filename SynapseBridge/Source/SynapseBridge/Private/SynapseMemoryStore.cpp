// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.

#include "SynapseMemoryStore.h"
#include "SynapseBridgeJson.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

FSynapseMemoryStore& FSynapseMemoryStore::Get()
{
	static FSynapseMemoryStore Instance;
	return Instance;
}

void FSynapseMemoryStore::InitializePaths()
{
	FScopeLock Lock(&Mutex);
	const FString BaseDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SynapseBridge"));
	IFileManager::Get().MakeDirectory(*BaseDir, true);
	JsonFilePath = FPaths::Combine(BaseDir, TEXT("memory.json"));
	MarkdownFilePath = FPaths::Combine(BaseDir, TEXT("AGENT_MEMORY.md"));
}

TSharedPtr<FJsonObject> FSynapseMemoryStore::LoadUnsafe()
{
	if (JsonFilePath.IsEmpty())
	{
		InitializePaths();
	}

	FString Raw;
	if (FFileHelper::LoadFileToString(Raw, *JsonFilePath))
	{
		if (TSharedPtr<FJsonObject> Parsed = SynapseJson::ParseObject(Raw))
		{
			return Parsed;
		}
	}

	TSharedPtr<FJsonObject> Fresh = MakeShared<FJsonObject>();
	Fresh->SetStringField(TEXT("project"), FApp::GetProjectName());
	Fresh->SetStringField(TEXT("engineVersion"), FEngineVersion::Current().ToString());
	Fresh->SetStringField(TEXT("activeGoal"), TEXT(""));
	Fresh->SetStringField(TEXT("lastAgent"), TEXT(""));
	Fresh->SetStringField(TEXT("updatedAt"), FDateTime::UtcNow().ToIso8601());
	Fresh->SetArrayField(TEXT("completedTasks"), {});
	Fresh->SetArrayField(TEXT("pendingTasks"), {});
	Fresh->SetArrayField(TEXT("activeAssets"), {});
	Fresh->SetArrayField(TEXT("decisions"), {});
	Fresh->SetArrayField(TEXT("history"), {});
	Fresh->SetObjectField(TEXT("kvNotes"), MakeShared<FJsonObject>());
	return Fresh;
}

bool FSynapseMemoryStore::SaveUnsafe(const TSharedPtr<FJsonObject>& Root)
{
	if (!Root.IsValid())
	{
		return false;
	}
	Root->SetStringField(TEXT("updatedAt"), FDateTime::UtcNow().ToIso8601());
	const FString Out = SynapseJson::Serialize(Root, true);
	const bool bOk = FFileHelper::SaveStringToFile(Out, *JsonFilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	if (bOk)
	{
		WriteMarkdownMirrorUnsafe(Root);
	}
	return bOk;
}

void FSynapseMemoryStore::WriteMarkdownMirrorUnsafe(const TSharedPtr<FJsonObject>& Root)
{
	TArray<FString> Lines;
	Lines.Add(FString::Printf(TEXT("# SynapseBridge Shared Project Memory (%s)"), *FString(FApp::GetProjectName())));
	Lines.Add(TEXT(""));
	Lines.Add(FString::Printf(TEXT("- **Updated (UTC):** %s"), *Root->GetStringField(TEXT("updatedAt"))));
	Lines.Add(FString::Printf(TEXT("- **Last Agent:** %s"), *Root->GetStringField(TEXT("lastAgent"))));
	Lines.Add(FString::Printf(TEXT("- **Active Goal:** %s"), *Root->GetStringField(TEXT("activeGoal"))));
	Lines.Add(TEXT(""));

	auto DumpArray = [&Lines, &Root](const TCHAR* Field, const TCHAR* Heading)
	{
		Lines.Add(FString::Printf(TEXT("## %s"), Heading));
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (Root->TryGetArrayField(Field, Arr) && Arr && Arr->Num() > 0)
		{
			for (const TSharedPtr<FJsonValue>& Val : *Arr)
			{
				Lines.Add(FString::Printf(TEXT("- %s"), *Val->AsString()));
			}
		}
		else
		{
			Lines.Add(TEXT("- _None_"));
		}
		Lines.Add(TEXT(""));
	};

	DumpArray(TEXT("completedTasks"), TEXT("Completed Tasks"));
	DumpArray(TEXT("pendingTasks"), TEXT("Pending Tasks"));
	DumpArray(TEXT("activeAssets"), TEXT("Touched Assets"));
	DumpArray(TEXT("decisions"), TEXT("Architecture Decisions"));

	Lines.Add(TEXT("## Recent Agent Handoff History"));
	const TArray<TSharedPtr<FJsonValue>>* Hist = nullptr;
	if (Root->TryGetArrayField(TEXT("history"), Hist) && Hist)
	{
		const int32 StartIdx = FMath::Max(0, Hist->Num() - 25);
		for (int32 i = StartIdx; i < Hist->Num(); ++i)
		{
			const TSharedPtr<FJsonObject> Item = (*Hist)[i]->AsObject();
			if (Item.IsValid())
			{
				Lines.Add(FString::Printf(
					TEXT("- [%s] **%s** `%s`: %s"),
					*Item->GetStringField(TEXT("timestamp")),
					*Item->GetStringField(TEXT("agent")),
					*Item->GetStringField(TEXT("action")),
					*Item->GetStringField(TEXT("summary"))));
			}
		}
	}

	FFileHelper::SaveStringToFile(FString::Join(Lines, TEXT("\n")), *MarkdownFilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

TSharedPtr<FJsonObject> FSynapseMemoryStore::ReadMemory()
{
	FScopeLock Lock(&Mutex);
	TSharedPtr<FJsonObject> Root = LoadUnsafe();
	Root->SetStringField(TEXT("memoryFile"), JsonFilePath);
	Root->SetStringField(TEXT("markdownFile"), MarkdownFilePath);
	return Root;
}

TSharedPtr<FJsonObject> FSynapseMemoryStore::WriteMemory(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	if (!Params.IsValid())
	{
		OutError = TEXT("Params object is required.");
		return nullptr;
	}

	FScopeLock Lock(&Mutex);
	TSharedPtr<FJsonObject> Root = LoadUnsafe();

	FString StrVal;
	if (Params->TryGetStringField(TEXT("agent"), StrVal))
	{
		Root->SetStringField(TEXT("lastAgent"), StrVal);
	}
	if (Params->TryGetStringField(TEXT("activeGoal"), StrVal))
	{
		Root->SetStringField(TEXT("activeGoal"), StrVal);
	}

	const bool bMerge = !Params->HasField(TEXT("merge")) || Params->GetBoolField(TEXT("merge"));
	auto UpdateList = [&Params, &Root, bMerge](const TCHAR* Field)
	{
		const TArray<TSharedPtr<FJsonValue>>* Incoming = nullptr;
		if (!Params->TryGetArrayField(Field, Incoming) || !Incoming)
		{
			return;
		}
		TArray<TSharedPtr<FJsonValue>> Combined;
		TSet<FString> Seen;
		if (bMerge)
		{
			const TArray<TSharedPtr<FJsonValue>>* Existing = nullptr;
			if (Root->TryGetArrayField(Field, Existing) && Existing)
			{
				for (const auto& V : *Existing)
				{
					const FString S = V->AsString();
					if (!Seen.Contains(S))
					{
						Seen.Add(S);
						Combined.Add(V);
					}
				}
			}
		}
		for (const auto& V : *Incoming)
		{
			const FString S = V->AsString();
			if (!Seen.Contains(S))
			{
				Seen.Add(S);
				Combined.Add(MakeShared<FJsonValueString>(S));
			}
		}
		Root->SetArrayField(Field, Combined);
	};

	UpdateList(TEXT("completedTasks"));
	UpdateList(TEXT("pendingTasks"));
	UpdateList(TEXT("activeAssets"));
	UpdateList(TEXT("decisions"));

	const TSharedPtr<FJsonObject>* NotesObj = nullptr;
	if (Params->TryGetObjectField(TEXT("kvNotes"), NotesObj) && NotesObj && NotesObj->IsValid())
	{
		TSharedPtr<FJsonObject> ExistingNotes = Root->GetObjectField(TEXT("kvNotes"));
		if (!ExistingNotes.IsValid() || !bMerge)
		{
			ExistingNotes = MakeShared<FJsonObject>();
		}
		for (const auto& Pair : (*NotesObj)->Values)
		{
			ExistingNotes->SetField(Pair.Key, Pair.Value);
		}
		Root->SetObjectField(TEXT("kvNotes"), ExistingNotes);
	}

	FString Summary;
	if (Params->TryGetStringField(TEXT("summary"), Summary) && !Summary.IsEmpty())
	{
		const TArray<TSharedPtr<FJsonValue>>* HistPtr = nullptr;
		TArray<TSharedPtr<FJsonValue>> Hist;
		if (Root->TryGetArrayField(TEXT("history"), HistPtr) && HistPtr)
		{
			Hist = *HistPtr;
		}
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("timestamp"), FDateTime::UtcNow().ToIso8601());
		Entry->SetStringField(TEXT("agent"), Root->GetStringField(TEXT("lastAgent")));
		Entry->SetStringField(TEXT("action"), TEXT("memory.write"));
		Entry->SetStringField(TEXT("summary"), Summary);
		Hist.Add(MakeShared<FJsonValueObject>(Entry));
		while (Hist.Num() > 200)
		{
			Hist.RemoveAt(0);
		}
		Root->SetArrayField(TEXT("history"), Hist);
	}

	if (!SaveUnsafe(Root))
	{
		OutError = TEXT("Failed to save memory.json");
		return nullptr;
	}
	return ReadMemory();
}

TSharedPtr<FJsonObject> FSynapseMemoryStore::AppendEvent(const FString& AgentName, const FString& Action, const FString& Summary, const TArray<FString>& Assets)
{
	FScopeLock Lock(&Mutex);
	TSharedPtr<FJsonObject> Root = LoadUnsafe();
	if (!AgentName.IsEmpty())
	{
		Root->SetStringField(TEXT("lastAgent"), AgentName);
	}

	const TArray<TSharedPtr<FJsonValue>>* HistPtr = nullptr;
	TArray<TSharedPtr<FJsonValue>> Hist;
	if (Root->TryGetArrayField(TEXT("history"), HistPtr) && HistPtr)
	{
		Hist = *HistPtr;
	}
	TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
	Entry->SetStringField(TEXT("timestamp"), FDateTime::UtcNow().ToIso8601());
	Entry->SetStringField(TEXT("agent"), AgentName.IsEmpty() ? TEXT("ue5-editor") : AgentName);
	Entry->SetStringField(TEXT("action"), Action);
	Entry->SetStringField(TEXT("summary"), Summary);
	Hist.Add(MakeShared<FJsonValueObject>(Entry));
	while (Hist.Num() > 200)
	{
		Hist.RemoveAt(0);
	}
	Root->SetArrayField(TEXT("history"), Hist);

	if (Assets.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> ActiveAssets;
		TSet<FString> Seen;
		const TArray<TSharedPtr<FJsonValue>>* ExistingPtr = nullptr;
		if (Root->TryGetArrayField(TEXT("activeAssets"), ExistingPtr) && ExistingPtr)
		{
			for (const auto& V : *ExistingPtr)
			{
				Seen.Add(V->AsString());
				ActiveAssets.Add(V);
			}
		}
		for (const FString& Asset : Assets)
		{
			if (!Asset.IsEmpty() && !Seen.Contains(Asset))
			{
				Seen.Add(Asset);
				ActiveAssets.Add(MakeShared<FJsonValueString>(Asset));
			}
		}
		Root->SetArrayField(TEXT("activeAssets"), ActiveAssets);
	}

	SaveUnsafe(Root);
	return Root;
}

TSharedPtr<FJsonObject> FSynapseMemoryStore::SearchMemory(const FString& Query)
{
	FScopeLock Lock(&Mutex);
	TSharedPtr<FJsonObject> Root = LoadUnsafe();
	TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("query"), Query);

	TArray<TSharedPtr<FJsonValue>> Matches;
	auto CheckArray = [&Matches, &Root, &Query](const TCHAR* Field)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (Root->TryGetArrayField(Field, Arr) && Arr)
		{
			for (const auto& Val : *Arr)
			{
				const FString S = Val->AsString();
				if (Query.IsEmpty() || S.Contains(Query, ESearchCase::IgnoreCase))
				{
					TSharedPtr<FJsonObject> Hit = MakeShared<FJsonObject>();
					Hit->SetStringField(TEXT("section"), Field);
					Hit->SetStringField(TEXT("text"), S);
					Matches.Add(MakeShared<FJsonValueObject>(Hit));
				}
			}
		}
	};

	CheckArray(TEXT("completedTasks"));
	CheckArray(TEXT("pendingTasks"));
	CheckArray(TEXT("activeAssets"));
	CheckArray(TEXT("decisions"));

	const TArray<TSharedPtr<FJsonValue>>* Hist = nullptr;
	if (Root->TryGetArrayField(TEXT("history"), Hist) && Hist)
	{
		for (const auto& Val : *Hist)
		{
			const TSharedPtr<FJsonObject> Obj = Val->AsObject();
			if (!Obj.IsValid())
			{
				continue;
			}
			const FString Combined = Obj->GetStringField(TEXT("action")) + TEXT(" ") + Obj->GetStringField(TEXT("summary"));
			if (Query.IsEmpty() || Combined.Contains(Query, ESearchCase::IgnoreCase))
			{
				TSharedPtr<FJsonObject> Hit = MakeShared<FJsonObject>();
				Hit->SetStringField(TEXT("section"), TEXT("history"));
				Hit->SetObjectField(TEXT("entry"), Obj);
				Matches.Add(MakeShared<FJsonValueObject>(Hit));
			}
		}
	}

	Out->SetArrayField(TEXT("matches"), Matches);
	Out->SetNumberField(TEXT("count"), Matches.Num());
	return Out;
}

TSharedPtr<FJsonObject> FSynapseMemoryStore::ClearMemory()
{
	FScopeLock Lock(&Mutex);
	IFileManager::Get().Delete(*JsonFilePath);
	TSharedPtr<FJsonObject> Fresh = LoadUnsafe();
	SaveUnsafe(Fresh);
	return Fresh;
}
