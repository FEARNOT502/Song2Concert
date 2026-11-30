#include "App/S2CVenues.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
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

namespace
{
	TArray<S2C::FRoom> MakeRooms()
	{
		// docs/ue5/VENUE-PORT-HANDOFF.md: the maps and data keys each port wrote
		struct FRow { const TCHAR* Venue; const TCHAR* Mode; const TCHAR* Label; const TCHAR* Map; const TCHAR* Seats; const TCHAR* MapKey; const TCHAR* View; };
		static const FRow Table[] = {
			{ TEXT("dome"), TEXT("general"), TEXT("GENERAL"), TEXT("TokyoDomeGeneral"), TEXT("dome-general"), TEXT("dome"), TEXT("") },
			{ TEXT("dome"), TEXT("360"), TEXT("360"), TEXT("TokyoDome360"), TEXT("dome-360"), TEXT("dome-360"), TEXT("dome-360") },
			{ TEXT("arena"), TEXT("general"), TEXT("GENERAL"), TEXT("Arena"), TEXT("arena"), TEXT("arena"), TEXT("arena") },
			{ TEXT("arena"), TEXT("360"), TEXT("360"), TEXT("Arena360"), TEXT("arena-360"), TEXT("arena-360"), TEXT("arena-360") },
			{ TEXT("stadium"), TEXT("general"), TEXT("GENERAL"), TEXT("Stadium"), TEXT("stadium"), TEXT("stadium"), TEXT("stadium") },
			{ TEXT("stadium"), TEXT("360"), TEXT("360"), TEXT("Stadium360"), TEXT("stadium-360"), TEXT("stadium-360"), TEXT("stadium-360") },
			{ TEXT("gymnastic-arena"), TEXT("general"), TEXT("GENERAL"), TEXT("KspoDome"), TEXT("kspo"), TEXT("kspo"), TEXT("kspo") },
			{ TEXT("gymnastic-arena"), TEXT("360"), TEXT("360"), TEXT("KspoDome360"), TEXT("kspo-360"), TEXT("kspo-360"), TEXT("kspo-360") },
			{ TEXT("theater"), TEXT("general"), TEXT("GENERAL"), TEXT("Theater"), TEXT("theater"), TEXT("theater"), TEXT("theater") },
			{ TEXT("theater"), TEXT("op"), TEXT("OP"), TEXT("TheaterOp"), TEXT("theater-op"), TEXT("theater-op"), TEXT("theater-op") },
			{ TEXT("club"), TEXT("general"), TEXT("GENERAL"), TEXT("Club"), TEXT(""), TEXT(""), TEXT("club") },
		};
		TArray<S2C::FRoom> Out;
		for (const FRow& R : Table)
		{
			S2C::FRoom Room{ R.Venue, R.Mode, R.Label, R.Map, R.Seats, R.MapKey, R.View };
			// data.js audioVenueForMode: KSPO's 360 has its own room (the round PA); every other mode shares its venue's
			Room.AudioId = Room.VenueId == TEXT("gymnastic-arena") && Room.Mode == TEXT("360") ? FString(TEXT("gymnastic-arena-360")) : Room.VenueId;
			// KSPO DOME read too dark, stopped and playing (the user, 2026-11-30)
			if (Room.VenueId == TEXT("gymnastic-arena")) { Room.HouseBoost = 1.7f; Room.ExposureBoost = .6f; }
			Room.bInBuild = FPackageName::DoesPackageExist(Room.MapPath());
			Out.Add(Room);
		}
		return Out;
	}

	FString GCurrentMap = TEXT("TokyoDomeGeneral");
}

const TArray<S2C::FRoom>& S2C::FVenueCatalog::Rooms()
{
	static const TArray<FRoom> List = MakeRooms();
	return List;
}

const S2C::FRoom* S2C::FVenueCatalog::FindRoom(const FString& VenueId, const FString& Mode)
{
	return Rooms().FindByPredicate([&](const FRoom& R) { return R.VenueId == VenueId && R.Mode == Mode; });
}

const S2C::FRoom* S2C::FVenueCatalog::RoomForMap(const FString& MapName)
{
	return Rooms().FindByPredicate([&](const FRoom& R) { return R.Map == MapName; });
}

void S2C::FVenueCatalog::SetCurrentMap(const FString& MapName)
{
	if (RoomForMap(MapName)) GCurrentMap = MapName;
	UE_LOG(LogSong2Concert, Log, TEXT("Venues: map %s, room %s %s"), *MapName, *Current().VenueId, *Current().Mode);
}

const S2C::FRoom& S2C::FVenueCatalog::Current()
{
	const FRoom* R = RoomForMap(GCurrentMap);
	return R ? *R : Rooms()[0];
}

const S2C::FVenueCatalog& S2C::FVenueCatalog::Get()
{
	return For(Current());
}

