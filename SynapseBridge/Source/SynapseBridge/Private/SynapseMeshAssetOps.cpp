// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.

#include "SynapseMeshAssetOps.h"
#include "SynapseBridgeJson.h"
#include "SynapseMemoryStore.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/ARFilter.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/StaticMesh.h"
#include "Animation/MorphTarget.h"
#include "Animation/Skeleton.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "StaticMeshResources.h"
#include "ScopedTransaction.h"

namespace
{
	FString EnsureDotPath(const FString& Raw)
	{
		const FString Trimmed = Raw.TrimStartAndEnd();
		if (Trimmed.Contains(TEXT(".")))
		{
			return Trimmed;
		}
		const FString AssetName = FPackageName::GetLongPackageAssetName(Trimmed);
		return AssetName.IsEmpty() ? Trimmed : FString::Printf(TEXT("%s.%s"), *Trimmed, *AssetName);
	}
}

TSharedPtr<FJsonObject> SynapseMeshAssetOps::InspectStaticMesh(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	FString AssetPath;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("assetPath"), AssetPath))
	{
		OutError = TEXT("Required param: assetPath");
		return nullptr;
	}
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *EnsureDotPath(AssetPath));
	if (!Mesh)
	{
		OutError = FString::Printf(TEXT("StaticMesh not found: %s"), *AssetPath);
		return nullptr;
	}

	TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("assetPath"), Mesh->GetPathName());
	Out->SetNumberField(TEXT("lightMapResolution"), Mesh->GetLightMapResolution());
	Out->SetNumberField(TEXT("numSourceModels"), Mesh->GetNumSourceModels());
	Out->SetNumberField(TEXT("numLODs"), Mesh->GetNumLODs());

	const FMeshNaniteSettings& Nanite = Mesh->GetNaniteSettings();
	Out->SetBoolField(TEXT("naniteEnabled"), Nanite.bEnabled);

	const FBoxSphereBounds Bounds = Mesh->GetBounds();
	Out->SetObjectField(TEXT("boundsOrigin"), SynapseJson::VectorToJson(Bounds.Origin));
	Out->SetObjectField(TEXT("boundsExtent"), SynapseJson::VectorToJson(Bounds.BoxExtent));
	Out->SetNumberField(TEXT("boundsRadius"), Bounds.SphereRadius);

	if (UBodySetup* Body = Mesh->GetBodySetup())
	{
		Out->SetStringField(TEXT("collisionTraceFlag"), UEnum::GetValueAsString(Body->CollisionTraceFlag.GetValue()));
		Out->SetNumberField(TEXT("simpleCollisionPrimitives"), Body->AggGeom.GetElementCount());
	}

	TArray<TSharedPtr<FJsonValue>> LodArr;
	if (FStaticMeshRenderData* RD = Mesh->GetRenderData())
	{
		for (int32 i = 0; i < RD->LODResources.Num(); ++i)
		{
			const FStaticMeshLODResources& LOD = RD->LODResources[i];
			TSharedPtr<FJsonObject> LObj = MakeShared<FJsonObject>();
			LObj->SetNumberField(TEXT("lodIndex"), i);
			LObj->SetNumberField(TEXT("triangles"), LOD.GetNumTriangles());
			LObj->SetNumberField(TEXT("vertices"), LOD.GetNumVertices());
			LObj->SetNumberField(TEXT("sections"), LOD.Sections.Num());
			LodArr.Add(MakeShared<FJsonValueObject>(LObj));
		}
	}
	Out->SetArrayField(TEXT("lods"), LodArr);

	TArray<TSharedPtr<FJsonValue>> MatArr;
	const TArray<FStaticMaterial>& Mats = Mesh->GetStaticMaterials();
	for (int32 i = 0; i < Mats.Num(); ++i)
	{
		TSharedPtr<FJsonObject> MObj = MakeShared<FJsonObject>();
		MObj->SetNumberField(TEXT("slotIndex"), i);
		MObj->SetStringField(TEXT("slotName"), Mats[i].MaterialSlotName.ToString());
		MObj->SetStringField(TEXT("materialPath"), Mats[i].MaterialInterface ? Mats[i].MaterialInterface->GetPathName() : TEXT(""));
		MatArr.Add(MakeShared<FJsonValueObject>(MObj));
	}
	Out->SetArrayField(TEXT("materials"), MatArr);
	return Out;
}

