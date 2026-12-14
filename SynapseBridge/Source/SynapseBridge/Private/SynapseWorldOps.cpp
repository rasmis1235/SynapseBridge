// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.

#include "SynapseWorldOps.h"
#include "SynapseBlueprintOps.h"
#include "SynapseBridgeJson.h"
#include "SynapseMemoryStore.h"

#include "Components/ActorComponent.h"
#include "Components/LightComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/Level.h"
#include "Engine/LevelStreaming.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "ScopedTransaction.h"
#include "WorldPartition/WorldPartition.h"

namespace
{
	UWorld* GetEditorWorld(FString& OutError)
	{
		if (!GEditor)
		{
			OutError = TEXT("GEditor is unavailable.");
			return nullptr;
		}
		UWorld* World = GEditor->GetEditorWorldContext().World();
		if (!World)
		{
			OutError = TEXT("No active editor UWorld found.");
			return nullptr;
		}
		return World;
	}

	AActor* FindActorByIdentifier(UWorld* World, const FString& Identifier)
	{
		if (!World || Identifier.IsEmpty())
		{
			return nullptr;
		}
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Actor = *It;
			if (!IsValid(Actor))
			{
				continue;
			}
			if (Actor->GetActorLabel().Equals(Identifier, ESearchCase::IgnoreCase) ||
				Actor->GetName().Equals(Identifier, ESearchCase::IgnoreCase) ||
				Actor->GetPathName().Equals(Identifier, ESearchCase::IgnoreCase))
			{
				return Actor;
			}
		}
		return nullptr;
	}

	TSharedPtr<FJsonObject> SerializeActor(AActor* Actor, bool bIncludeComponents)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("name"), Actor->GetName());
		Obj->SetStringField(TEXT("label"), Actor->GetActorLabel());
		Obj->SetStringField(TEXT("class"), Actor->GetClass()->GetPathName());
		Obj->SetStringField(TEXT("folder"), Actor->GetFolderPath().ToString());
		Obj->SetObjectField(TEXT("transform"), SynapseJson::TransformToJson(Actor->GetActorTransform()));

		TArray<TSharedPtr<FJsonValue>> TagsArr;
		for (const FName& Tag : Actor->Tags)
		{
			TagsArr.Add(MakeShared<FJsonValueString>(Tag.ToString()));
		}
		Obj->SetArrayField(TEXT("tags"), TagsArr);

		if (bIncludeComponents)
		{
			TArray<TSharedPtr<FJsonValue>> CompsArr;
			TInlineComponentArray<UActorComponent*> Components(Actor);
			for (UActorComponent* Comp : Components)
			{
				if (!Comp)
				{
					continue;
				}
				TSharedPtr<FJsonObject> CObj = MakeShared<FJsonObject>();
				CObj->SetStringField(TEXT("name"), Comp->GetName());
				CObj->SetStringField(TEXT("class"), Comp->GetClass()->GetName());

				if (UStaticMeshComponent* SMC = Cast<UStaticMeshComponent>(Comp))
				{
					CObj->SetStringField(TEXT("staticMesh"), SMC->GetStaticMesh() ? SMC->GetStaticMesh()->GetPathName() : TEXT(""));
					CObj->SetStringField(TEXT("mobility"), UEnum::GetValueAsString(SMC->Mobility.GetValue()));
				}
				else if (USkeletalMeshComponent* SKC = Cast<USkeletalMeshComponent>(Comp))
				{
					CObj->SetStringField(TEXT("skeletalMesh"), SKC->GetSkeletalMeshAsset() ? SKC->GetSkeletalMeshAsset()->GetPathName() : TEXT(""));
				}
				else if (ULightComponent* LC = Cast<ULightComponent>(Comp))
				{
					CObj->SetNumberField(TEXT("intensity"), LC->Intensity);
					CObj->SetBoolField(TEXT("castShadows"), LC->CastShadows);
				}

				if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Comp))
				{
					CObj->SetStringField(TEXT("collisionProfile"), Prim->GetCollisionProfileName().ToString());
				}
				CompsArr.Add(MakeShared<FJsonValueObject>(CObj));
			}
			Obj->SetArrayField(TEXT("components"), CompsArr);
		}
		return Obj;
	}
}