const S2C::FVenueCatalog& S2C::FVenueCatalog::For(const FRoom& Room)
{
	static TMap<FString, TUniquePtr<FVenueCatalog>> Cache;
	TUniquePtr<FVenueCatalog>& Slot = Cache.FindOrAdd(Room.Map);
	if (!Slot)
	{
		Slot = MakeUnique<FVenueCatalog>();
		Slot->Load(Room);
	}
	return *Slot;
}

void S2C::FVenueCatalog::Load(const FRoom& Room)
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
			I.bAvailable = Rooms().ContainsByPredicate([&](const FRoom& R) { return R.VenueId == I.Id && R.bInBuild; });
			I.Floor = I.Id == TEXT("dome") ? TEXT("Seated floor") : TEXT("");
			Venues.Add(I);
		}
	}
	auto Vec = [](const TSharedPtr<FJsonObject>& O, const TCHAR* Field, FVector& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* T = nullptr;
		if (O->TryGetArrayField(Field, T) && T->Num() == 3) Out = FVector((*T)[0]->AsNumber(), (*T)[1]->AsNumber(), (*T)[2]->AsNumber());
	};
	auto DefaultSeat = [this](const TSharedPtr<FJsonObject>& O)
	{
		const TSharedPtr<FJsonObject>* D = nullptr;
		if (!O->TryGetObjectField(TEXT("defaultSeat"), D)) return;
		FString Block;
		double Num = 0;
		if (!(*D)->TryGetStringField(TEXT("block"), Block) || !(*D)->TryGetNumberField(TEXT("num"), Num)) return;
		const TSharedPtr<FJsonValue> RowValue = (*D)->TryGetField(TEXT("row"));
		if (!RowValue) return;
		const FString RowText = RowValue->Type == EJson::Number ? FString::FromInt(int32(RowValue->AsNumber())) : RowValue->AsString();
		int32 Row = FCString::Atoi(*RowText);
		for (const auto& [Id, Name] : RowNames) if (Name == RowText) Row = Id;
		DefaultBlock = Block;
		DefaultRow = Row;
		DefaultNum = int32(Num);
	};
	if (!Room.SeatsKey.IsEmpty())
	{
		if (const TSharedPtr<FJsonValue> V = ReadJson(Room.SeatsKey + TEXT("-seats.json")))
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			for (const TSharedPtr<FJsonValue>& B : O->GetArrayField(TEXT("blocks"))) Blocks.Add(B->AsString());
			const TSharedPtr<FJsonObject> Seats = O->GetObjectField(TEXT("seats"));
			TMap<FString, int32> NamedRows;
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
					// a named row (the theater's "OP 1", "FAMILY") gets a key after every numbered one
					const FString Key(*RowKey);
					int32 Row = FCString::Atoi(*Key);
					if (!Key.IsNumeric())
					{
						const int32* Known = NamedRows.Find(Key);
						Row = Known ? *Known : NamedRows.Add(Key, 1000 + NamedRows.Num());
						RowNames.Add(Row, Key);
					}
					Out.Add({ Row, MoveTemp(List) });
				}
				Out.Sort([](const TPair<int32, TArray<FSeat>>& A, const TPair<int32, TArray<FSeat>>& B) { return A.Key < B.Key; });
			}
			Vec(O, TEXT("stageTarget"), StageTarget);
			if (const TSharedPtr<FJsonObject>* E; O->TryGetObjectField(TEXT("eye"), E))
			{
				(*E)->TryGetNumberField(TEXT("sit"), Sit);
				(*E)->TryGetNumberField(TEXT("back"), Back);
			}
			Stand = 1.71;   // the user's standing eye (the web's 1.6), as the walk's
			DefaultSeat(O);
		}
	}
	if (!Room.ViewKey.IsEmpty())
	{
		if (const TSharedPtr<FJsonValue> V = ReadJson(Room.ViewKey + TEXT(".ue.json")))
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			Vec(O, TEXT("fohEye"), FohEye);
			if (Blocks.IsEmpty()) Vec(O, TEXT("stageTarget"), StageTarget);
			if (DefaultBlock == TEXT("FOH")) DefaultSeat(O);
		}
	}
	// the dome's GENERAL: the web enters at A25 row 6 seat 4 (the map's camera, the crowd's empty place)
	if (Room.SeatsKey == TEXT("dome-general") && DefaultBlock == TEXT("FOH")) { DefaultBlock = TEXT("A25"); DefaultRow = 6; DefaultNum = 4; }
	UE_LOG(LogSong2Concert, Log, TEXT("Venues: %s %s (%s): %d blocks, default %s %d %d, FOH eye %s"), *Room.VenueId, *Room.Mode, *Room.Map,
		Blocks.Num(), *DefaultBlock, DefaultRow, DefaultNum, *FohEye.ToCompactString());
}

FString S2C::FVenueCatalog::RowLabel(int32 Row) const
{
	const FString* Name = RowNames.Find(Row);
	return Name ? *Name : FString::FromInt(Row);
}

FVector S2C::FVenueCatalog::FohEyeUE() const
{
	return FVector(FohEye.X * 100, FohEye.Z * 100, (FohEye.Y + (1.71 - 1.6)) * 100);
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
