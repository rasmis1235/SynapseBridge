// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.

#include "SynapseAnimOps.h"
#include "SynapseBlueprintOps.h"
#include "SynapseBridgeJson.h"
#include "SynapseMemoryStore.h"

#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_StateMachine.h"
#include "AnimStateEntryNode.h"
#include "AnimStateNode.h"
#include "AnimStateTransitionNode.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/Skeleton.h"
#include "AnimationGraph.h"
#include "AnimationStateMachineGraph.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphNode_Comment.h"
#include "Engine/SkeletalMesh.h"
#include "Factories/AnimBlueprintFactory.h"
#include "IAssetTools.h"
#include "Interfaces/IPluginManager.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	UAnimBlueprint* LoadAnimBlueprint(const FString& AssetPath, FString& OutError)
	{
		FString Norm = AssetPath.TrimStartAndEnd();
		if (!Norm.Contains(TEXT(".")))
		{
			const FString Name = FPackageName::GetLongPackageAssetName(Norm);
			Norm = FString::Printf(TEXT("%s.%s"), *Norm, *Name);
		}
		UAnimBlueprint* AnimBP = LoadObject<UAnimBlueprint>(nullptr, *Norm);
		if (!AnimBP)
		{
			OutError = FString::Printf(TEXT("AnimBlueprint not found: %s"), *AssetPath);
		}
		return AnimBP;
	}

	UAnimationGraph* FindMainAnimGraph(UAnimBlueprint* AnimBP)
	{
		if (!AnimBP)
		{
			return nullptr;
		}
		for (UEdGraph* Graph : AnimBP->FunctionGraphs)
		{
			if (UAnimationGraph* AnimGraph = Cast<UAnimationGraph>(Graph))
			{
				if (AnimGraph->GetName().Equals(TEXT("AnimGraph"), ESearchCase::IgnoreCase))
				{
					return AnimGraph;
				}
			}
		}
		for (UEdGraph* Graph : AnimBP->FunctionGraphs)
		{
			if (UAnimationGraph* AnimGraph = Cast<UAnimationGraph>(Graph))
			{
				return AnimGraph;
			}
		}
		return nullptr;
	}

	UEdGraphPin* FindPosePin(UEdGraphNode* Node, EEdGraphPinDirection Dir)
	{
		if (!Node)
		{
			return nullptr;
		}
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && Pin->Direction == Dir && !Pin->bHidden)
			{
				if (Pin->PinType.PinCategory == TEXT("struct") || Pin->PinName.ToString().Contains(TEXT("Pose")) || Pin->PinName == TEXT("Result"))
				{
					return Pin;
				}
			}
		}
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && Pin->Direction == Dir && !Pin->bHidden)
			{
				return Pin;
			}
		}
		return nullptr;
	}
}

TSharedPtr<FJsonObject> SynapseAnimOps::CreateAnimBlueprint(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	FString PackagePath, Name, SkeletonPath, MeshPath;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("packagePath"), PackagePath) || !Params->TryGetStringField(TEXT("name"), Name))
	{
		OutError = TEXT("Required params: packagePath, name");
		return nullptr;
	}

	USkeleton* TargetSkeleton = nullptr;
	USkeletalMesh* PreviewMesh = nullptr;
	if (Params->TryGetStringField(TEXT("skeletalMeshPath"), MeshPath) && !MeshPath.IsEmpty())
	{
		PreviewMesh = LoadObject<USkeletalMesh>(nullptr, *MeshPath);
		if (PreviewMesh)
		{
			TargetSkeleton = PreviewMesh->GetSkeleton();
		}
	}
	if (!TargetSkeleton && Params->TryGetStringField(TEXT("skeletonPath"), SkeletonPath) && !SkeletonPath.IsEmpty())
	{
		TargetSkeleton = LoadObject<USkeleton>(nullptr, *SkeletonPath);
	}
	if (!TargetSkeleton)
	{
		OutError = TEXT("Provide a valid skeletonPath or skeletalMeshPath so AnimBlueprint binds to a Skeleton.");
		return nullptr;
	}

	FScopedTransaction Tx(NSLOCTEXT("SynapseBridge", "CreateAnimBP", "SynapseBridge Create AnimBlueprint"));
	UAnimBlueprintFactory* Factory = NewObject<UAnimBlueprintFactory>();
	Factory->ParentClass = UAnimInstance::StaticClass();
	Factory->TargetSkeleton = TargetSkeleton;
	Factory->PreviewSkeletalMesh = PreviewMesh;

	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
	UObject* Created = AssetTools.CreateAsset(Name, PackagePath, UAnimBlueprint::StaticClass(), Factory);
	UAnimBlueprint* AnimBP = Cast<UAnimBlueprint>(Created);
	if (!AnimBP)
	{
		OutError = TEXT("Failed to create AnimBlueprint asset.");
		return nullptr;
	}

	const bool bSave = Params->HasField(TEXT("save")) && Params->GetBoolField(TEXT("save"));
	TSharedPtr<FJsonObject> Out = SynapseBlueprintOps::CompileAndSummarizeBlueprint(AnimBP, bSave);
	Out->SetStringField(TEXT("skeleton"), TargetSkeleton->GetPathName());

	FString AgentName;
	Params->TryGetStringField(TEXT("agent"), AgentName);
	FSynapseMemoryStore::Get().AppendEvent(AgentName, TEXT("anim.create_blueprint"), FString::Printf(TEXT("Created AnimBlueprint %s"), *AnimBP->GetName()), {AnimBP->GetPathName()});
	return Out;
}