TSharedPtr<FJsonObject> SynapseWorldOps::InspectWorld(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	UWorld* World = GetEditorWorld(OutError);
	if (!World)
	{
		return nullptr;
	}

	FString ClassFilter, LabelFilter, TagFilter;
	int32 Offset = 0, Limit = 200;
	bool bIncludeComponents = true;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("classFilter"), ClassFilter);
		Params->TryGetStringField(TEXT("labelFilter"), LabelFilter);
		Params->TryGetStringField(TEXT("tagFilter"), TagFilter);
		double RawOffset = 0.0, RawLimit = 200.0;
		if (Params->TryGetNumberField(TEXT("offset"), RawOffset))
		{
			Offset = FMath::Max(0, static_cast<int32>(RawOffset));
		}
		if (Params->TryGetNumberField(TEXT("limit"), RawLimit))
		{
			Limit = FMath::Clamp(static_cast<int32>(RawLimit), 1, 1000);
		}
		if (Params->HasField(TEXT("includeComponents")))
		{
			bIncludeComponents = Params->GetBoolField(TEXT("includeComponents"));
		}
	}

	TMap<FString, int32> ClassCounts;
	TArray<TSharedPtr<FJsonValue>> MatchedActors;
	int32 TotalActors = 0;
	int32 MatchedCount = 0;

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor))
		{
			continue;
		}
		++TotalActors;
		const FString ClassName = Actor->GetClass()->GetName();
		ClassCounts.FindOrAdd(ClassName) += 1;

		if (!ClassFilter.IsEmpty() && !ClassName.Contains(ClassFilter, ESearchCase::IgnoreCase))
		{
			continue;
		}
		if (!LabelFilter.IsEmpty() && !Actor->GetActorLabel().Contains(LabelFilter, ESearchCase::IgnoreCase) &&
			!Actor->GetName().Contains(LabelFilter, ESearchCase::IgnoreCase))
		{
			continue;
		}
		if (!TagFilter.IsEmpty() && !Actor->ActorHasTag(FName(*TagFilter)))
		{
			continue;
		}

		if (MatchedCount >= Offset && MatchedActors.Num() < Limit)
		{
			MatchedActors.Add(MakeShared<FJsonValueObject>(SerializeActor(Actor, bIncludeComponents)));
		}
		++MatchedCount;
	}

	TSharedPtr<FJsonObject> SummaryObj = MakeShared<FJsonObject>();
	for (const auto& Pair : ClassCounts)
	{
		SummaryObj->SetNumberField(Pair.Key, Pair.Value);
	}

	TArray<TSharedPtr<FJsonValue>> StreamingLevels;
	for (ULevelStreaming* LS : World->GetStreamingLevels())
	{
		if (LS)
		{
			TSharedPtr<FJsonObject> LObj = MakeShared<FJsonObject>();
			LObj->SetStringField(TEXT("packageName"), LS->GetWorldAssetPackageName());
			LObj->SetBoolField(TEXT("isLoaded"), LS->IsLevelLoaded());
			LObj->SetBoolField(TEXT("isVisible"), LS->IsLevelVisible());
			StreamingLevels.Add(MakeShared<FJsonValueObject>(LObj));
		}
	}

	TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("mapName"), World->GetMapName());
	Out->SetStringField(TEXT("worldPackage"), World->GetOutermost()->GetName());
	Out->SetBoolField(TEXT("isWorldPartition"), World->GetWorldPartition() != nullptr);
	Out->SetNumberField(TEXT("totalActors"), TotalActors);
	Out->SetNumberField(TEXT("matchedActors"), MatchedCount);
	Out->SetNumberField(TEXT("offset"), Offset);
	Out->SetNumberField(TEXT("limit"), Limit);
	Out->SetObjectField(TEXT("classSummary"), SummaryObj);
	Out->SetArrayField(TEXT("streamingLevels"), StreamingLevels);
	Out->SetArrayField(TEXT("actors"), MatchedActors);
	return Out;
}

TSharedPtr<FJsonObject> SynapseWorldOps::SpawnActor(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	UWorld* World = GetEditorWorld(OutError);
	if (!World)
	{
		return nullptr;
	}
	FString ClassNameOrPath;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("actorClass"), ClassNameOrPath))
	{
		OutError = TEXT("Required param: actorClass (e.g. StaticMeshActor, PointLight, or /Game/.../BP_Foo)");
		return nullptr;
	}
	UClass* ActorClass = SynapseBlueprintOps::ResolveClassByName(ClassNameOrPath);
	if (!ActorClass || !ActorClass->IsChildOf(AActor::StaticClass()))
	{
		OutError = FString::Printf(TEXT("Invalid actorClass: %s"), *ClassNameOrPath);
		return nullptr;
	}

	const TSharedPtr<FJsonObject>* LocObj = nullptr;
	const TSharedPtr<FJsonObject>* RotObj = nullptr;
	const TSharedPtr<FJsonObject>* ScaleObj = nullptr;
	Params->TryGetObjectField(TEXT("location"), LocObj);
	Params->TryGetObjectField(TEXT("rotation"), RotObj);
	Params->TryGetObjectField(TEXT("scale"), ScaleObj);

	const FVector Loc = SynapseJson::JsonToVector(LocObj ? *LocObj : nullptr);
	const FRotator Rot = SynapseJson::JsonToRotator(RotObj ? *RotObj : nullptr);
	const FVector Scale = SynapseJson::JsonToVector(ScaleObj ? *ScaleObj : nullptr, FVector::OneVector);

	FScopedTransaction Tx(NSLOCTEXT("SynapseBridge", "SpawnActor", "SynapseBridge Spawn Actor"));
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Spawned = World->SpawnActor<AActor>(ActorClass, Loc, Rot, SpawnParams);
	if (!Spawned)
	{
		OutError = TEXT("World->SpawnActor returned nullptr.");
		return nullptr;
	}
	Spawned->SetActorScale3D(Scale);

	FString Label, Folder;
	if (Params->TryGetStringField(TEXT("label"), Label) && !Label.IsEmpty())
	{
		Spawned->SetActorLabel(Label);
	}
	if (Params->TryGetStringField(TEXT("folder"), Folder) && !Folder.IsEmpty())
	{
		Spawned->SetFolderPath(FName(*Folder));
	}

	FString StaticMeshPath;
	if (Params->TryGetStringField(TEXT("staticMeshPath"), StaticMeshPath) && !StaticMeshPath.IsEmpty())
	{
		if (UStaticMeshComponent* SMC = Spawned->FindComponentByClass<UStaticMeshComponent>())
		{
			if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *StaticMeshPath))
			{
				SMC->SetStaticMesh(Mesh);
			}
		}
	}

	FString AgentName;
	Params->TryGetStringField(TEXT("agent"), AgentName);
	FSynapseMemoryStore::Get().AppendEvent(AgentName, TEXT("world.spawn_actor"), FString::Printf(TEXT("Spawned %s ('%s') in map %s"), *ActorClass->GetName(), *Spawned->GetActorLabel(), *World->GetMapName()), {World->GetOutermost()->GetName()});
	return SerializeActor(Spawned, true);
}

