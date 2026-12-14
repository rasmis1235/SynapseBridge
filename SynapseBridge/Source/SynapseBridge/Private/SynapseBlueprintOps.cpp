// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.

#include "SynapseBlueprintOps.h"
#include "SynapseBridgeJson.h"
#include "SynapseMemoryStore.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/ActorComponent.h"
#include "Components/SceneComponent.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "K2Node_CallFunction.h"
#include "K2Node_Composite.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_Event.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Layout/SlateRect.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectIterator.h"

namespace
{
	FString NormalizeObjectPath(const FString& RawPath)
	{
		FString Path = RawPath.TrimStartAndEnd();
		if (Path.Contains(TEXT(".")))
		{
			return Path;
		}
		const FString AssetName = FPackageName::GetLongPackageAssetName(Path);
		if (AssetName.IsEmpty())
		{
			return Path;
		}
		return FString::Printf(TEXT("%s.%s"), *Path, *AssetName);
	}

	bool ParsePinTypeFromString(const FString& TypeSpec, FEdGraphPinType& OutPinType, bool bIsArray)
	{
		const FString Spec = TypeSpec.TrimStartAndEnd();
		OutPinType = FEdGraphPinType();
		OutPinType.ContainerType = bIsArray ? EPinContainerType::Array : EPinContainerType::None;

		if (Spec.Equals(TEXT("bool"), ESearchCase::IgnoreCase) || Spec.Equals(TEXT("boolean"), ESearchCase::IgnoreCase))
		{
			OutPinType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
			return true;
		}
		if (Spec.Equals(TEXT("int"), ESearchCase::IgnoreCase) || Spec.Equals(TEXT("int32"), ESearchCase::IgnoreCase))
		{
			OutPinType.PinCategory = UEdGraphSchema_K2::PC_Int;
			return true;
		}
		if (Spec.Equals(TEXT("int64"), ESearchCase::IgnoreCase))
		{
			OutPinType.PinCategory = UEdGraphSchema_K2::PC_Int64;
			return true;
		}
		if (Spec.Equals(TEXT("float"), ESearchCase::IgnoreCase))
		{
			OutPinType.PinCategory = UEdGraphSchema_K2::PC_Real;
			OutPinType.PinSubCategory = UEdGraphSchema_K2::PC_Float;
			return true;
		}
		if (Spec.Equals(TEXT("double"), ESearchCase::IgnoreCase))
		{
			OutPinType.PinCategory = UEdGraphSchema_K2::PC_Real;
			OutPinType.PinSubCategory = UEdGraphSchema_K2::PC_Double;
			return true;
		}
		if (Spec.Equals(TEXT("string"), ESearchCase::IgnoreCase))
		{
			OutPinType.PinCategory = UEdGraphSchema_K2::PC_String;
			return true;
		}
		if (Spec.Equals(TEXT("name"), ESearchCase::IgnoreCase))
		{
			OutPinType.PinCategory = UEdGraphSchema_K2::PC_Name;
			return true;
		}
		if (Spec.Equals(TEXT("text"), ESearchCase::IgnoreCase))
		{
			OutPinType.PinCategory = UEdGraphSchema_K2::PC_Text;
			return true;
		}
		if (Spec.Equals(TEXT("vector"), ESearchCase::IgnoreCase))
		{
			OutPinType.PinCategory = UEdGraphSchema_K2::PC_Struct;
			OutPinType.PinSubCategoryObject = TBaseStructure<FVector>::Get();
			return true;
		}
		if (Spec.Equals(TEXT("rotator"), ESearchCase::IgnoreCase))
		{
			OutPinType.PinCategory = UEdGraphSchema_K2::PC_Struct;
			OutPinType.PinSubCategoryObject = TBaseStructure<FRotator>::Get();
			return true;
		}
		if (Spec.Equals(TEXT("transform"), ESearchCase::IgnoreCase))
		{
			OutPinType.PinCategory = UEdGraphSchema_K2::PC_Struct;
			OutPinType.PinSubCategoryObject = TBaseStructure<FTransform>::Get();
			return true;
		}
		if (Spec.StartsWith(TEXT("object:"), ESearchCase::IgnoreCase))
		{
			UClass* Cls = SynapseBlueprintOps::ResolveClassByName(Spec.Mid(7));
			if (!Cls)
			{
				return false;
			}
			OutPinType.PinCategory = UEdGraphSchema_K2::PC_Object;
			OutPinType.PinSubCategoryObject = Cls;
			return true;
		}
		if (Spec.StartsWith(TEXT("class:"), ESearchCase::IgnoreCase))
		{
			UClass* Cls = SynapseBlueprintOps::ResolveClassByName(Spec.Mid(6));
			if (!Cls)
			{
				return false;
			}
			OutPinType.PinCategory = UEdGraphSchema_K2::PC_Class;
			OutPinType.PinSubCategoryObject = Cls;
			return true;
		}
		return false;
	}

	UEdGraph* FindGraphInBlueprint(UBlueprint* Blueprint, const FString& GraphName)
	{
		if (!Blueprint)
		{
			return nullptr;
		}
		TArray<UEdGraph*> AllGraphs;
		Blueprint->GetAllGraphs(AllGraphs);
		if (GraphName.IsEmpty())
		{
			return Blueprint->UbergraphPages.Num() > 0 ? Blueprint->UbergraphPages[0].Get() : (AllGraphs.Num() > 0 ? AllGraphs[0] : nullptr);
		}
		for (UEdGraph* Graph : AllGraphs)
		{
			if (Graph && Graph->GetName().Equals(GraphName, ESearchCase::IgnoreCase))
			{
				return Graph;
			}
		}
		return nullptr;
	}