TSharedPtr<FJsonObject> SynapseMeshAssetOps::EditStaticMesh(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	FString AssetPath;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("assetPath"), AssetPath))
	{
		OutError = TEXT("Required param: assetPath");
		return nullptr;
	}
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *EnsureDotPath(AssetPath));
	if (!Mesh)
	{
		OutError = FString::Printf(TEXT("StaticMesh not found: %s"), *AssetPath);
		return nullptr;
	}

	FScopedTransaction Tx(NSLOCTEXT("SynapseBridge", "EditStaticMesh", "SynapseBridge Edit StaticMesh"));
	Mesh->Modify();

	if (Params->HasField(TEXT("naniteEnabled")))
	{
		FMeshNaniteSettings Nanite = Mesh->GetNaniteSettings();
		Nanite.bEnabled = Params->GetBoolField(TEXT("naniteEnabled"));
		Mesh->SetNaniteSettings(Nanite);
		Mesh->NotifyNaniteSettingsChanged();
	}

	double Lmr = 0.0;
	if (Params->TryGetNumberField(TEXT("lightMapResolution"), Lmr))
	{
		Mesh->SetLightMapResolution(FMath::Max(4, static_cast<int32>(Lmr)));
	}

	FString CollisionFlagStr;
	if (Params->TryGetStringField(TEXT("collisionTraceFlag"), CollisionFlagStr))
	{
		if (UBodySetup* Body = Mesh->GetBodySetup())
		{
			Body->Modify();
			if (CollisionFlagStr.Contains(TEXT("UseComplexAsSimple"), ESearchCase::IgnoreCase))
			{
				Body->CollisionTraceFlag = CTF_UseComplexAsSimple;
			}
			else if (CollisionFlagStr.Contains(TEXT("UseSimpleAsComplex"), ESearchCase::IgnoreCase))
			{
				Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;
			}
			else if (CollisionFlagStr.Contains(TEXT("UseSimpleAndComplex"), ESearchCase::IgnoreCase))
			{
				Body->CollisionTraceFlag = CTF_UseSimpleAndComplex;
			}
			else
			{
				Body->CollisionTraceFlag = CTF_UseDefault;
			}
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* MatUpdates = nullptr;
	if (Params->TryGetArrayField(TEXT("materials"), MatUpdates) && MatUpdates)
	{
		TArray<FStaticMaterial>& Mats = Mesh->GetStaticMaterials();
		for (const auto& Val : *MatUpdates)
		{
			TSharedPtr<FJsonObject> MObj = Val->AsObject();
			if (!MObj.IsValid())
			{
				continue;
			}
			double SlotIdxDouble = -1.0;
			FString MatPath;
			if (MObj->TryGetNumberField(TEXT("slotIndex"), SlotIdxDouble) && MObj->TryGetStringField(TEXT("materialPath"), MatPath))
			{
				const int32 SlotIdx = static_cast<int32>(SlotIdxDouble);
				if (Mats.IsValidIndex(SlotIdx))
				{
					Mats[SlotIdx].MaterialInterface = LoadObject<UMaterialInterface>(nullptr, *EnsureDotPath(MatPath));
				}
			}
		}
	}

	Mesh->Build(true);
	Mesh->PostEditChange();
	Mesh->MarkPackageDirty();

	FString AgentName;
	Params->TryGetStringField(TEXT("agent"), AgentName);
	FSynapseMemoryStore::Get().AppendEvent(AgentName, TEXT("mesh.edit_static"), FString::Printf(TEXT("Updated StaticMesh %s"), *Mesh->GetName()), {Mesh->GetPathName()});
	return InspectStaticMesh(Params, OutError);
}

TSharedPtr<FJsonObject> SynapseMeshAssetOps::InspectSkeletalMesh(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	FString AssetPath;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("assetPath"), AssetPath))
	{
		OutError = TEXT("Required param: assetPath");
		return nullptr;
	}
	USkeletalMesh* SkelMesh = LoadObject<USkeletalMesh>(nullptr, *EnsureDotPath(AssetPath));
	if (!SkelMesh)
	{
		OutError = FString::Printf(TEXT("SkeletalMesh not found: %s"), *AssetPath);
		return nullptr;
	}

	TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("assetPath"), SkelMesh->GetPathName());
	Out->SetStringField(TEXT("skeleton"), SkelMesh->GetSkeleton() ? SkelMesh->GetSkeleton()->GetPathName() : TEXT(""));
	Out->SetStringField(TEXT("physicsAsset"), SkelMesh->GetPhysicsAsset() ? SkelMesh->GetPhysicsAsset()->GetPathName() : TEXT(""));

	// Bones
	TArray<TSharedPtr<FJsonValue>> BonesArr;
	const FReferenceSkeleton& RefSkel = SkelMesh->GetRefSkeleton();
	for (int32 i = 0; i < RefSkel.GetRawBoneNum(); ++i)
	{
		TSharedPtr<FJsonObject> BObj = MakeShared<FJsonObject>();
		BObj->SetNumberField(TEXT("index"), i);
		BObj->SetStringField(TEXT("name"), RefSkel.GetBoneName(i).ToString());
		BObj->SetNumberField(TEXT("parentIndex"), RefSkel.GetParentIndex(i));
		BonesArr.Add(MakeShared<FJsonValueObject>(BObj));
	}
	Out->SetArrayField(TEXT("bones"), BonesArr);

	// Sockets
	TArray<TSharedPtr<FJsonValue>> SocketsArr;
	for (int32 i = 0; i < SkelMesh->NumSockets(); ++i)
	{
		if (USkeletalMeshSocket* S = SkelMesh->GetSocketByIndex(i))
		{
			TSharedPtr<FJsonObject> SObj = MakeShared<FJsonObject>();
			SObj->SetStringField(TEXT("name"), S->SocketName.ToString());
			SObj->SetStringField(TEXT("boneName"), S->BoneName.ToString());
			SObj->SetObjectField(TEXT("relativeLocation"), SynapseJson::VectorToJson(S->RelativeLocation));
			SObj->SetObjectField(TEXT("relativeRotation"), SynapseJson::RotatorToJson(S->RelativeRotation));
			SocketsArr.Add(MakeShared<FJsonValueObject>(SObj));
		}
	}
	Out->SetArrayField(TEXT("sockets"), SocketsArr);

	// Morph Targets
	TArray<TSharedPtr<FJsonValue>> MorphArr;
	for (UMorphTarget* MT : SkelMesh->GetMorphTargets())
	{
		if (MT)
		{
			MorphArr.Add(MakeShared<FJsonValueString>(MT->GetName()));
		}
	}
	Out->SetArrayField(TEXT("morphTargets"), MorphArr);

	// LODs
	TArray<TSharedPtr<FJsonValue>> LodArr;
	if (FSkeletalMeshRenderData* RD = SkelMesh->GetResourceForRendering())
	{
		for (int32 i = 0; i < RD->LODRenderData.Num(); ++i)
		{
			const FSkeletalMeshLODRenderData& LOD = RD->LODRenderData[i];
			TSharedPtr<FJsonObject> LObj = MakeShared<FJsonObject>();
			LObj->SetNumberField(TEXT("lodIndex"), i);
			LObj->SetNumberField(TEXT("vertices"), LOD.GetNumVertices());
			LObj->SetNumberField(TEXT("sections"), LOD.RenderSections.Num());
			LodArr.Add(MakeShared<FJsonValueObject>(LObj));
		}
	}
	Out->SetArrayField(TEXT("lods"), LodArr);

	// Materials
	TArray<TSharedPtr<FJsonValue>> MatArr;
	const TArray<FSkeletalMaterial>& Mats = SkelMesh->GetMaterials();
	for (int32 i = 0; i < Mats.Num(); ++i)
	{
		TSharedPtr<FJsonObject> MObj = MakeShared<FJsonObject>();
		MObj->SetNumberField(TEXT("slotIndex"), i);
		MObj->SetStringField(TEXT("slotName"), Mats[i].MaterialSlotName.ToString());
		MObj->SetStringField(TEXT("materialPath"), Mats[i].MaterialInterface ? Mats[i].MaterialInterface->GetPathName() : TEXT(""));
		MatArr.Add(MakeShared<FJsonValueObject>(MObj));
	}
	Out->SetArrayField(TEXT("materials"), MatArr);
	return Out;
}