TSharedPtr<FJsonObject> SynapseWorldOps::EditActor(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	UWorld* World = GetEditorWorld(OutError);
	if (!World)
	{
		return nullptr;
	}
	FString ActorId;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("actor"), ActorId))
	{
		OutError = TEXT("Required param: actor (label, name, or path)");
		return nullptr;
	}
	AActor* Actor = FindActorByIdentifier(World, ActorId);
	if (!Actor)
	{
		OutError = FString::Printf(TEXT("Actor not found: %s"), *ActorId);
		return nullptr;
	}

	FScopedTransaction Tx(NSLOCTEXT("SynapseBridge", "EditActor", "SynapseBridge Edit Actor"));
	Actor->Modify();

	const TSharedPtr<FJsonObject>* LocObj = nullptr;
	if (Params->TryGetObjectField(TEXT("location"), LocObj) && LocObj)
	{
		Actor->SetActorLocation(SynapseJson::JsonToVector(*LocObj, Actor->GetActorLocation()));
	}
	const TSharedPtr<FJsonObject>* RotObj = nullptr;
	if (Params->TryGetObjectField(TEXT("rotation"), RotObj) && RotObj)
	{
		Actor->SetActorRotation(SynapseJson::JsonToRotator(*RotObj, Actor->GetActorRotation()));
	}
	const TSharedPtr<FJsonObject>* ScaleObj = nullptr;
	if (Params->TryGetObjectField(TEXT("scale"), ScaleObj) && ScaleObj)
	{
		Actor->SetActorScale3D(SynapseJson::JsonToVector(*ScaleObj, Actor->GetActorScale3D()));
	}

	FString NewLabel, Folder;
	if (Params->TryGetStringField(TEXT("newLabel"), NewLabel) && !NewLabel.IsEmpty())
	{
		Actor->SetActorLabel(NewLabel);
	}
	if (Params->TryGetStringField(TEXT("folder"), Folder))
	{
		Actor->SetFolderPath(FName(*Folder));
	}
	const TArray<TSharedPtr<FJsonValue>>* TagsArr = nullptr;
	if (Params->TryGetArrayField(TEXT("tags"), TagsArr) && TagsArr)
	{
		Actor->Tags.Reset();
		for (const auto& Val : *TagsArr)
		{
			Actor->Tags.Add(FName(*Val->AsString()));
		}
	}

	Actor->MarkPackageDirty();
	FString AgentName;
	Params->TryGetStringField(TEXT("agent"), AgentName);
	FSynapseMemoryStore::Get().AppendEvent(AgentName, TEXT("world.edit_actor"), FString::Printf(TEXT("Edited actor '%s'"), *Actor->GetActorLabel()), {});
	return SerializeActor(Actor, true);
}

TSharedPtr<FJsonObject> SynapseWorldOps::DeleteActor(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	UWorld* World = GetEditorWorld(OutError);
	if (!World)
	{
		return nullptr;
	}
	FString ActorId;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("actor"), ActorId))
	{
		OutError = TEXT("Required param: actor");
		return nullptr;
	}
	AActor* Actor = FindActorByIdentifier(World, ActorId);
	if (!Actor)
	{
		OutError = FString::Printf(TEXT("Actor not found: %s"), *ActorId);
		return nullptr;
	}

	const FString Label = Actor->GetActorLabel();
	FScopedTransaction Tx(NSLOCTEXT("SynapseBridge", "DeleteActor", "SynapseBridge Delete Actor"));
	const bool bDestroyed = World->EditorDestroyActor(Actor, true);

	TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("deleted"), bDestroyed);
	Out->SetStringField(TEXT("label"), Label);

	FString AgentName;
	Params->TryGetStringField(TEXT("agent"), AgentName);
	FSynapseMemoryStore::Get().AppendEvent(AgentName, TEXT("world.delete_actor"), FString::Printf(TEXT("Deleted actor '%s'"), *Label), {});
	return Out;
}
