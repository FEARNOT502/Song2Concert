#pragma once

// The venue picker's data (docs/ue5/export-venue-ui-data.mjs and each venue's export-seats.mjs →
// Content/NonAssets/Venues): the web's rooms with their facts, the rooms the UE port has (a venue in a mode, on its
// own map), and each room's seat catalog (block > row > seat, web metres) with the eye walk.js sitAt gives a seat.

#include "CoreMinimal.h"

namespace S2C
{
	struct FVenueInfo
	{
		FString Id, Name, Type, Capacity, Short, Rt60, Distance, FirstReflection, Floor;
		TMap<FString, FString> Acoustics;   // data.js acoustics: "rt60", "rt60 @125Hz", "bass ratio", "spaciousness", "warmth", "level"
		float Wet = 62.f;
		bool bAvailable = false;   // a map of it is in the build
	};

	/** A venue in one of its modes, on its own map (docs/ue5/VENUE-FRAMEWORK-PLAN.md). */
	struct FRoom
	{
		FString VenueId, Mode, ModeLabel, Map;   // Map: the short name, /Game/Maps/<Map>
		FString SeatsKey, MapKey, ViewKey;        // <SeatsKey>-seats.json, <MapKey>-block-map.json, <ViewKey>.ue.json ("" if none)
		FString AudioId;                          // the web's audio room (data.js audioVenueForMode): NonAssets/IR/<file>
		/** The room's impulse response under Content/: the web's IR for its audio room (docs/ue5/audio/export-room-ir.mjs). */
		FString ImpulseFile() const { return AudioId == TEXT("dome") ? FString(TEXT("NonAssets/IR/tokyo-dome-general.wav")) : TEXT("NonAssets/IR/") + AudioId + TEXT(".wav"); }
		bool bInBuild = false;
		float HouseBoost = 1.f;      // the house lights over the director's general gain (the user: KSPO too dark)
		float ExposureBoost = 0.f;   // EV added to the map's post-process exposure bias
		FString MapPath() const { return TEXT("/Game/Maps/") + Map; }
	};

	struct FSeat
	{
		int32 Num = 0;
		FVector Web = FVector::ZeroVector;   // seat position, web metres (+Y up)
		double Yaw = 0;
		bool bStanding = false;
	};

	class SONG2CONCERT_API FVenueCatalog
	{
	public:
		/** The catalog of the room on the current map (the dome's GENERAL before any map says otherwise). */
		static const FVenueCatalog& Get();
		/** A room's catalog, read once. */
		static const FVenueCatalog& For(const FRoom& Room);
		/** The ported rooms, venue by venue in the picker's order, GENERAL first. */
		static const TArray<FRoom>& Rooms();
		static const FRoom* FindRoom(const FString& VenueId, const FString& Mode);
		static const FRoom* RoomForMap(const FString& MapName);
		/** The room whose catalog Get() returns: the map just loaded (its short name). */
		static void SetCurrentMap(const FString& MapName);
		static const FRoom& Current();

		TArray<FVenueInfo> Venues;
		TArray<FString> Blocks;                                 // in the web's order
		TMap<FString, TArray<TPair<int32, TArray<FSeat>>>> Rows;  // block -> (row, seats) in order
		FString DefaultBlock = TEXT("FOH");
		int32 DefaultRow = 0, DefaultNum = 0;

		const FSeat* Find(const FString& Block, int32 Row, int32 Num) const;
		/** A row's name as the web writes it: its number, or a named row (the theater's "OP 1", "FAMILY"). */
		FString RowLabel(int32 Row) const;
		/** walk.js sitAt: 12 cm back from the seat's front, seated 1.2 m / standing 1.71 m; UE centimetres. */
		FVector EyeUE(const FSeat& Seat) const;
		/** The stage target the eye looks at (concert-production.js focus), UE centimetres. */
		FVector StageTargetUE() const { return FVector(StageTarget.X * 100, StageTarget.Z * 100, StageTarget.Y * 100); }
		/** The FOH eye (the web's camera there, the standing eye raised from 1.6 to 1.71 m), UE centimetres. */
		FVector FohEyeUE() const;
		/** The seat's own place on the floor, UE centimetres. */
		static FVector SeatUE(const FSeat& Seat) { return FVector(Seat.Web.X * 100, Seat.Web.Z * 100, Seat.Web.Y * 100); }
		bool HasSeats() const { return !Blocks.IsEmpty(); }

	private:
		void Load(const FRoom& Room);
		FVector StageTarget = FVector(0, 9.9132, 28);
		FVector FohEye = FVector(0, 2.6, 122);   // dome.js buildDome: (0, 1.6 + 1.0, 122)
		TMap<int32, FString> RowNames;
		double Sit = 1.2, Stand = 1.71, Back = .12;
	};
}
