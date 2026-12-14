// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace SynapseJson
{
	inline TSharedPtr<FJsonObject> ParseObject(const FString& Text)
	{
		TSharedPtr<FJsonObject> Obj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (FJsonSerializer::Deserialize(Reader, Obj) && Obj.IsValid())
		{
			return Obj;
		}
		return nullptr;
	}

	inline FString Serialize(const TSharedPtr<FJsonObject>& Obj, bool bPretty = false)
	{
		if (!Obj.IsValid())
		{
			return TEXT("{}");
		}
		FString Out;
		if (bPretty)
		{
			const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer =
				TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Out);
			FJsonSerializer::Serialize(Obj.ToSharedRef(), Writer);
		}
		else
		{
			const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
				TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
			FJsonSerializer::Serialize(Obj.ToSharedRef(), Writer);
		}
		return Out;
	}

	inline TSharedPtr<FJsonObject> VectorToJson(const FVector& V)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("x"), V.X);
		Obj->SetNumberField(TEXT("y"), V.Y);
		Obj->SetNumberField(TEXT("z"), V.Z);
		return Obj;
	}

	inline FVector JsonToVector(const TSharedPtr<FJsonObject>& Obj, const FVector& DefaultVal = FVector::ZeroVector)
	{
		if (!Obj.IsValid())
		{
			return DefaultVal;
		}
		double X = DefaultVal.X, Y = DefaultVal.Y, Z = DefaultVal.Z;
		Obj->TryGetNumberField(TEXT("x"), X);
		Obj->TryGetNumberField(TEXT("y"), Y);
		Obj->TryGetNumberField(TEXT("z"), Z);
		return FVector(X, Y, Z);
	}

	inline TSharedPtr<FJsonObject> RotatorToJson(const FRotator& R)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("pitch"), R.Pitch);
		Obj->SetNumberField(TEXT("yaw"), R.Yaw);
		Obj->SetNumberField(TEXT("roll"), R.Roll);
		return Obj;
	}

	inline FRotator JsonToRotator(const TSharedPtr<FJsonObject>& Obj, const FRotator& DefaultVal = FRotator::ZeroRotator)
	{
		if (!Obj.IsValid())
		{
			return DefaultVal;
		}
		double Pitch = DefaultVal.Pitch, Yaw = DefaultVal.Yaw, Roll = DefaultVal.Roll;
		Obj->TryGetNumberField(TEXT("pitch"), Pitch);
		Obj->TryGetNumberField(TEXT("yaw"), Yaw);
		Obj->TryGetNumberField(TEXT("roll"), Roll);
		return FRotator(Pitch, Yaw, Roll);
	}

	inline TSharedPtr<FJsonObject> TransformToJson(const FTransform& T)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetObjectField(TEXT("location"), VectorToJson(T.GetLocation()));
		Obj->SetObjectField(TEXT("rotation"), RotatorToJson(T.Rotator()));
		Obj->SetObjectField(TEXT("scale"), VectorToJson(T.GetScale3D()));
		return Obj;
	}

	inline FLinearColor JsonToColor(const TSharedPtr<FJsonObject>& Obj, const FLinearColor& DefaultVal = FLinearColor(0.2f, 0.45f, 0.85f, 1.0f))
	{
		if (!Obj.IsValid())
		{
			return DefaultVal;
		}
		double R = DefaultVal.R, G = DefaultVal.G, B = DefaultVal.B, A = DefaultVal.A;
		Obj->TryGetNumberField(TEXT("r"), R);
		Obj->TryGetNumberField(TEXT("g"), G);
		Obj->TryGetNumberField(TEXT("b"), B);
		Obj->TryGetNumberField(TEXT("a"), A);
		return FLinearColor(static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A));
	}
}