	UEdGraphNode* FindNodeByGuidOrName(UEdGraph* Graph, const FString& NodeId)
	{
		if (!Graph)
		{
			return nullptr;
		}
		FGuid ParsedGuid;
		const bool bHasGuid = FGuid::Parse(NodeId, ParsedGuid);
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (!Node)
			{
				continue;
			}
			if ((bHasGuid && Node->NodeGuid == ParsedGuid) || Node->GetName().Equals(NodeId, ESearchCase::IgnoreCase))
			{
				return Node;
			}
		}
		return nullptr;
	}

	TSharedPtr<FJsonObject> SerializePin(UEdGraphPin* Pin)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("name"), Pin->PinName.ToString());
		Obj->SetStringField(TEXT("direction"), Pin->Direction == EGPD_Input ? TEXT("in") : TEXT("out"));
		Obj->SetStringField(TEXT("category"), Pin->PinType.PinCategory.ToString());
		if (!Pin->PinType.PinSubCategory.IsNone())
		{
			Obj->SetStringField(TEXT("subCategory"), Pin->PinType.PinSubCategory.ToString());
		}
		if (Pin->PinType.PinSubCategoryObject.IsValid())
		{
			Obj->SetStringField(TEXT("subCategoryObject"), Pin->PinType.PinSubCategoryObject->GetPathName());
		}
		if (!Pin->DefaultValue.IsEmpty())
		{
			Obj->SetStringField(TEXT("defaultValue"), Pin->DefaultValue);
		}
		else if (!Pin->AutogeneratedDefaultValue.IsEmpty())
		{
			Obj->SetStringField(TEXT("defaultValue"), Pin->AutogeneratedDefaultValue);
		}
		if (Pin->DefaultObject)
		{
			Obj->SetStringField(TEXT("defaultObject"), Pin->DefaultObject->GetPathName());
		}

		TArray<TSharedPtr<FJsonValue>> Links;
		for (UEdGraphPin* Linked : Pin->LinkedTo)
		{
			if (!Linked || !Linked->GetOwningNode())
			{
				continue;
			}
			TSharedPtr<FJsonObject> LinkObj = MakeShared<FJsonObject>();
			LinkObj->SetStringField(TEXT("nodeGuid"), Linked->GetOwningNode()->NodeGuid.ToString());
			LinkObj->SetStringField(TEXT("nodeName"), Linked->GetOwningNode()->GetName());
			LinkObj->SetStringField(TEXT("pinName"), Linked->PinName.ToString());
			Links.Add(MakeShared<FJsonValueObject>(LinkObj));
		}
		Obj->SetArrayField(TEXT("linkedTo"), Links);
		return Obj;
	}
}

UClass* SynapseBlueprintOps::ResolveClassByName(const FString& ClassNameOrPath)
{
	const FString Trimmed = ClassNameOrPath.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return nullptr;
	}
	if (Trimmed.Equals(TEXT("Actor"), ESearchCase::IgnoreCase) || Trimmed.Equals(TEXT("AActor"), ESearchCase::IgnoreCase))
	{
		return AActor::StaticClass();
	}
	if (Trimmed.Equals(TEXT("Pawn"), ESearchCase::IgnoreCase) || Trimmed.Equals(TEXT("APawn"), ESearchCase::IgnoreCase))
	{
		return APawn::StaticClass();
	}
	if (Trimmed.Equals(TEXT("Character"), ESearchCase::IgnoreCase) || Trimmed.Equals(TEXT("ACharacter"), ESearchCase::IgnoreCase))
	{
		return ACharacter::StaticClass();
	}
	if (Trimmed.Equals(TEXT("PlayerController"), ESearchCase::IgnoreCase))
	{
		return APlayerController::StaticClass();
	}
	if (Trimmed.Equals(TEXT("GameModeBase"), ESearchCase::IgnoreCase))
	{
		return AGameModeBase::StaticClass();
	}
	if (Trimmed.Equals(TEXT("ActorComponent"), ESearchCase::IgnoreCase))
	{
		return UActorComponent::StaticClass();
	}
	if (Trimmed.Equals(TEXT("SceneComponent"), ESearchCase::IgnoreCase))
	{
		return USceneComponent::StaticClass();
	}

	if (Trimmed.StartsWith(TEXT("/")))
	{
		if (UClass* Loaded = LoadObject<UClass>(nullptr, *Trimmed))
		{
			return Loaded;
		}
		const FString GenPath = Trimmed.EndsWith(TEXT("_C")) ? Trimmed : (NormalizeObjectPath(Trimmed) + TEXT("_C"));
		if (UClass* LoadedBP = LoadObject<UClass>(nullptr, *GenPath))
		{
			return LoadedBP;
		}
	}

	if (UClass* Found = FindFirstObject<UClass>(*Trimmed, EFindFirstObjectOptions::NativeFirst))
	{
		return Found;
	}
	for (TObjectIterator<UClass> It; It; ++It)
	{
		if (It->GetName().Equals(Trimmed, ESearchCase::IgnoreCase) ||
			(FString(TEXT("U")) + It->GetName()).Equals(Trimmed, ESearchCase::IgnoreCase) ||
			(FString(TEXT("A")) + It->GetName()).Equals(Trimmed, ESearchCase::IgnoreCase))
		{
			return *It;
		}
	}
	return nullptr;
}

UBlueprint* SynapseBlueprintOps::LoadBlueprintAsset(const FString& AssetPath, FString& OutError)
{
	const FString Norm = NormalizeObjectPath(AssetPath);
	UBlueprint* BP = LoadObject<UBlueprint>(nullptr, *Norm);
	if (!BP)
	{
		OutError = FString::Printf(TEXT("Blueprint not found: %s"), *AssetPath);
		return nullptr;
	}
	return BP;
}