TSharedPtr<FJsonObject> SynapseAnimOps::InspectAnimBlueprint(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	FString AssetPath;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("assetPath"), AssetPath))
	{
		OutError = TEXT("Required param: assetPath");
		return nullptr;
	}
	UAnimBlueprint* AnimBP = LoadAnimBlueprint(AssetPath, OutError);
	if (!AnimBP)
	{
		return nullptr;
	}

	TSharedPtr<FJsonObject> Out = SynapseBlueprintOps::InspectBlueprint(Params, OutError);
	if (!Out.IsValid())
	{
		return nullptr;
	}
	Out->SetStringField(TEXT("targetSkeleton"), AnimBP->TargetSkeleton ? AnimBP->TargetSkeleton->GetPathName() : TEXT(""));
	Out->SetStringField(TEXT("previewMesh"), AnimBP->GetPreviewMesh() ? AnimBP->GetPreviewMesh()->GetPathName() : TEXT(""));
	return Out;
}

TSharedPtr<FJsonObject> SynapseAnimOps::AddStateMachine(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	FString AssetPath, MachineName = TEXT("Locomotion");
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("assetPath"), AssetPath))
	{
		OutError = TEXT("Required param: assetPath");
		return nullptr;
	}
	Params->TryGetStringField(TEXT("stateMachineName"), MachineName);
	UAnimBlueprint* AnimBP = LoadAnimBlueprint(AssetPath, OutError);
	if (!AnimBP)
	{
		return nullptr;
	}
	UAnimationGraph* AnimGraph = FindMainAnimGraph(AnimBP);
	if (!AnimGraph)
	{
		OutError = TEXT("AnimGraph not found inside AnimBlueprint.");
		return nullptr;
	}

	FScopedTransaction Tx(NSLOCTEXT("SynapseBridge", "AddAnimStateMachine", "SynapseBridge Add State Machine"));
	AnimBP->Modify();
	AnimGraph->Modify();

	double PosX = -320.0, PosY = 0.0;
	Params->TryGetNumberField(TEXT("posX"), PosX);
	Params->TryGetNumberField(TEXT("posY"), PosY);

	UAnimGraphNode_StateMachine* SMNode = NewObject<UAnimGraphNode_StateMachine>(AnimGraph);
	SMNode->CreateNewGuid();
	SMNode->NodePosX = static_cast<int32>(PosX);
	SMNode->NodePosY = static_cast<int32>(PosY);
	AnimGraph->AddNode(SMNode, false, false);
	SMNode->PostPlacedNewNode();
	SMNode->OnRenameNode(MachineName);
	SMNode->AllocateDefaultPins();

	const bool bWireToRoot = !Params->HasField(TEXT("wireToRoot")) || Params->GetBoolField(TEXT("wireToRoot"));
	if (bWireToRoot)
	{
		for (UEdGraphNode* Node : AnimGraph->Nodes)
		{
			if (UAnimGraphNode_Root* RootNode = Cast<UAnimGraphNode_Root>(Node))
			{
				UEdGraphPin* OutPose = FindPosePin(SMNode, EGPD_Output);
				UEdGraphPin* InPose = FindPosePin(RootNode, EGPD_Input);
				if (OutPose && InPose)
				{
					AnimGraph->GetSchema()->TryCreateConnection(OutPose, InPose);
				}
				break;
			}
		}
	}

	TMap<FString, UAnimStateNode*> CreatedStates;
	UAnimationStateMachineGraph* SMGraph = Cast<UAnimationStateMachineGraph>(SMNode->EditorStateMachineGraph);
	if (SMGraph)
	{
		SMGraph->Modify();
		const TArray<TSharedPtr<FJsonValue>>* StatesArr = nullptr;
		if (Params->TryGetArrayField(TEXT("states"), StatesArr) && StatesArr)
		{
			int32 Index = 0;
			for (const auto& SVal : *StatesArr)
			{
				TSharedPtr<FJsonObject> SObj = SVal->AsObject();
				if (!SObj.IsValid())
				{
					continue;
				}
				FString StateName = FString::Printf(TEXT("State_%d"), Index);
				SObj->TryGetStringField(TEXT("name"), StateName);
				double SX = 260.0 * (Index + 1), SY = 0.0;
				SObj->TryGetNumberField(TEXT("posX"), SX);
				SObj->TryGetNumberField(TEXT("posY"), SY);

				UAnimStateNode* StateNode = NewObject<UAnimStateNode>(SMGraph);
				StateNode->CreateNewGuid();
				StateNode->NodePosX = static_cast<int32>(SX);
				StateNode->NodePosY = static_cast<int32>(SY);
				SMGraph->AddNode(StateNode, false, false);
				StateNode->PostPlacedNewNode();
				StateNode->OnRenameNode(StateName);
				StateNode->AllocateDefaultPins();
				CreatedStates.Add(StateName, StateNode);

				if (Index == 0 && SMGraph->EntryNode)
				{
					if (UEdGraphPin* EntryOut = SMGraph->EntryNode->GetOutputPin())
					{
						if (UEdGraphPin* StateIn = StateNode->GetInputPin())
						{
							SMGraph->GetSchema()->TryCreateConnection(EntryOut, StateIn);
						}
					}
				}

				FString AnimAssetPath;
				if (SObj->TryGetStringField(TEXT("animationPath"), AnimAssetPath) && !AnimAssetPath.IsEmpty() && StateNode->BoundGraph)
				{
					if (UAnimSequenceBase* Seq = LoadObject<UAnimSequenceBase>(nullptr, *AnimAssetPath))
					{
						StateNode->BoundGraph->Modify();
						UAnimGraphNode_SequencePlayer* PlayerNode = NewObject<UAnimGraphNode_SequencePlayer>(StateNode->BoundGraph);
						PlayerNode->CreateNewGuid();
						PlayerNode->NodePosX = -260;
						PlayerNode->NodePosY = 0;
						StateNode->BoundGraph->AddNode(PlayerNode, false, false);
						PlayerNode->AllocateDefaultPins();
						PlayerNode->SetAnimationAsset(Seq);

						if (UEdGraphPin* PlayerOut = FindPosePin(PlayerNode, EGPD_Output))
						{
							if (UEdGraphPin* SinkIn = StateNode->GetPoseSinkPinInsideState())
							{
								StateNode->BoundGraph->GetSchema()->TryCreateConnection(PlayerOut, SinkIn);
							}
						}
					}
				}
				++Index;
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* TransArr = nullptr;
		if (Params->TryGetArrayField(TEXT("transitions"), TransArr) && TransArr)
		{
			for (const auto& TVal : *TransArr)
			{
				TSharedPtr<FJsonObject> TObj = TVal->AsObject();
				if (!TObj.IsValid())
				{
					continue;
				}
				FString FromState, ToState;
				if (!TObj->TryGetStringField(TEXT("from"), FromState) || !TObj->TryGetStringField(TEXT("to"), ToState))
				{
					continue;
				}
				UAnimStateNode** FromPtr = CreatedStates.Find(FromState);
				UAnimStateNode** ToPtr = CreatedStates.Find(ToState);
				if (FromPtr && ToPtr && *FromPtr && *ToPtr)
				{
					UAnimStateTransitionNode* TransNode = NewObject<UAnimStateTransitionNode>(SMGraph);
					TransNode->CreateNewGuid();
					TransNode->NodePosX = ((*FromPtr)->NodePosX + (*ToPtr)->NodePosX) / 2;
					TransNode->NodePosY = ((*FromPtr)->NodePosY + (*ToPtr)->NodePosY) / 2 - 40;
					SMGraph->AddNode(TransNode, false, false);
					TransNode->PostPlacedNewNode();
					TransNode->AllocateDefaultPins();
					double Duration = 0.2;
					if (TObj->TryGetNumberField(TEXT("crossfadeDuration"), Duration))
					{
						TransNode->CrossfadeDuration = static_cast<float>(Duration);
					}
					TransNode->CreateConnections(*FromPtr, *ToPtr);
				}
			}
		}
	}

	FString CommentText;
	if (!Params->TryGetStringField(TEXT("comment"), CommentText) || CommentText.IsEmpty())
	{
		CommentText = FString::Printf(TEXT("State Machine: %s"), *MachineName);
	}
	FString IgnoredErr;
	SynapseBlueprintOps::AddCommentBoxToGraph(
		AnimGraph, CommentText, {SMNode->NodeGuid.ToString()}, nullptr, FLinearColor(0.25f, 0.55f, 0.35f, 1.0f), IgnoredErr);

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(AnimBP);
	const bool bSave = Params->HasField(TEXT("save")) && Params->GetBoolField(TEXT("save"));
	TSharedPtr<FJsonObject> Out = SynapseBlueprintOps::CompileAndSummarizeBlueprint(AnimBP, bSave);
	Out->SetStringField(TEXT("stateMachineNodeGuid"), SMNode->NodeGuid.ToString());
	Out->SetNumberField(TEXT("statesCreated"), CreatedStates.Num());

	FString AgentName;
	Params->TryGetStringField(TEXT("agent"), AgentName);
	FSynapseMemoryStore::Get().AppendEvent(AgentName, TEXT("anim.add_state_machine"), FString::Printf(TEXT("Added state machine '%s' (%d states) to %s"), *MachineName, CreatedStates.Num(), *AnimBP->GetName()), {AnimBP->GetPathName()});
	return Out;
}

TSharedPtr<FJsonObject> SynapseAnimOps::SetupMotionMatching(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	if (!Params.IsValid())
	{
		OutError = TEXT("Params object required.");
		return nullptr;
	}

	const TSharedPtr<IPlugin> PoseSearchPlugin = IPluginManager::Get().FindPlugin(TEXT("PoseSearch"));
	if (!PoseSearchPlugin.IsValid() || !PoseSearchPlugin->IsEnabled())
	{
		OutError = TEXT("PoseSearch plugin is not enabled in this project. Enable 'Pose Search' in Edit -> Plugins or .uproject to use Motion Matching tools.");
		return nullptr;
	}

	UClass* SchemaClass = LoadClass<UObject>(nullptr, TEXT("/Script/PoseSearch.PoseSearchSchema"));
	UClass* DatabaseClass = LoadClass<UObject>(nullptr, TEXT("/Script/PoseSearch.PoseSearchDatabase"));
	UClass* MMNodeClass = LoadClass<UEdGraphNode>(nullptr, TEXT("/Script/PoseSearchEditor.AnimGraphNode_MotionMatching"));
	UClass* HistoryNodeClass = LoadClass<UEdGraphNode>(nullptr, TEXT("/Script/PoseSearchEditor.AnimGraphNode_PoseSearchHistoryCollector"));

	if (!SchemaClass || !DatabaseClass)
	{
		OutError = TEXT("PoseSearch UClasses could not be loaded.");
		return nullptr;
	}

	FString PackagePath = TEXT("/Game/Animation/MotionMatching");
	FString BaseName = TEXT("MM_Default");
	FString SkeletonPath, AnimBPPath;
	Params->TryGetStringField(TEXT("packagePath"), PackagePath);
	Params->TryGetStringField(TEXT("name"), BaseName);
	Params->TryGetStringField(TEXT("skeletonPath"), SkeletonPath);

	FScopedTransaction Tx(NSLOCTEXT("SynapseBridge", "SetupMotionMatching", "SynapseBridge Setup Motion Matching"));
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();

	USkeleton* Skeleton = SkeletonPath.IsEmpty() ? nullptr : LoadObject<USkeleton>(nullptr, *SkeletonPath);

	// 1. Create or load Schema
	FString SchemaAssetPath;
	UObject* SchemaObj = nullptr;
	if (Params->TryGetStringField(TEXT("schemaPath"), SchemaAssetPath) && !SchemaAssetPath.IsEmpty())
	{
		SchemaObj = LoadObject<UObject>(nullptr, *SchemaAssetPath);
	}
	if (!SchemaObj)
	{
		const FString SchemaName = FString::Printf(TEXT("PSS_%s"), *BaseName);
		SchemaObj = AssetTools.CreateAsset(SchemaName, PackagePath, SchemaClass, nullptr);
		if (SchemaObj && Skeleton)
		{
			if (FObjectProperty* SkelProp = FindFProperty<FObjectProperty>(SchemaClass, TEXT("Skeleton")))
			{
				SkelProp->SetObjectPropertyValue_InContainer(SchemaObj, Skeleton);
				SchemaObj->Modify();
				SchemaObj->MarkPackageDirty();
			}
		}
	}

	// 2. Create or load PoseSearchDatabase
	FString DbAssetPath;
	UObject* DbObj = nullptr;
	if (Params->TryGetStringField(TEXT("databasePath"), DbAssetPath) && !DbAssetPath.IsEmpty())
	{
		DbObj = LoadObject<UObject>(nullptr, *DbAssetPath);
	}
	if (!DbObj)
	{
		const FString DbName = FString::Printf(TEXT("PSD_%s"), *BaseName);
		DbObj = AssetTools.CreateAsset(DbName, PackagePath, DatabaseClass, nullptr);
	}
	if (!DbObj)
	{
		OutError = TEXT("Failed to create or load UPoseSearchDatabase.");
		return nullptr;
	}

	DbObj->Modify();
	if (SchemaObj)
	{
		if (FObjectProperty* DbSchemaProp = FindFProperty<FObjectProperty>(DatabaseClass, TEXT("Schema")))
		{
			DbSchemaProp->SetObjectPropertyValue_InContainer(DbObj, SchemaObj);
		}
	}

	// Populate DatabaseAnimationAssets cleanly via reflection on UPoseSearchDatabase
	int32 AddedAnimCount = 0;
	const TArray<TSharedPtr<FJsonValue>>* AnimPaths = nullptr;
	if (Params->TryGetArrayField(TEXT("animationPaths"), AnimPaths) && AnimPaths)
	{
		if (FArrayProperty* ArrProp = FindFProperty<FArrayProperty>(DatabaseClass, TEXT("DatabaseAnimationAssets")))
		{
			FScriptArrayHelper ArrHelper(ArrProp, ArrProp->ContainerPtrToValuePtr<void>(DbObj));
			FStructProperty* ElemStructProp = CastField<FStructProperty>(ArrProp->Inner);
			FObjectProperty* AnimAssetProp = ElemStructProp ? FindFProperty<FObjectProperty>(ElemStructProp->Struct, TEXT("AnimAsset")) : nullptr;

			if (ElemStructProp && AnimAssetProp)
			{
				for (const auto& Val : *AnimPaths)
				{
					UObject* AnimObj = LoadObject<UObject>(nullptr, *Val->AsString());
					if (!AnimObj)
					{
						continue;
					}
					const int32 NewIdx = ArrHelper.AddValue();
					void* ElemPtr = ArrHelper.GetRawPtr(NewIdx);
					AnimAssetProp->SetObjectPropertyValue_InContainer(ElemPtr, AnimObj);
					++AddedAnimCount;
				}
			}
		}
	}
	DbObj->PostEditChange();
	DbObj->MarkPackageDirty();

	// 3. Optional AnimBlueprint Motion Matching node wiring
	TSharedPtr<FJsonObject> AnimGraphInfo = MakeShared<FJsonObject>();
	if (Params->TryGetStringField(TEXT("animBlueprintPath"), AnimBPPath) && !AnimBPPath.IsEmpty() && MMNodeClass)
	{
		FString LoadErr;
		if (UAnimBlueprint* AnimBP = LoadAnimBlueprint(AnimBPPath, LoadErr))
		{
			if (UAnimationGraph* AnimGraph = FindMainAnimGraph(AnimBP))
			{
				AnimBP->Modify();
				AnimGraph->Modify();

				UEdGraphNode* MMNode = NewObject<UEdGraphNode>(AnimGraph, MMNodeClass);
				MMNode->CreateNewGuid();
				MMNode->NodePosX = -520;
				MMNode->NodePosY = 0;
				AnimGraph->AddNode(MMNode, false, false);
				MMNode->AllocateDefaultPins();

				// Bind Database inside FAnimNode_MotionMatching Node property via FStructProperty
				if (FStructProperty* NodeStructProp = FindFProperty<FStructProperty>(MMNodeClass, TEXT("Node")))
				{
					void* NodePtr = NodeStructProp->ContainerPtrToValuePtr<void>(MMNode);
					if (FObjectProperty* DbProp = FindFProperty<FObjectProperty>(NodeStructProp->Struct, TEXT("Database")))
					{
						DbProp->SetObjectPropertyValue_InContainer(NodePtr, DbObj);
					}
				}

				UEdGraphNode* LastPoseNode = MMNode;
				FString HistoryGuid;
				if (HistoryNodeClass)
				{
					UEdGraphNode* HistoryNode = NewObject<UEdGraphNode>(AnimGraph, HistoryNodeClass);
					HistoryNode->CreateNewGuid();
					HistoryNode->NodePosX = -220;
					HistoryNode->NodePosY = 0;
					AnimGraph->AddNode(HistoryNode, false, false);
					HistoryNode->AllocateDefaultPins();

					UEdGraphPin* MMOut = FindPosePin(MMNode, EGPD_Output);
					UEdGraphPin* HistIn = FindPosePin(HistoryNode, EGPD_Input);
					if (MMOut && HistIn)
					{
						AnimGraph->GetSchema()->TryCreateConnection(MMOut, HistIn);
					}
					LastPoseNode = HistoryNode;
					HistoryGuid = HistoryNode->NodeGuid.ToString();
				}

				for (UEdGraphNode* Node : AnimGraph->Nodes)
				{
					if (UAnimGraphNode_Root* RootNode = Cast<UAnimGraphNode_Root>(Node))
					{
						UEdGraphPin* OutPose = FindPosePin(LastPoseNode, EGPD_Output);
						UEdGraphPin* InPose = FindPosePin(RootNode, EGPD_Input);
						if (OutPose && InPose)
						{
							AnimGraph->GetSchema()->TryCreateConnection(OutPose, InPose);
						}
						break;
					}
				}

				TArray<FString> CommentTargets = {MMNode->NodeGuid.ToString()};
				if (!HistoryGuid.IsEmpty())
				{
					CommentTargets.Add(HistoryGuid);
				}
				FString IgnoredErr;
				SynapseBlueprintOps::AddCommentBoxToGraph(
					AnimGraph,
					FString::Printf(TEXT("Motion Matching Pipeline (%s)"), *DbObj->GetName()),
					CommentTargets,
					nullptr,
					FLinearColor(0.55f, 0.30f, 0.75f, 1.0f),
					IgnoredErr);

				FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(AnimBP);
				const bool bSave = Params->HasField(TEXT("save")) && Params->GetBoolField(TEXT("save"));
				AnimGraphInfo = SynapseBlueprintOps::CompileAndSummarizeBlueprint(AnimBP, bSave);
				AnimGraphInfo->SetStringField(TEXT("motionMatchingNodeGuid"), MMNode->NodeGuid.ToString());
				if (!HistoryGuid.IsEmpty())
				{
					AnimGraphInfo->SetStringField(TEXT("historyCollectorNodeGuid"), HistoryGuid);
				}
			}
		}
	}

	TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("schemaPath"), SchemaObj ? SchemaObj->GetPathName() : TEXT(""));
	Out->SetStringField(TEXT("databasePath"), DbObj->GetPathName());
	Out->SetNumberField(TEXT("addedAnimations"), AddedAnimCount);
	Out->SetObjectField(TEXT("animGraphResult"), AnimGraphInfo);

	FString AgentName;
	Params->TryGetStringField(TEXT("agent"), AgentName);
	FSynapseMemoryStore::Get().AppendEvent(AgentName, TEXT("anim.setup_motion_matching"), FString::Printf(TEXT("Configured Motion Matching DB %s (+%d anims)"), *DbObj->GetName(), AddedAnimCount), {DbObj->GetPathName(), SchemaObj ? SchemaObj->GetPathName() : TEXT("")});
	return Out;
}