TSharedPtr<FJsonObject> SynapseMeshAssetOps::EditSkeletalMesh(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	FString AssetPath;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("assetPath"), AssetPath))
	{
		OutError = TEXT("Required param: assetPath");
		return nullptr;
	}
	USkeletalMesh* SkelMesh = LoadObject<USkeletalMesh>(nullptr, *EnsureDotPath(AssetPath));
	if (!SkelMesh)
	{
		OutError = FString::Printf(TEXT("SkeletalMesh not found: %s"), *AssetPath);
		return nullptr;
	}

	FScopedTransaction Tx(NSLOCTEXT("SynapseBridge", "EditSkeletalMesh", "SynapseBridge Edit SkeletalMesh"));
	SkelMesh->Modify();

	FString PhysicsPath;
	if (Params->TryGetStringField(TEXT("physicsAssetPath"), PhysicsPath) && !PhysicsPath.IsEmpty())
	{
		if (UPhysicsAsset* PA = LoadObject<UPhysicsAsset>(nullptr, *EnsureDotPath(PhysicsPath)))
		{
			SkelMesh->SetPhysicsAsset(PA);
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* AddSockets = nullptr;
	if (Params->TryGetArrayField(TEXT("addSockets"), AddSockets) && AddSockets)
	{
		for (const auto& Val : *AddSockets)
		{
			TSharedPtr<FJsonObject> SObj = Val->AsObject();
			if (!SObj.IsValid())
			{
				continue;
			}
			FString SocketName, BoneName;
			if (!SObj->TryGetStringField(TEXT("name"), SocketName) || !SObj->TryGetStringField(TEXT("boneName"), BoneName))
			{
				continue;
			}
			USkeletalMeshSocket* Socket = SkelMesh->FindSocket(FName(*SocketName));
			if (!Socket)
			{
				Socket = NewObject<USkeletalMeshSocket>(SkelMesh);
				Socket->SocketName = FName(*SocketName);
				SkelMesh->AddSocket(Socket, true);
			}
			Socket->Modify();
			Socket->BoneName = FName(*BoneName);
			const TSharedPtr<FJsonObject>* LocObj = nullptr;
			const TSharedPtr<FJsonObject>* RotObj = nullptr;
			if (SObj->TryGetObjectField(TEXT("relativeLocation"), LocObj) && LocObj)
			{
				Socket->RelativeLocation = SynapseJson::JsonToVector(*LocObj, Socket->RelativeLocation);
			}
			if (SObj->TryGetObjectField(TEXT("relativeRotation"), RotObj) && RotObj)
			{
				Socket->RelativeRotation = SynapseJson::JsonToRotator(*RotObj, Socket->RelativeRotation);
			}
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* MatUpdates = nullptr;
	if (Params->TryGetArrayField(TEXT("materials"), MatUpdates) && MatUpdates)
	{
		TArray<FSkeletalMaterial>& Mats = SkelMesh->GetMaterials();
		for (const auto& Val : *MatUpdates)
		{
			TSharedPtr<FJsonObject> MObj = Val->AsObject();
			if (!MObj.IsValid())
			{
				continue;
			}
			double SlotIdxDouble = -1.0;
			FString MatPath;
			if (MObj->TryGetNumberField(TEXT("slotIndex"), SlotIdxDouble) && MObj->TryGetStringField(TEXT("materialPath"), MatPath))
			{
				const int32 SlotIdx = static_cast<int32>(SlotIdxDouble);
				if (Mats.IsValidIndex(SlotIdx))
				{
					Mats[SlotIdx].MaterialInterface = LoadObject<UMaterialInterface>(nullptr, *EnsureDotPath(MatPath));
				}
			}
		}
	}

	SkelMesh->PostEditChange();
	SkelMesh->MarkPackageDirty();

	FString AgentName;
	Params->TryGetStringField(TEXT("agent"), AgentName);
	FSynapseMemoryStore::Get().AppendEvent(AgentName, TEXT("mesh.edit_skeletal"), FString::Printf(TEXT("Updated SkeletalMesh %s"), *SkelMesh->GetName()), {SkelMesh->GetPathName()});
	return InspectSkeletalMesh(Params, OutError);
}

TSharedPtr<FJsonObject> SynapseMeshAssetOps::SearchAssets(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	FAssetRegistryModule& ARM = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	FARFilter Filter;
	Filter.bRecursivePaths = true;

	FString PackagePath = TEXT("/Game"), ClassFilter, NameContains;
	int32 Limit = 100;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("packagePath"), PackagePath);
		Params->TryGetStringField(TEXT("classFilter"), ClassFilter);
		Params->TryGetStringField(TEXT("nameContains"), NameContains);
		double RawLim = 100.0;
		if (Params->TryGetNumberField(TEXT("limit"), RawLim))
		{
			Limit = FMath::Clamp(static_cast<int32>(RawLim), 1, 500);
		}
	}
	if (!PackagePath.IsEmpty())
	{
		Filter.PackagePaths.Add(FName(*PackagePath));
	}

	TArray<FAssetData> Assets;
	ARM.Get().GetAssets(Filter, Assets);

	TArray<TSharedPtr<FJsonValue>> Results;
	for (const FAssetData& Asset : Assets)
	{
		const FString AssetClass = Asset.AssetClassPath.GetAssetName().ToString();
		const FString AssetName = Asset.AssetName.ToString();
		if (!ClassFilter.IsEmpty() && !AssetClass.Contains(ClassFilter, ESearchCase::IgnoreCase))
		{
			continue;
		}
		if (!NameContains.IsEmpty() && !AssetName.Contains(NameContains, ESearchCase::IgnoreCase))
		{
			continue;
		}
		TSharedPtr<FJsonObject> AObj = MakeShared<FJsonObject>();
		AObj->SetStringField(TEXT("name"), AssetName);
		AObj->SetStringField(TEXT("class"), AssetClass);
		AObj->SetStringField(TEXT("objectPath"), Asset.GetObjectPathString());
		AObj->SetStringField(TEXT("packagePath"), Asset.PackagePath.ToString());
		Results.Add(MakeShared<FJsonValueObject>(AObj));
		if (Results.Num() >= Limit)
		{
			break;
		}
	}

	TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetNumberField(TEXT("returned"), Results.Num());
	Out->SetArrayField(TEXT("assets"), Results);
	return Out;
}

TSharedPtr<FJsonObject> SynapseMeshAssetOps::GetObjectProperties(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	FString ObjectPath, Filter;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("objectPath"), ObjectPath))
	{
		OutError = TEXT("Required param: objectPath");
		return nullptr;
	}
	Params->TryGetStringField(TEXT("filter"), Filter);
	UObject* Target = LoadObject<UObject>(nullptr, *EnsureDotPath(ObjectPath));
	if (!Target)
	{
		OutError = FString::Printf(TEXT("Object not found: %s"), *ObjectPath);
		return nullptr;
	}

	TSharedPtr<FJsonObject> PropsObj = MakeShared<FJsonObject>();
	for (TFieldIterator<FProperty> It(Target->GetClass()); It; ++It)
	{
		FProperty* Prop = *It;
		if (!Prop || !Prop->HasAnyPropertyFlags(CPF_Edit | CPF_BlueprintVisible))
		{
			continue;
		}
		const FString PropName = Prop->GetName();
		if (!Filter.IsEmpty() && !PropName.Contains(Filter, ESearchCase::IgnoreCase))
		{
			continue;
		}
		FString ExportedValue;
		const void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(Target);
		Prop->ExportTextItem_Direct(ExportedValue, ValuePtr, nullptr, Target, PPF_None);
		PropsObj->SetStringField(PropName, ExportedValue);
	}

	TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("objectPath"), Target->GetPathName());
	Out->SetStringField(TEXT("class"), Target->GetClass()->GetPathName());
	Out->SetObjectField(TEXT("properties"), PropsObj);
	return Out;
}