TSharedPtr<FJsonObject> SynapseBlueprintOps::SerializeGraphRecursive(
	UEdGraph* Graph,
	TSet<UEdGraph*>& VisitedGraphs,
	int32 Depth,
	int32 MaxDepth,
	bool bIncludeSubgraphs,
	bool bIncludeMacros)
{
	if (!Graph)
	{
		return nullptr;
	}

	TSharedPtr<FJsonObject> GraphObj = MakeShared<FJsonObject>();
	GraphObj->SetStringField(TEXT("name"), Graph->GetName());
	GraphObj->SetStringField(TEXT("graphGuid"), Graph->GraphGuid.ToString());
	GraphObj->SetStringField(TEXT("schema"), Graph->Schema ? Graph->Schema->GetName() : TEXT(""));
	GraphObj->SetNumberField(TEXT("depth"), Depth);

	if (VisitedGraphs.Contains(Graph) || Depth > MaxDepth)
	{
		GraphObj->SetBoolField(TEXT("truncated"), true);
		return GraphObj;
	}
	VisitedGraphs.Add(Graph);

	TArray<TSharedPtr<FJsonValue>> NodesJson;
	TArray<TSharedPtr<FJsonValue>> CommentsJson;

	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (!Node)
		{
			continue;
		}

		if (UEdGraphNode_Comment* CommentNode = Cast<UEdGraphNode_Comment>(Node))
		{
			TSharedPtr<FJsonObject> CmtObj = MakeShared<FJsonObject>();
			CmtObj->SetStringField(TEXT("nodeGuid"), CommentNode->NodeGuid.ToString());
			CmtObj->SetStringField(TEXT("text"), CommentNode->NodeComment);
			CmtObj->SetNumberField(TEXT("posX"), CommentNode->NodePosX);
			CmtObj->SetNumberField(TEXT("posY"), CommentNode->NodePosY);
			CmtObj->SetNumberField(TEXT("width"), CommentNode->NodeWidth);
			CmtObj->SetNumberField(TEXT("height"), CommentNode->NodeHeight);
			CommentsJson.Add(MakeShared<FJsonValueObject>(CmtObj));
		}

		TSharedPtr<FJsonObject> NodeObj = MakeShared<FJsonObject>();
		NodeObj->SetStringField(TEXT("nodeGuid"), Node->NodeGuid.ToString());
		NodeObj->SetStringField(TEXT("name"), Node->GetName());
		NodeObj->SetStringField(TEXT("class"), Node->GetClass()->GetName());
		NodeObj->SetStringField(TEXT("title"), Node->GetNodeTitle(ENodeTitleType::ListView).ToString());
		NodeObj->SetNumberField(TEXT("posX"), Node->NodePosX);
		NodeObj->SetNumberField(TEXT("posY"), Node->NodePosY);
		if (!Node->NodeComment.IsEmpty())
		{
			NodeObj->SetStringField(TEXT("comment"), Node->NodeComment);
		}
		if (Node->bHasCompilerMessage && !Node->ErrorMsg.IsEmpty())
		{
			NodeObj->SetStringField(TEXT("compilerError"), Node->ErrorMsg);
		}

		TArray<TSharedPtr<FJsonValue>> PinsJson;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && !Pin->bHidden)
			{
				PinsJson.Add(MakeShared<FJsonValueObject>(SerializePin(Pin)));
			}
		}
		NodeObj->SetArrayField(TEXT("pins"), PinsJson);

		TSet<UEdGraph*> HandledChildren;
		if (bIncludeSubgraphs)
		{
			if (UK2Node_Composite* Composite = Cast<UK2Node_Composite>(Node))
			{
				if (Composite->BoundGraph)
				{
					HandledChildren.Add(Composite->BoundGraph);
					NodeObj->SetStringField(TEXT("nodeKind"), TEXT("CollapsedGraph"));
					if (TSharedPtr<FJsonObject> Child = SerializeGraphRecursive(
							Composite->BoundGraph, VisitedGraphs, Depth + 1, MaxDepth, bIncludeSubgraphs, bIncludeMacros))
					{
						NodeObj->SetObjectField(TEXT("collapsedGraph"), Child);
					}
				}
			}
		}

		if (bIncludeMacros)
		{
			if (UK2Node_MacroInstance* MacroNode = Cast<UK2Node_MacroInstance>(Node))
			{
				if (UEdGraph* MacroGraph = MacroNode->GetMacroGraph())
				{
					HandledChildren.Add(MacroGraph);
					NodeObj->SetStringField(TEXT("nodeKind"), TEXT("MacroInstance"));
					NodeObj->SetStringField(TEXT("macroSource"), MacroGraph->GetPathName());
					if (TSharedPtr<FJsonObject> Child = SerializeGraphRecursive(
							MacroGraph, VisitedGraphs, Depth + 1, MaxDepth, bIncludeSubgraphs, bIncludeMacros))
					{
						NodeObj->SetObjectField(TEXT("macroGraph"), Child);
					}
				}
			}
		}

		if (bIncludeSubgraphs)
		{
			TArray<TSharedPtr<FJsonValue>> ExtraSubgraphs;
			for (UEdGraph* SubGraph : Node->GetSubGraphs())
			{
				if (SubGraph && !HandledChildren.Contains(SubGraph))
				{
					HandledChildren.Add(SubGraph);
					if (TSharedPtr<FJsonObject> Child = SerializeGraphRecursive(
							SubGraph, VisitedGraphs, Depth + 1, MaxDepth, bIncludeSubgraphs, bIncludeMacros))
					{
						ExtraSubgraphs.Add(MakeShared<FJsonValueObject>(Child));
					}
				}
			}
			if (ExtraSubgraphs.Num() > 0)
			{
				NodeObj->SetArrayField(TEXT("subGraphs"), ExtraSubgraphs);
			}
		}

		NodesJson.Add(MakeShared<FJsonValueObject>(NodeObj));
	}

	GraphObj->SetArrayField(TEXT("nodes"), NodesJson);
	GraphObj->SetArrayField(TEXT("comments"), CommentsJson);
	return GraphObj;
}

