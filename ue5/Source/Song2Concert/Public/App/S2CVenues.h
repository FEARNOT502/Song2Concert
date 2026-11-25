#pragma once

// The venue picker's data (docs/ue5/export-venue-ui-data.mjs → Content/NonAssets/Venues): the web's rooms with
// their facts, and the dome's seat catalog (block > row > seat, web metres) with the eye walk.js sitAt gives a seat.

#include "CoreMinimal.h"

namespace S2C
{
	struct FVenueInfo
	{
		FString Id, Name, Type, Capacity, Short, Rt60, Distance, FirstReflection, Floor;
		TMap<FString, FString> Acoustics;   // data.js acoustics: "rt60", "rt60 @125Hz", "bass ratio", "spaciousness", "warmth", "level"
		float Wet = 62.f;
		bool bAvailable = false;   // ported to UE (the dome only, for now)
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
		static const FVenueCatalog& Get();
		TArray<FVenueInfo> Venues;
		TArray<FString> Blocks;                                 // in the web's order
		TMap<FString, TArray<TPair<int32, TArray<FSeat>>>> Rows;  // block -> (row, seats) in order
		FString DefaultBlock = TEXT("A25");
		int32 DefaultRow = 6, DefaultNum = 4;

		const FSeat* Find(const FString& Block, int32 Row, int32 Num) const;
		/** walk.js sitAt: 12 cm back from the seat's front, seated 1.2 m / standing 1.6 m; UE centimetres. */
		FVector EyeUE(const FSeat& Seat) const;
		/** The stage target the seated eye looks at (concert-production.js focus), UE centimetres. */
		FVector StageTargetUE() const { return FVector(StageTarget.X * 100, StageTarget.Z * 100, StageTarget.Y * 100); }
		/** The seat's own place on the floor, UE centimetres. */
		static FVector SeatUE(const FSeat& Seat) { return FVector(Seat.Web.X * 100, Seat.Web.Z * 100, Seat.Web.Y * 100); }

	private:
		void Load();
		FVector StageTarget = FVector(0, 9.9132, 28);
		double Sit = 1.2, Stand = 1.6, Back = .12;
	};
}
