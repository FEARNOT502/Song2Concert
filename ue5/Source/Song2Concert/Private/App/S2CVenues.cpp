#include "App/S2CVenues.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Song2Concert.h"

namespace
{
	TSharedPtr<FJsonValue> ReadJson(const FString& File)
	{
		FString Text;
		TSharedPtr<FJsonValue> V;
		if (FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("NonAssets/Venues") / File)))
		{
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), V);
		}
		return V;
	}

	// the web picker's short count: 300, 1.8k, 2k, 15k, 22.5k, 45k, 90k
	FString ShortCount(const FString& Capacity)
	{
		FString Digits;
		for (TCHAR C : Capacity)
		{
			if (FChar::IsDigit(C)) Digits.AppendChar(C);
			else if (C == ',' ) continue;
			else if (!Digits.IsEmpty()) break;
		}
		const int32 N = FCString::Atoi(*Digits);
		if (N < 1000) return FString::FromInt(N);
		const double K = FMath::RoundToDouble(N / 100.0) / 10.0;
		return FMath::IsNearlyEqual(K, FMath::RoundToDouble(K)) ? FString::Printf(TEXT("%dk"), int32(K)) : FString::Printf(TEXT("%.1fk"), K);
	}
}

const S2C::FVenueCatalog& S2C::FVenueCatalog::Get()
{
	static FVenueCatalog Catalog = [] { FVenueCatalog C; C.Load(); return C; }();
	return Catalog;
}

void S2C::FVenueCatalog::Load()
{
	if (const TSharedPtr<FJsonValue> V = ReadJson(TEXT("venues.json")))
	{
		for (const TSharedPtr<FJsonValue>& Item : V->AsArray())
		{
			const TSharedPtr<FJsonObject> O = Item->AsObject();
			FVenueInfo I;
			I.Id = O->GetStringField(TEXT("id"));
			I.Name = O->GetStringField(TEXT("name"));
			O->TryGetStringField(TEXT("type"), I.Type);
			I.Capacity = O->GetStringField(TEXT("capacity"));
			I.Short = ShortCount(I.Capacity);
			if (const TSharedPtr<FJsonObject>* A; O->TryGetObjectField(TEXT("acoustics"), A))
			{
				(*A)->TryGetStringField(TEXT("rt60"), I.Rt60);
				// every figure as data.js writes it (the FOH room monitor shows them)
				for (const auto& [K, Val] : (*A)->Values) { FString Str; if (Val->TryGetString(Str)) I.Acoustics.Add(FString(K), Str); }
			}
			if (const TSharedPtr<FJsonObject>* P; O->TryGetObjectField(TEXT("position"), P))
			{
				(*P)->TryGetStringField(TEXT("distance"), I.Distance);
				(*P)->TryGetStringField(TEXT("firstReflection"), I.FirstReflection);
				double Wet = 62;
				if ((*P)->TryGetNumberField(TEXT("wet"), Wet)) I.Wet = float(Wet);
			}
			I.bAvailable = I.Id == TEXT("dome");
			I.Floor = I.Id == TEXT("dome") ? TEXT("Seated floor") : TEXT("");
			Venues.Add(I);
		}
	}
	if (const TSharedPtr<FJsonValue> V = ReadJson(TEXT("dome-general-seats.json")))
	{
		const TSharedPtr<FJsonObject> O = V->AsObject();
		for (const TSharedPtr<FJsonValue>& B : O->GetArrayField(TEXT("blocks"))) Blocks.Add(B->AsString());
		const TSharedPtr<FJsonObject> Seats = O->GetObjectField(TEXT("seats"));
		for (const FString& Block : Blocks)
		{
			const TSharedPtr<FJsonObject>* RowsObj = nullptr;
			if (!Seats->TryGetObjectField(Block, RowsObj)) continue;
			TArray<TPair<int32, TArray<FSeat>>>& Out = Rows.Add(Block);
			for (const auto& [RowKey, RowVal] : (*RowsObj)->Values)
			{
				TArray<FSeat> List;
				for (const TSharedPtr<FJsonValue>& S : RowVal->AsArray())
				{
					const TArray<TSharedPtr<FJsonValue>>& A = S->AsArray();
					FSeat Seat;
					Seat.Num = int32(A[0]->AsNumber());
					Seat.Web = FVector(A[1]->AsNumber(), A[2]->AsNumber(), A[3]->AsNumber());
					Seat.Yaw = A[4]->AsNumber();
					Seat.bStanding = A[5]->AsNumber() != 0;
					List.Add(Seat);
				}
				Out.Add({ FCString::Atoi(*FString(*RowKey)), MoveTemp(List) });
			}
			Out.Sort([](const TPair<int32, TArray<FSeat>>& A, const TPair<int32, TArray<FSeat>>& B) { return A.Key < B.Key; });
		}
		const TArray<TSharedPtr<FJsonValue>>* T = nullptr;
		if (O->TryGetArrayField(TEXT("stageTarget"), T) && T->Num() == 3) StageTarget = FVector((*T)[0]->AsNumber(), (*T)[1]->AsNumber(), (*T)[2]->AsNumber());
		if (const TSharedPtr<FJsonObject>* E; O->TryGetObjectField(TEXT("eye"), E))
		{
			(*E)->TryGetNumberField(TEXT("sit"), Sit);
			(*E)->TryGetNumberField(TEXT("stand"), Stand);
			Stand = 1.71;   // the user's standing eye (the web's 1.6), as the walk's
			(*E)->TryGetNumberField(TEXT("back"), Back);
		}
	}
	UE_LOG(LogSong2Concert, Log, TEXT("Venues: %d rooms, dome %d blocks"), Venues.Num(), Blocks.Num());
}

const S2C::FSeat* S2C::FVenueCatalog::Find(const FString& Block, int32 Row, int32 Num) const
{
	if (const auto* R = Rows.Find(Block))
	{
		for (const auto& [RowNum, Seats] : *R)
		{
			if (RowNum != Row) continue;
			return Seats.FindByPredicate([Num](const FSeat& S) { return S.Num == Num; });
		}
	}
	return nullptr;
}

FVector S2C::FVenueCatalog::EyeUE(const FSeat& Seat) const
{
	const double X = Seat.Web.X - FMath::Sin(Seat.Yaw) * Back, Z = Seat.Web.Z - FMath::Cos(Seat.Yaw) * Back;
	const double Y = Seat.Web.Y + (Seat.bStanding ? Stand : Sit);
	return FVector(X * 100, Z * 100, Y * 100);
}