TSharedPtr<FJsonObject> SynapseBlueprintOps::AddCommentBoxToGraph(
	UEdGraph* Graph,
	const FString& Text,
	const TArray<FString>& TargetNodeIds,
	const TSharedPtr<FJsonObject>& ExplicitBounds,
	const FLinearColor& Color,
	FString& OutError)
{
	if (!Graph)
	{
		OutError = TEXT("Graph is null.");
		return nullptr;
	}

	UEdGraphNode_Comment* CommentNode = NewObject<UEdGraphNode_Comment>(Graph);
	CommentNode->CreateNewGuid();
	CommentNode->NodeComment = Text;
	CommentNode->CommentColor = Color;
	CommentNode->bCommentBubbleVisible_InDetailsPanel = true;

	bool bComputedBounds = false;
	if (TargetNodeIds.Num() > 0)
	{
		float MinX = FLT_MAX, MinY = FLT_MAX, MaxX = -FLT_MAX, MaxY = -FLT_MAX;
		for (const FString& NodeId : TargetNodeIds)
		{
			if (UEdGraphNode* Target = FindNodeByGuidOrName(Graph, NodeId))
			{
				const float W = Target->NodeWidth > 0 ? static_cast<float>(Target->NodeWidth) : 260.0f;
				const float H = Target->NodeHeight > 0 ? static_cast<float>(Target->NodeHeight) : 140.0f;
				MinX = FMath::Min(MinX, static_cast<float>(Target->NodePosX));
				MinY = FMath::Min(MinY, static_cast<float>(Target->NodePosY));
				MaxX = FMath::Max(MaxX, static_cast<float>(Target->NodePosX) + W);
				MaxY = FMath::Max(MaxY, static_cast<float>(Target->NodePosY) + H);
				bComputedBounds = true;
			}
		}
		if (bComputedBounds)
		{
			CommentNode->SetBounds(FSlateRect(MinX - 40.0f, MinY - 60.0f, MaxX + 40.0f, MaxY + 40.0f));
		}
	}

	if (!bComputedBounds)
	{
		double X = 0.0, Y = 0.0, W = 480.0, H = 260.0;
		if (ExplicitBounds.IsValid())
		{
			ExplicitBounds->TryGetNumberField(TEXT("x"), X);
			ExplicitBounds->TryGetNumberField(TEXT("y"), Y);
			ExplicitBounds->TryGetNumberField(TEXT("width"), W);
			ExplicitBounds->TryGetNumberField(TEXT("height"), H);
		}
		CommentNode->SetBounds(FSlateRect(X, Y, X + W, Y + H));
	}

	Graph->AddNode(CommentNode, false, false);

	TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("nodeGuid"), CommentNode->NodeGuid.ToString());
	Out->SetStringField(TEXT("text"), CommentNode->NodeComment);
	Out->SetNumberField(TEXT("posX"), CommentNode->NodePosX);
	Out->SetNumberField(TEXT("posY"), CommentNode->NodePosY);
	Out->SetNumberField(TEXT("width"), CommentNode->NodeWidth);
	Out->SetNumberField(TEXT("height"), CommentNode->NodeHeight);
	return Out;
}

TSharedPtr<FJsonObject> SynapseBlueprintOps::CompileAndSummarizeBlueprint(UBlueprint* Blueprint, bool bSaveAsset)
{
	FCompilerResultsLog Results;
	FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection, &Results);
	Blueprint->MarkPackageDirty();

	bool bSaved = false;
	if (bSaveAsset)
	{
		UPackage* Pkg = Blueprint->GetOutermost();
		const FString Filename = FPackageName::LongPackageNameToFilename(Pkg->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		bSaved = UPackage::SavePackage(Pkg, Blueprint, *Filename, SaveArgs);
	}

	TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("assetPath"), Blueprint->GetPathName());
	Out->SetNumberField(TEXT("errors"), Results.NumErrors);
	Out->SetNumberField(TEXT("warnings"), Results.NumWarnings);
	Out->SetBoolField(TEXT("saved"), bSaved);

	TArray<TSharedPtr<FJsonValue>> Messages;
	for (const TSharedRef<FTokenizedMessage>& Msg : Results.Messages)
	{
		Messages.Add(MakeShared<FJsonValueString>(Msg->ToText().ToString()));
	}
	Out->SetArrayField(TEXT("messages"), Messages);
	return Out;
}

TSharedPtr<FJsonObject> SynapseBlueprintOps::CreateBlueprint(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	FString PackagePath, Name, ParentName = TEXT("Actor");
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("packagePath"), PackagePath) || !Params->TryGetStringField(TEXT("name"), Name))
	{
		OutError = TEXT("Required params: packagePath (e.g. /Game/Blueprints), name");
		return nullptr;
	}
	Params->TryGetStringField(TEXT("parentClass"), ParentName);
	UClass* ParentClass = ResolveClassByName(ParentName);
	if (!ParentClass)
	{
		OutError = FString::Printf(TEXT("Unknown parentClass: %s"), *ParentName);
		return nullptr;
	}

	const FString FullPkgName = PackagePath.EndsWith(TEXT("/")) ? (PackagePath + Name) : (PackagePath + TEXT("/") + Name);
	if (LoadObject<UBlueprint>(nullptr, *(FullPkgName + TEXT(".") + Name)))
	{
		OutError = FString::Printf(TEXT("Blueprint already exists: %s"), *FullPkgName);
		return nullptr;
	}

	FScopedTransaction Tx(NSLOCTEXT("SynapseBridge", "CreateBlueprint", "SynapseBridge Create Blueprint"));
	UPackage* Package = CreatePackage(*FullPkgName);
	if (!Package)
	{
		OutError = TEXT("Failed to create asset package.");
		return nullptr;
	}

	UBlueprint* NewBP = FKismetEditorUtilities::CreateBlueprint(
		ParentClass,
		Package,
		FName(*Name),
		BPTYPE_Normal,
		UBlueprint::StaticClass(),
		UBlueprintGeneratedClass::StaticClass(),
		FName(TEXT("SynapseBridge")));
	if (!NewBP)
	{
		OutError = TEXT("FKismetEditorUtilities::CreateBlueprint failed.");
		return nullptr;
	}

	FString CommentText;
	if (Params->TryGetStringField(TEXT("comment"), CommentText) && !CommentText.IsEmpty() && NewBP->UbergraphPages.Num() > 0)
	{
		FString IgnoredErr;
		AddCommentBoxToGraph(NewBP->UbergraphPages[0], CommentText, {}, nullptr, FLinearColor(0.15f, 0.45f, 0.8f, 1.0f), IgnoredErr);
	}

	FAssetRegistryModule::AssetCreated(NewBP);
	const bool bSave = Params->HasField(TEXT("save")) && Params->GetBoolField(TEXT("save"));
	TSharedPtr<FJsonObject> Res = CompileAndSummarizeBlueprint(NewBP, bSave);

	FString AgentName;
	Params->TryGetStringField(TEXT("agent"), AgentName);
	FSynapseMemoryStore::Get().AppendEvent(AgentName, TEXT("blueprint.create"), FString::Printf(TEXT("Created Blueprint %s (%s)"), *FullPkgName, *ParentClass->GetName()), {NewBP->GetPathName()});
	return Res;
}

