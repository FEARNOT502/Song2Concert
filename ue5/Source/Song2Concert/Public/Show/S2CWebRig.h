#pragma once

#include "CoreMinimal.h"

namespace S2C::WebRig
{
enum class EPart : uint8 { Intro, Verse, Pre, Chorus, Post, Break, Bridge, Dance, Solo, Outro, Interlude };
enum class EFixture : uint8 { Beam, Spot, Wash, Par, Stand };

struct FLook
{
	int32 Colour = 3, Move = 0, Hit = 0, Sticks = 0;
	double Pace = 1;
};

struct FFrame
{
	EPart Part = EPart::Verse;
	int32 Beat = 0, Bar = 0, PartBar = -1;
	double Phase = 0, Bpm = 120, PartSeconds = 0, Progress = 0, ToNext = -1;
	float Kick = 0, Energy = .3f, Show = 0;
	double HitT = 1e9;   // seconds since the desk's HIT (stage.js hitT)
	bool bMapped = false, bNextChorus = false, bFinal = false;
	TArrayView<const FLinearColor> Palette;
	FLook Look;
};

struct FFixture
{
	EFixture Kind = EFixture::Beam;
	int32 Index = 0, Count = 1, Group = 0;
	FVector Mount = FVector::ZeroVector, HomeAim = FVector::ForwardVector;
	FVector House = FVector::ZeroVector, Stage = FVector::ZeroVector;
	double Span = 53.76;
	float Lift = 1.f, BeamGain = .58f;
	bool bFloor = false, bTip = false, bStrobe = false;
};

struct FMover
{
	FVector2D Angles = FVector2D::ZeroVector, Velocity = FVector2D::ZeroVector, Base = FVector2D::ZeroVector;
	FVector2D Effect = FVector2D::ZeroVector, PreviousEffect = FVector2D::ZeroVector;
	double EffectAge = 1.2, PartAge = 1.2, EffectBeats = -1;
	int32 EffectKind = -1, EffectSpread = 0;
	EPart LastPart = EPart::Verse, EffectPart = EPart::Verse;
	float Level = 0, PreviousLevel = 0;
	FLinearColor Colour = FLinearColor::Black;
	bool bReady = false;
};

EPart PartFromName(const FString& Name);
FLook MakeLook(const FString& Title, const FString& Artist);
double BridgeRoll(EPart Part, double ToNext, double Bpm, int32 Bar, double Phase);
FVector StepMover(const FFixture& Fixture, FMover& State, const FFrame& Frame, double Dt);

/** show.js runBlinders / runStrobes: what unit I of the blinders (warm, at the house) or the strobes (cold bars)
 *  is driven to this frame, 0..1, before the lamp's own decay (blinders exp(-5 dt), strobes exp(-30 dt)). */
float FlashTarget(bool bBlinder, int32 I, const FFrame& Frame);
}