TSharedPtr<FJsonObject> SynapseMeshAssetOps::SetObjectProperty(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	FString ObjectPath, PropertyName, ValueText;
	if (!Params.IsValid() ||
		!Params->TryGetStringField(TEXT("objectPath"), ObjectPath) ||
		!Params->TryGetStringField(TEXT("propertyName"), PropertyName) ||
		!Params->TryGetStringField(TEXT("value"), ValueText))
	{
		OutError = TEXT("Required params: objectPath, propertyName, value");
		return nullptr;
	}

	UObject* Target = LoadObject<UObject>(nullptr, *EnsureDotPath(ObjectPath));
	if (!Target)
	{
		OutError = FString::Printf(TEXT("Object not found: %s"), *ObjectPath);
		return nullptr;
	}
	FProperty* Prop = FindFProperty<FProperty>(Target->GetClass(), FName(*PropertyName));
	if (!Prop)
	{
		OutError = FString::Printf(TEXT("Property '%s' not found on class %s"), *PropertyName, *Target->GetClass()->GetName());
		return nullptr;
	}

	FScopedTransaction Tx(NSLOCTEXT("SynapseBridge", "SetProperty", "SynapseBridge Set Property"));
	Target->Modify();

	void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(Target);
	if (!Prop->ImportText_Direct(*ValueText, ValuePtr, Target, PPF_None))
	{
		OutError = FString::Printf(TEXT("Failed to parse value '%s' for property '%s'"), *ValueText, *PropertyName);
		return nullptr;
	}

	FPropertyChangedEvent ChangedEvent(Prop);
	Target->PostEditChangeProperty(ChangedEvent);
	Target->MarkPackageDirty();

	FString NewVal;
	Prop->ExportTextItem_Direct(NewVal, ValuePtr, nullptr, Target, PPF_None);

	FString AgentName;
	Params->TryGetStringField(TEXT("agent"), AgentName);
	FSynapseMemoryStore::Get().AppendEvent(AgentName, TEXT("asset.set_property"), FString::Printf(TEXT("Set %s.%s = %s"), *Target->GetName(), *PropertyName, *NewVal), {Target->GetPathName()});

	TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("objectPath"), Target->GetPathName());
	Out->SetStringField(TEXT("propertyName"), PropertyName);
	Out->SetStringField(TEXT("value"), NewVal);
	return Out;
}