TSharedPtr<FJsonObject> SynapseBlueprintOps::InspectBlueprint(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	FString AssetPath;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("assetPath"), AssetPath))
	{
		OutError = TEXT("Required param: assetPath");
		return nullptr;
	}
	UBlueprint* BP = LoadBlueprintAsset(AssetPath, OutError);
	if (!BP)
	{
		return nullptr;
	}

	const bool bIncludeSubgraphs = !Params->HasField(TEXT("includeSubgraphs")) || Params->GetBoolField(TEXT("includeSubgraphs"));
	const bool bIncludeMacros = !Params->HasField(TEXT("includeMacros")) || Params->GetBoolField(TEXT("includeMacros"));
	int32 MaxDepth = 8;
	double RawDepth = 8.0;
	if (Params->TryGetNumberField(TEXT("maxDepth"), RawDepth))
	{
		MaxDepth = FMath::Clamp(static_cast<int32>(RawDepth), 0, 32);
	}

	TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("assetPath"), BP->GetPathName());
	Out->SetStringField(TEXT("parentClass"), BP->ParentClass ? BP->ParentClass->GetPathName() : TEXT(""));
	Out->SetStringField(TEXT("blueprintType"), UEnum::GetValueAsString(BP->BlueprintType));

	// Variables
	TArray<TSharedPtr<FJsonValue>> VarsJson;
	for (const FBPVariableDescription& Var : BP->NewVariables)
	{
		TSharedPtr<FJsonObject> VObj = MakeShared<FJsonObject>();
		VObj->SetStringField(TEXT("name"), Var.VarName.ToString());
		VObj->SetStringField(TEXT("category"), Var.Category.ToString());
		VObj->SetStringField(TEXT("pinCategory"), Var.VarType.PinCategory.ToString());
		if (Var.VarType.PinSubCategoryObject.IsValid())
		{
			VObj->SetStringField(TEXT("subCategoryObject"), Var.VarType.PinSubCategoryObject->GetPathName());
		}
		VObj->SetBoolField(TEXT("isArray"), Var.VarType.IsArray());
		VObj->SetBoolField(TEXT("instanceEditable"), (Var.PropertyFlags & CPF_DisableEditOnInstance) == 0);
		VObj->SetBoolField(TEXT("replicated"), (Var.PropertyFlags & CPF_Net) != 0);
		if (!Var.DefaultValue.IsEmpty())
		{
			VObj->SetStringField(TEXT("defaultValue"), Var.DefaultValue);
		}
		VarsJson.Add(MakeShared<FJsonValueObject>(VObj));
	}
	Out->SetArrayField(TEXT("variables"), VarsJson);

	// SCS Components
	TArray<TSharedPtr<FJsonValue>> CompsJson;
	if (BP->SimpleConstructionScript)
	{
		for (USCS_Node* SCSNode : BP->SimpleConstructionScript->GetAllNodes())
		{
			if (!SCSNode)
			{
				continue;
			}
			TSharedPtr<FJsonObject> CObj = MakeShared<FJsonObject>();
			CObj->SetStringField(TEXT("name"), SCSNode->GetVariableName().ToString());
			CObj->SetStringField(TEXT("class"), SCSNode->ComponentClass ? SCSNode->ComponentClass->GetPathName() : TEXT(""));
			if (SCSNode->ComponentTemplate)
			{
				CObj->SetStringField(TEXT("templateName"), SCSNode->ComponentTemplate->GetName());
			}
			CompsJson.Add(MakeShared<FJsonValueObject>(CObj));
		}
	}
	Out->SetArrayField(TEXT("components"), CompsJson);

	// Graphs (Ubergraphs + Functions + Macros + Delegates, recursively unwrapping collapsed & macros)
	TSet<UEdGraph*> Visited;
	auto SerializeGraphList = [&](const TArray<TObjectPtr<UEdGraph>>& List, const FString& Kind)
	{
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (UEdGraph* G : List)
		{
			if (TSharedPtr<FJsonObject> GObj = SerializeGraphRecursive(G, Visited, 0, MaxDepth, bIncludeSubgraphs, bIncludeMacros))
			{
				GObj->SetStringField(TEXT("kind"), Kind);
				Arr.Add(MakeShared<FJsonValueObject>(GObj));
			}
		}
		return Arr;
	};

	Out->SetArrayField(TEXT("ubergraphs"), SerializeGraphList(BP->UbergraphPages, TEXT("EventGraph")));
	Out->SetArrayField(TEXT("functions"), SerializeGraphList(BP->FunctionGraphs, TEXT("Function")));
	Out->SetArrayField(TEXT("macros"), SerializeGraphList(BP->MacroGraphs, TEXT("Macro")));
	Out->SetArrayField(TEXT("delegates"), SerializeGraphList(BP->DelegateSignatureGraphs, TEXT("Delegate")));
	return Out;
}

TSharedPtr<FJsonObject> SynapseBlueprintOps::ModifyBlueprint(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	FString AssetPath;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("assetPath"), AssetPath))
	{
		OutError = TEXT("Required param: assetPath");
		return nullptr;
	}
	UBlueprint* BP = LoadBlueprintAsset(AssetPath, OutError);
	if (!BP)
	{
		return nullptr;
	}

	FScopedTransaction Tx(NSLOCTEXT("SynapseBridge", "ModifyBlueprint", "SynapseBridge Modify Blueprint"));
	BP->Modify();

	// 1. Optional variables to add
	const TArray<TSharedPtr<FJsonValue>>* VarsToAdd = nullptr;
	if (Params->TryGetArrayField(TEXT("addVariables"), VarsToAdd) && VarsToAdd)
	{
		for (const auto& V : *VarsToAdd)
		{
			TSharedPtr<FJsonObject> VObj = V->AsObject();
			if (!VObj.IsValid())
			{
				continue;
			}
			FString VarName, TypeSpec = TEXT("float"), DefaultVal, Category;
			if (!VObj->TryGetStringField(TEXT("name"), VarName))
			{
				continue;
			}
			VObj->TryGetStringField(TEXT("type"), TypeSpec);
			const bool bIsArray = VObj->HasField(TEXT("isArray")) && VObj->GetBoolField(TEXT("isArray"));
			FEdGraphPinType PinType;
			if (!ParsePinTypeFromString(TypeSpec, PinType, bIsArray))
			{
				OutError = FString::Printf(TEXT("Unsupported variable type: %s"), *TypeSpec);
				return nullptr;
			}
			FBlueprintEditorUtils::AddMemberVariable(BP, FName(*VarName), PinType);
			if (VObj->TryGetStringField(TEXT("category"), Category))
			{
				FBlueprintEditorUtils::SetBlueprintVariableCategory(BP, FName(*VarName), nullptr, FText::FromString(Category));
			}
			if (VObj->HasField(TEXT("instanceEditable")) && VObj->GetBoolField(TEXT("instanceEditable")))
			{
				FBlueprintEditorUtils::SetBlueprintOnlyEditableFlag(BP, FName(*VarName), false);
			}
			if (VObj->TryGetStringField(TEXT("defaultValue"), DefaultVal))
			{
				const int32 Idx = FBlueprintEditorUtils::FindNewVariableIndex(BP, FName(*VarName));
				if (Idx != INDEX_NONE)
				{
					BP->NewVariables[Idx].DefaultValue = DefaultVal;
				}
			}
		}
	}

	// 2. Optional SCS components to add
	const TArray<TSharedPtr<FJsonValue>>* CompsToAdd = nullptr;
	if (Params->TryGetArrayField(TEXT("addComponents"), CompsToAdd) && CompsToAdd && BP->SimpleConstructionScript)
	{
		for (const auto& C : *CompsToAdd)
		{
			TSharedPtr<FJsonObject> CObj = C->AsObject();
			if (!CObj.IsValid())
			{
				continue;
			}
			FString CompName, ClassSpec;
			if (!CObj->TryGetStringField(TEXT("name"), CompName) || !CObj->TryGetStringField(TEXT("componentClass"), ClassSpec))
			{
				continue;
			}
			UClass* CompCls = ResolveClassByName(ClassSpec);
			if (!CompCls || !CompCls->IsChildOf(UActorComponent::StaticClass()))
			{
				OutError = FString::Printf(TEXT("Invalid componentClass: %s"), *ClassSpec);
				return nullptr;
			}
			USCS_Node* NewNode = BP->SimpleConstructionScript->CreateNode(CompCls, FName(*CompName));
			FString ParentComp;
			if (CObj->TryGetStringField(TEXT("parentName"), ParentComp))
			{
				if (USCS_Node* ParentNode = BP->SimpleConstructionScript->FindSCSNode(FName(*ParentComp)))
				{
					ParentNode->AddChildNode(NewNode);
				}
				else
				{
					BP->SimpleConstructionScript->AddNode(NewNode);
				}
			}
			else
			{
				BP->SimpleConstructionScript->AddNode(NewNode);
			}
		}
	}

	// 3. Target graph operations (nodes, pin defaults, connections, comments)
	FString GraphName;
	Params->TryGetStringField(TEXT("graphName"), GraphName);
	UEdGraph* TargetGraph = FindGraphInBlueprint(BP, GraphName);
	if (!TargetGraph)
	{
		OutError = FString::Printf(TEXT("Graph not found: %s"), *GraphName);
		return nullptr;
	}
	TargetGraph->Modify();

	TMap<FString, UEdGraphNode*> RefIdToNode;
	TArray<TSharedPtr<FJsonValue>> CreatedNodesJson;

	const TArray<TSharedPtr<FJsonValue>>* NodesToAdd = nullptr;
	if (Params->TryGetArrayField(TEXT("addNodes"), NodesToAdd) && NodesToAdd)
	{
		for (const auto& Item : *NodesToAdd)
		{
			TSharedPtr<FJsonObject> NObj = Item->AsObject();
			if (!NObj.IsValid())
			{
				continue;
			}
			FString Kind = TEXT("CallFunction"), RefId;
			NObj->TryGetStringField(TEXT("kind"), Kind);
			NObj->TryGetStringField(TEXT("id"), RefId);
			double PosX = 0.0, PosY = 0.0;
			NObj->TryGetNumberField(TEXT("posX"), PosX);
			NObj->TryGetNumberField(TEXT("posY"), PosY);

			UEdGraphNode* Spawned = nullptr;
			if (Kind.Equals(TEXT("CallFunction"), ESearchCase::IgnoreCase))
			{
				FString TargetClsName, FuncName;
				NObj->TryGetStringField(TEXT("targetClass"), TargetClsName);
				NObj->TryGetStringField(TEXT("functionName"), FuncName);
				UClass* Cls = ResolveClassByName(TargetClsName);
				UFunction* Func = Cls ? Cls->FindFunctionByName(FName(*FuncName)) : nullptr;
				if (!Func)
				{
					OutError = FString::Printf(TEXT("Function %s::%s not found"), *TargetClsName, *FuncName);
					return nullptr;
				}
				UK2Node_CallFunction* CallNode = NewObject<UK2Node_CallFunction>(TargetGraph);
				CallNode->CreateNewGuid();
				CallNode->SetFromFunction(Func);
				CallNode->NodePosX = static_cast<int32>(PosX);
				CallNode->NodePosY = static_cast<int32>(PosY);
				TargetGraph->AddNode(CallNode, false, false);
				CallNode->AllocateDefaultPins();
				Spawned = CallNode;
			}
			else if (Kind.Equals(TEXT("CustomEvent"), ESearchCase::IgnoreCase))
			{
				FString EventName = TEXT("CustomEvent");
				NObj->TryGetStringField(TEXT("eventName"), EventName);
				UK2Node_CustomEvent* EvNode = NewObject<UK2Node_CustomEvent>(TargetGraph);
				EvNode->CreateNewGuid();
				EvNode->CustomFunctionName = FName(*EventName);
				EvNode->NodePosX = static_cast<int32>(PosX);
				EvNode->NodePosY = static_cast<int32>(PosY);
				TargetGraph->AddNode(EvNode, false, false);
				EvNode->AllocateDefaultPins();
				Spawned = EvNode;
			}
			else if (Kind.Equals(TEXT("Event"), ESearchCase::IgnoreCase))
			{
				FString EventName = TEXT("ReceiveBeginPlay"), TargetClsName = TEXT("Actor");
				NObj->TryGetStringField(TEXT("eventName"), EventName);
				NObj->TryGetStringField(TEXT("targetClass"), TargetClsName);
				UClass* EvCls = ResolveClassByName(TargetClsName);
				if (!EvCls)
				{
					EvCls = BP->ParentClass ? BP->ParentClass.Get() : AActor::StaticClass();
				}
				UK2Node_Event* EvNode = NewObject<UK2Node_Event>(TargetGraph);
				EvNode->CreateNewGuid();
				EvNode->EventReference.SetExternalMember(FName(*EventName), EvCls);
				EvNode->bOverrideFunction = true;
				EvNode->NodePosX = static_cast<int32>(PosX);
				EvNode->NodePosY = static_cast<int32>(PosY);
				TargetGraph->AddNode(EvNode, false, false);
				EvNode->AllocateDefaultPins();
				Spawned = EvNode;
			}
			else if (Kind.Equals(TEXT("VariableGet"), ESearchCase::IgnoreCase))
			{
				FString VarName;
				NObj->TryGetStringField(TEXT("variableName"), VarName);
				UK2Node_VariableGet* GetNode = NewObject<UK2Node_VariableGet>(TargetGraph);
				GetNode->CreateNewGuid();
				GetNode->VariableReference.SetSelfMember(FName(*VarName));
				GetNode->NodePosX = static_cast<int32>(PosX);
				GetNode->NodePosY = static_cast<int32>(PosY);
				TargetGraph->AddNode(GetNode, false, false);
				GetNode->AllocateDefaultPins();
				Spawned = GetNode;
			}
			else if (Kind.Equals(TEXT("VariableSet"), ESearchCase::IgnoreCase))
			{
				FString VarName;
				NObj->TryGetStringField(TEXT("variableName"), VarName);
				UK2Node_VariableSet* SetNode = NewObject<UK2Node_VariableSet>(TargetGraph);
				SetNode->CreateNewGuid();
				SetNode->VariableReference.SetSelfMember(FName(*VarName));
				SetNode->NodePosX = static_cast<int32>(PosX);
				SetNode->NodePosY = static_cast<int32>(PosY);
				TargetGraph->AddNode(SetNode, false, false);
				SetNode->AllocateDefaultPins();
				Spawned = SetNode;
			}
			else if (Kind.Equals(TEXT("Branch"), ESearchCase::IgnoreCase))
			{
				UK2Node_IfThenElse* BrNode = NewObject<UK2Node_IfThenElse>(TargetGraph);
				BrNode->CreateNewGuid();
				BrNode->NodePosX = static_cast<int32>(PosX);
				BrNode->NodePosY = static_cast<int32>(PosY);
				TargetGraph->AddNode(BrNode, false, false);
				BrNode->AllocateDefaultPins();
				Spawned = BrNode;
			}
			else if (Kind.Equals(TEXT("Sequence"), ESearchCase::IgnoreCase))
			{
				UK2Node_ExecutionSequence* SeqNode = NewObject<UK2Node_ExecutionSequence>(TargetGraph);
				SeqNode->CreateNewGuid();
				SeqNode->NodePosX = static_cast<int32>(PosX);
				SeqNode->NodePosY = static_cast<int32>(PosY);
				TargetGraph->AddNode(SeqNode, false, false);
				SeqNode->AllocateDefaultPins();
				Spawned = SeqNode;
			}
			else if (Kind.Equals(TEXT("Composite"), ESearchCase::IgnoreCase) || Kind.Equals(TEXT("CollapsedGraph"), ESearchCase::IgnoreCase))
			{
				FString Title = TEXT("CollapsedGraph");
				NObj->TryGetStringField(TEXT("title"), Title);
				UK2Node_Composite* CompNode = NewObject<UK2Node_Composite>(TargetGraph);
				CompNode->CreateNewGuid();
				CompNode->NodePosX = static_cast<int32>(PosX);
				CompNode->NodePosY = static_cast<int32>(PosY);
				TargetGraph->AddNode(CompNode, false, false);
				CompNode->PostPlacedNewNode();
				CompNode->OnRenameNode(Title);
				CompNode->AllocateDefaultPins();
				Spawned = CompNode;
			}

			if (Spawned)
			{
				FString NodeComment;
				if (NObj->TryGetStringField(TEXT("comment"), NodeComment) && !NodeComment.IsEmpty())
				{
					Spawned->NodeComment = NodeComment;
				}
				if (!RefId.IsEmpty())
				{
					RefIdToNode.Add(RefId, Spawned);
				}
				TSharedPtr<FJsonObject> CreatedObj = MakeShared<FJsonObject>();
				CreatedObj->SetStringField(TEXT("id"), RefId);
				CreatedObj->SetStringField(TEXT("nodeGuid"), Spawned->NodeGuid.ToString());
				CreatedObj->SetStringField(TEXT("title"), Spawned->GetNodeTitle(ENodeTitleType::ListView).ToString());
				CreatedNodesJson.Add(MakeShared<FJsonValueObject>(CreatedObj));
			}
		}
	}

	auto ResolveNode = [&](const FString& Key) -> UEdGraphNode*
	{
		if (UEdGraphNode** Mapped = RefIdToNode.Find(Key))
		{
			return *Mapped;
		}
		return FindNodeByGuidOrName(TargetGraph, Key);
	};

	const TArray<TSharedPtr<FJsonValue>>* PinDefaults = nullptr;
	if (Params->TryGetArrayField(TEXT("setPinDefaults"), PinDefaults) && PinDefaults)
	{
		for (const auto& Item : *PinDefaults)
		{
			TSharedPtr<FJsonObject> DObj = Item->AsObject();
			if (!DObj.IsValid())
			{
				continue;
			}
			FString NodeId, PinName, Value;
			if (!DObj->TryGetStringField(TEXT("nodeId"), NodeId) || !DObj->TryGetStringField(TEXT("pinName"), PinName) || !DObj->TryGetStringField(TEXT("value"), Value))
			{
				continue;
			}
			if (UEdGraphNode* Node = ResolveNode(NodeId))
			{
				if (UEdGraphPin* Pin = Node->FindPin(FName(*PinName)))
				{
					TargetGraph->GetSchema()->TrySetDefaultValue(*Pin, Value);
				}
			}
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* Connections = nullptr;
	if (Params->TryGetArrayField(TEXT("connectPins"), Connections) && Connections)
	{
		for (const auto& Item : *Connections)
		{
			TSharedPtr<FJsonObject> LObj = Item->AsObject();
			if (!LObj.IsValid())
			{
				continue;
			}
			FString FromId, FromPinName, ToId, ToPinName;
			if (!LObj->TryGetStringField(TEXT("fromNodeId"), FromId) ||
				!LObj->TryGetStringField(TEXT("fromPin"), FromPinName) ||
				!LObj->TryGetStringField(TEXT("toNodeId"), ToId) ||
				!LObj->TryGetStringField(TEXT("toPin"), ToPinName))
			{
				continue;
			}
			UEdGraphNode* FromNode = ResolveNode(FromId);
			UEdGraphNode* ToNode = ResolveNode(ToId);
			UEdGraphPin* FromPin = FromNode ? FromNode->FindPin(FName(*FromPinName)) : nullptr;
			UEdGraphPin* ToPin = ToNode ? ToNode->FindPin(FName(*ToPinName)) : nullptr;
			if (!FromPin || !ToPin)
			{
				OutError = FString::Printf(TEXT("Pin connection failed: %s.%s -> %s.%s"), *FromId, *FromPinName, *ToId, *ToPinName);
				return nullptr;
			}
			TargetGraph->GetSchema()->TryCreateConnection(FromPin, ToPin);
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* Comments = nullptr;
	TArray<TSharedPtr<FJsonValue>> CreatedCommentsJson;
	if (Params->TryGetArrayField(TEXT("addComments"), Comments) && Comments)
	{
		for (const auto& Item : *Comments)
		{
			TSharedPtr<FJsonObject> CObj = Item->AsObject();
			if (!CObj.IsValid())
			{
				continue;
			}
			FString Text;
			if (!CObj->TryGetStringField(TEXT("text"), Text))
			{
				continue;
			}
			TArray<FString> ResolvedTargetGuids;
			const TArray<TSharedPtr<FJsonValue>>* NodeRefs = nullptr;
			if (CObj->TryGetArrayField(TEXT("nodeIds"), NodeRefs) && NodeRefs)
			{
				for (const auto& Ref : *NodeRefs)
				{
					if (UEdGraphNode* Resolved = ResolveNode(Ref->AsString()))
					{
						ResolvedTargetGuids.Add(Resolved->NodeGuid.ToString());
					}
				}
			}
			const TSharedPtr<FJsonObject>* BoundsObj = nullptr;
			CObj->TryGetObjectField(TEXT("bounds"), BoundsObj);
			const TSharedPtr<FJsonObject>* ColorObj = nullptr;
			CObj->TryGetObjectField(TEXT("color"), ColorObj);
			const FLinearColor CColor = SynapseJson::JsonToColor(ColorObj ? *ColorObj : nullptr);
			FString IgnoredErr;
			if (TSharedPtr<FJsonObject> CRes = AddCommentBoxToGraph(
					TargetGraph, Text, ResolvedTargetGuids, BoundsObj ? *BoundsObj : nullptr, CColor, IgnoredErr))
			{
				CreatedCommentsJson.Add(MakeShared<FJsonValueObject>(CRes));
			}
		}
	}

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
	const bool bSave = Params->HasField(TEXT("save")) && Params->GetBoolField(TEXT("save"));
	TSharedPtr<FJsonObject> Out = CompileAndSummarizeBlueprint(BP, bSave);
	Out->SetArrayField(TEXT("createdNodes"), CreatedNodesJson);
	Out->SetArrayField(TEXT("createdComments"), CreatedCommentsJson);

	FString AgentName;
	Params->TryGetStringField(TEXT("agent"), AgentName);
	FSynapseMemoryStore::Get().AppendEvent(AgentName, TEXT("blueprint.modify"), FString::Printf(TEXT("Modified Blueprint %s (graph=%s, nodes+%d, comments+%d)"), *BP->GetName(), *TargetGraph->GetName(), CreatedNodesJson.Num(), CreatedCommentsJson.Num()), {BP->GetPathName()});
	return Out;
}
