#include "Show/S2CWebRig.h"

namespace S2C::WebRig
{
namespace
{
constexpr double Pi = UE_DOUBLE_PI;
constexpr double Crossfade = 1.2;
enum class EEffect : uint8 { Circle, Eight, PanWave, TiltWave };

int32 Wrap(int32 X, int32 N) { return (X % N + N) % N; }
double Unit(double X) { return FMath::Clamp(X, 0.0, 1.0); }
double Ease(double X) { X = Unit(X); return X * X * (3 - 2 * X); }
double AngleDiff(double A, double B) { return FMath::UnwindRadians(A - B); }

FVector2D PanTilt(const FVector& Direction, bool bUp)
{
	return {FMath::Atan2(Direction.X, Direction.Y), FMath::Acos(FMath::Clamp((bUp ? 1 : -1) * Direction.Z, -1.0, 1.0))};
}

void Motor(double& Angle, double& Velocity, double Target, double Limit, double Dt, bool bWrap)
{
	// show.js:165-175. Angle in rad, rate in rad/s.
	const double Error = bWrap ? AngleDiff(Target, Angle) : Target - Angle;
	const double Want = FMath::Clamp(Error * 16, -Limit, Limit);
	Velocity += FMath::Clamp(Want - Velocity, -30 * Dt, 30 * Dt);
	Angle += Velocity * Dt;
}

double HashHead(int32 I, int32 Row, int32 Salt)
{
	const double Value = FMath::Sin((I + 1) * 12.9898 + Row * 78.233 + Salt * 37.719) * 43758.5453;
	return Value - FMath::FloorToDouble(Value);
}

FLinearColor Gradient(TArrayView<const FLinearColor> Palette, double X)
{
	const double Wrapped = X - FMath::FloorToDouble(X / 4) * 4;
	const int32 I = FMath::FloorToInt(Wrapped);
	return FMath::Lerp(Palette[I], Palette[(I + 1) % 4], float(Wrapped - I));
}

FVector2D ChorusPosition(const FFixture& S, int32 Index, double U, double Side)
{
	if (S.bFloor)
	{
		const FVector2D Poses[] = {{Side * Pi / 2, .55}, {-Side * Pi / 2, .4}, {0, .05},
			{Pi / 2 + U * 4, .45}, {U * 2.4, .3}, {Side * Pi / 2, .78}};
		return Poses[Index];
	}
	const FVector2D H = PanTilt((S.House - S.Mount).GetSafeNormal(), false);
	const FVector2D High = PanTilt((S.House + FVector(0, -S.Span * 30, 1400) - S.Mount).GetSafeNormal(), false);
	const FVector2D Poses[] = {{H.X + U * 1.4, H.Y}, {H.X - Side * .5 + U * .4, H.Y - .2},
		{High.X + U * .7, High.Y}, {H.X + U * .5, H.Y + .25}, {H.X + Side * .85 + U * .3, H.Y + .1},
		{H.X + U * 1.9, H.Y + .32}};
	return Poses[Index];
}
}

EPart PartFromName(const FString& Name)
{
	static const TCHAR* Names[] = {TEXT("intro"), TEXT("verse"), TEXT("pre"), TEXT("chorus"), TEXT("post"), TEXT("break"),
		TEXT("bridge"), TEXT("dance"), TEXT("solo"), TEXT("outro"), TEXT("interlude")};
	for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
	{
		if (Name.Equals(Names[I], ESearchCase::IgnoreCase)) return EPart(I);
	}
	return EPart::Verse;
}

FLook MakeLook(const FString& Title, const FString& Artist)
{
	// stage.js:472-483. Unsigned multiplication reproduces JS Math.imul/>>>.
	uint32 H = 2166136261u;
	const FString Key = Title + TEXT("|") + Artist;
	for (TCHAR Ch : Key) H = (H ^ uint32(Ch)) * 16777619u;
	H ^= H >> 16; H *= 0x85ebca6bu; H ^= H >> 13; H *= 0xc2b2ae35u; H ^= H >> 16;
	constexpr double Paces[] = {.6, 1, 1.5};
	return {int32((H >> 2) % 4), int32((H >> 4) % 4), int32((H >> 8) % 3), int32(H % 4), Paces[(H >> 6) % 3]};
}

double BridgeRoll(EPart Part, double ToNext, double Bpm, int32 Bar, double Phase)
{
	// show.js:61-67. The last two bars of the bridge.
	if (Part != EPart::Bridge) return -1.0;
	if (ToNext >= 0.0)
	{
		const double Duration = 480.0 / FMath::Max(60.0, Bpm);
		return ToNext < Duration ? 1.0 - ToNext / Duration : -1.0;
	}
	const double BeatInBar = Phase - FMath::FloorToDouble(Phase / 4.0) * 4.0;
	const double InEight = Wrap(Bar, 8) + BeatInBar / 4.0;
	return InEight >= 6.0 ? (InEight - 6.0) / 2.0 : -1.0;
}

float FlashTarget(bool bBlinder, int32 I, const FFrame& F)
{
	// show.js:516-602 (the look is always set in a concert room; the desk's HIT does not exist here)
	const double SecT = F.PartSeconds;
	const double Prog = F.bMapped ? F.Progress : Unit(SecT / 16);
	const int32 Bar = F.PartBar >= 0 ? F.PartBar : F.Bar;
	auto Frac = [](double X) { return X - FMath::FloorToDouble(X); };
	// the desk's HIT lands as the chorus's first moment does
	if (bBlinder && F.HitT < .45) return 1.f;
	if (!bBlinder && F.HitT < .6) return Wrap(FMath::FloorToInt(F.HitT * 20), 2) == 0 ? 1.f : 0.f;
	if (bBlinder)
	{
		if (F.Part == EPart::Chorus)
		{
			// full on as the chorus lands, then dying away as tungsten does; a look that hits with them (hit 2)
			// again on each bar's downbeat, the halves trading on the backbeat
			if (SecT < .45) return 1.f;
			if (F.Look.Hit == 2 && F.Kick > .8f) return Wrap(F.Beat, 4) == 0 ? 1.f : Wrap(F.Beat, 2) == 0 ? (I % 2 ? .7f : 0.f) : 0.f;
			return 0.f;
		}
		if (F.Part == EPart::Bridge && F.Kick > .8f && Wrap(F.Beat, 4) == 0) return Wrap(I, 2) == Wrap(Bar, 2) ? 1.f : 0.f;
		if (F.Part == EPart::Pre) return float(.3 * Unit((Prog - .75) * 4));   // the filaments swelling up over the build's end
		if (F.Part == EPart::Dance && SecT < .45) return 1.f;
		return 0.f;
	}
	if (F.Part == EPart::Chorus)
	{
		// a burst as the chorus opens, then a scatter of bars on the kick (hit 0) or all of them in colour (hit 1)
		if (SecT < .6) return Wrap(FMath::FloorToInt(SecT * 20), 2) == 0 ? 1.f : 0.f;
		if (F.Look.Hit == 0 && F.Kick > .85f) return Wrap(I * 7 + F.Beat * 3, 5) < 2 ? 1.f : 0.f;
		if (F.Look.Hit == 1 && F.Kick > .85f) return .8f;
		return 0.f;
	}
	if (F.Part == EPart::Dance && F.Kick > .85f) return 1.f;
	if (F.Part == EPart::Pre && Prog > .85) return Frac(F.Phase * 4 + (I % 2) * .5) < .3 ? .45f : 0.f;   // sixteenths, odd against even
	const double Roll = BridgeRoll(F.Part, F.ToNext, F.Bpm, Bar, F.Phase);
	if (Roll >= 0)
	{
		const double K = FMath::Pow(2.0, 1 + FMath::Min(2, FMath::FloorToInt(Roll * 3)));
		return Frac(F.Phase * K) < .5 ? float(.6 + .4 * Roll) : 0.f;
	}
	return 0.f;
}

FVector StepMover(const FFixture& S, FMover& MotorState, const FFrame& F, double Dt)
{
	// show.js:180-372. Web coordinates here are mapped to UE (x,z,y) centimetres.
	const int32 I = S.Index;
	const double U = S.Count > 1 ? double(I) / (S.Count - 1) - .5 : 0;
	const double Side = U < 0 ? -1 : 1, Mid = FMath::Min(1.0, FMath::Abs(U) * 2);
	const bool bAirBeam = S.Kind == EFixture::Beam && !S.bFloor, bStageSpot = !S.bFloor && !bAirBeam;
	const double E = F.Energy, Kick = F.Kick, EnergyScale = .65 + .5 * E;
	const double Prog = F.bMapped ? F.Progress : Unit(F.PartSeconds / 16);
	const double Bps = FMath::Max(60.0, F.Bpm) / 60;
	const int32 Bar = F.PartBar >= 0 ? F.PartBar : F.Bar, Phrase = FMath::FloorToInt(F.Bar / 8.0);
	const int32 Spread = 1 + Wrap(Phrase + F.Look.Move, 3);
	const auto P = F.Palette;
	const auto Aim = [&](FVector Target) { return PanTilt((Target - S.Mount).GetSafeNormal(), S.bFloor); };

	FVector2D Base = FVector2D::ZeroVector;
	EEffect Effect = EEffect::Circle;
	double Depth = 0, Beats = 8, Level = 0;
	bool bChase = false;
	FLinearColor Colour = P[0];

	switch (F.Part)
	{
	case EPart::Intro:
	{
		const double On = Unit((Prog * 1.6 - Mid) * 3);
		if (S.bFloor) Base = {U * .5, .06 + Mid * .12};
		else if (bAirBeam) { Base = Aim(S.House + FVector(0, 0, 2400)); Base.X += U * 1.6; }
		else Base = Aim(S.Stage + FVector(U * S.Span * 20, 400, 0));
		Depth = .03; Beats = 16;
		Level = (S.bFloor ? .35 * On : bAirBeam ? .45 * On : .55 * Unit((Prog - .6) * 3)) * EnergyScale;
		Colour = bStageSpot ? FLinearColor::White : P[0];
		break;
	}
	case EPart::Verse:
		if (S.bFloor) Base = F.Look.Move % 2 ? FVector2D(Side * .55, .42) : FVector2D(U * .8, .25);
		else if (bAirBeam) { Base = Aim(S.House + FVector(0, 0, 600)); Base.X += U * 1.3; }
		else Base = Aim(S.Stage + FVector(U * S.Span * 35, 600, 0));
		Depth = bAirBeam ? .08 : .05; Beats = 16;
		Effect = bAirBeam ? (F.Look.Move % 2 ? EEffect::PanWave : EEffect::TiltWave) : EEffect::Circle;
		Level = (bStageSpot ? (I % 2 ? 0 : .45 + .3 * E) : bAirBeam ? .32 + .15 * E : (I % 2 ? 0 : .22)) * EnergyScale;
		Colour = bStageSpot ? FMath::Lerp(P[3], FLinearColor::White, .5f) : bAirBeam ? Gradient(P, (U + .5) * 1.5 + Bar / 4.0) : P[0];
		break;
	case EPart::Pre:
	{
		const double Build = F.bMapped ? .45 + .55 * Prog : .55 + .45 * Unit(F.PartSeconds / 12);
		const bool bIntoChorus = F.bNextChorus && F.ToNext >= 0;
		const bool bShut = bIntoChorus && F.ToNext < 1 / Bps;
		const double Close = bIntoChorus ? Unit(1 - F.ToNext / (4 / Bps)) : Unit((Prog - .88) * 8);
		if (S.bFloor) Base = {Side * Pi / 2, .35 + FMath::Abs(U) * .5};
		else { Base = Aim(S.House); Base.X += U * 1.3; }
		const FVector2D CloseAim = S.bFloor ? FVector2D(0, .02) : Aim(S.Stage + FVector(0, 800, 2200));
		Base.X += AngleDiff(CloseAim.X, Base.X) * Close;
		Base.Y = FMath::Lerp(Base.Y, CloseAim.Y, Close);
		Depth = (.2 + .15 * Build) * (1 - Close); Beats = 4 / (.6 + .9 * Build); Effect = EEffect::TiltWave;
		const double On = Unit((Build * 1.5 - .4 - Mid) * 4);
		Level = bShut ? 0 : (.55 + .35 * (Wrap(F.Beat, 2) == I % 2 ? Kick : .2)) * Build * EnergyScale * (.25 + .75 * On);
		Colour = P[I % 2];
		break;
	}
	case EPart::Chorus:
	{
		Base = ChorusPosition(S, Wrap(FMath::FloorToInt(Bar / 2.0) + F.Look.Move, 6), U, Side);
		constexpr EEffect Figures[] = {EEffect::Circle, EEffect::Eight, EEffect::PanWave, EEffect::Circle, EEffect::TiltWave, EEffect::Eight};
		const EEffect Big = Figures[Wrap(Phrase + F.Look.Move + int32(S.bFloor), 6)];
		Effect = I % 3 == 2 ? (Big == EEffect::Circle ? EEffect::Eight : EEffect::Circle) : Big;
		Depth = F.bFinal ? .58 : .46; Beats = 4;
		Level = ((F.bFinal ? .85 : .75) + .35 * Kick) * EnergyScale;
		const int32 Offset = S.bFloor ? 2 : 0;
		Colour = F.Look.Move == 1 ? Gradient(P, (U + .5) * 2 + Bar / 2.0 + Offset)
			: F.Look.Move == 2 ? Gradient(P, FMath::Abs(U) * 4 + Bar / 2.0 + Offset)
			: P[Wrap((F.Look.Move == 3 ? (Side < 0 ? 0 : 1) : I) + Bar, 2) + Offset];
		const bool bFirst = F.PartSeconds < .35;
		if (F.Look.Hit == 0 && S.bStrobe && (bFirst || (Kick > .85 && Wrap(I + F.Beat, 3) == 0))) Level = 1.6;
		if (F.Look.Hit == 1 && (bFirst || Kick > .85)) Level = 1.15 + .2 * Kick;
		break;
	}
	case EPart::Post:
		if (S.bFloor) Base = F.Look.Move % 2 ? FVector2D(Side * 1.2 - U, .62) : FVector2D(U * 1.4, .5);
		else { Base = Aim(S.House + FVector(0, 0, 1800)); Base.X += U * 1.2; }
		Depth = .36; Beats = 8; if (F.Look.Move == 2) Effect = EEffect::Eight;
		Level = (.75 + .12 * Kick) * EnergyScale;
		Colour = Gradient(P, (U + .5) * 2 + Bar / 2.0);
		break;
	case EPart::Dance:
		Base = ChorusPosition(S, Wrap(FMath::FloorToInt(F.Phase) + F.Look.Move, 4), U, Side);
		if (I % 2) Base.X = (S.bFloor ? 0 : 2 * Aim(S.House).X) - Base.X;
		Depth = .12; Beats = 1; Effect = EEffect::TiltWave;
		Level = (.9 + .45 * Kick) * EnergyScale;
		Colour = P[Wrap(I + FMath::FloorToInt(F.Phase), 2)];
		break;
	case EPart::Bridge:
	{
		const double Flip = Bar % 2 ? -1 : 1;
		if (S.bFloor) Base = {Side * Flip * 1.1, .45};
		else { Base = Aim(S.House + FVector(0, 0, 600)); Base.X += Side * Flip * .95 + U * .3; }
		Depth = .16; Beats = 1; Effect = EEffect::TiltWave;
		Level = (.8 + .35 * Kick) * EnergyScale;
		Colour = P[(Side < 0) != (Bar % 2 == 1) ? 2 : 3];
		const double RollBar = Wrap(Bar, 8) + (F.Phase - 4 * FMath::FloorToDouble(F.Phase / 4)) / 4;
		const double Roll = F.ToNext >= 0 ? 1 - F.ToNext * Bps / 8 : (RollBar - 6) / 2;
		if (Roll >= 0) Level *= .8 + .4 * Roll;
		break;
	}
	case EPart::Solo:
		if (S.bFloor) Base = {U * .3, .04};
		else if (bAirBeam) { Base = Aim(S.House + FVector(0, 0, 2000)); Base.X += U * 1.5; }
		else Base = Aim(S.Stage);
		Depth = bAirBeam ? .14 : 0; Beats = 16; Effect = EEffect::PanWave; bChase = true;
		Level = (bAirBeam ? .55 + .25 * Kick : .85 + .2 * Kick) * EnergyScale;
		Colour = bAirBeam ? Gradient(P, (U + .5) * 1.5 + F.Phase / 8) : FLinearColor::White;
		break;
	case EPart::Interlude:
		if (S.bFloor) Base = {U * 1.6, .4};
		else { Base = Aim(S.House + FVector(0, 0, 800)); Base.X += U * 1.5; }
		Depth = .3; Beats = 8; Effect = EEffect::PanWave; bChase = true;
		Level = (.6 + .15 * Kick) * EnergyScale;
		Colour = Gradient(P, (U + .5) * 3 + F.Phase / 8);
		break;
	case EPart::Outro:
		Base = S.bFloor ? FVector2D(0, .04) : Aim(S.Stage + FVector(0, 1000, 2500));
		Depth = .06; Beats = 16;
		Level = .8 * FMath::Pow(1 - Prog, 1.2) * Unit((1 - Prog) * 2.5 - Mid * .8) * EnergyScale;
		break;
	case EPart::Break:
		Base = {U * .2, .08};
		Level = bStageSpot && I % 3 == 0 ? (.22 + .12 * FMath::Sin(F.Phase / 8 * 2 * Pi)) * EnergyScale : 0;
		Colour = P[3];
		break;
	}

	// show.js:373-432. Each head keeps the previous effect, optical output and actual motor position.
	const bool bFree = F.Part != EPart::Solo && F.Part != EPart::Break;
	const double SaltPhase = HashHead(I, S.Group, 5) * Pi * 1.2;
	const double Phase = (bChase || Spread == 1 ? double(I) / S.Count * 2 * Pi
		: Spread == 2 ? FMath::Abs(U) * 2 * Pi : (I % 2) * Pi) + SaltPhase;
	double Rate = F.Look.Pace * (bFree && HashHead(I, S.Group, 4) < .3 ? .5 : 1) / Beats;
	while (Rate * Bps > 1.2) Rate *= .5;
	const double A = F.Phase * Rate * 2 * Pi + Phase;
	FVector2D Offset = FVector2D::ZeroVector;
	switch (Effect)
	{
	case EEffect::Circle: Offset = {FMath::Cos(A), FMath::Sin(A)}; break;
	case EEffect::Eight: Offset = {FMath::Sin(A), .6 * FMath::Sin(2 * A)}; break;
	case EEffect::PanWave: Offset = {FMath::Sin(A), 0}; break;
	case EEffect::TiltWave: Offset = {0, FMath::Sin(A)}; break;
	}
	const double Amp = Depth * (.75 + .4 * E) * (bFree ? .7 + .6 * HashHead(I, S.Group, 3) : 1);
	Offset.X *= Amp * (Spread == 2 ? Side : 1) * 1.4;
	Offset.Y *= Amp;
	if (MotorState.EffectPart != F.Part || MotorState.EffectKind != int32(Effect)
		|| MotorState.EffectSpread != Spread || MotorState.EffectBeats != Beats)
	{
		if (MotorState.EffectKind >= 0)
		{
			MotorState.PreviousEffect = MotorState.Effect;
			MotorState.EffectAge = 0;
		}
		MotorState.EffectPart = F.Part;
		MotorState.EffectKind = int32(Effect);
		MotorState.EffectSpread = Spread;
		MotorState.EffectBeats = Beats;
	}
	MotorState.EffectAge = FMath::Min(Crossfade, MotorState.EffectAge + Dt);
	MotorState.Effect = FMath::Lerp(MotorState.PreviousEffect, Offset, Ease(MotorState.EffectAge / Crossfade));
	if (bFree)
	{
		Base.X += (HashHead(I, S.Group, 1) - .5) * .45;
		Base.Y = FMath::Max(0.0, Base.Y + (HashHead(I, S.Group, 2) - .5) * .24);
	}
	if (!MotorState.bReady)
	{
		MotorState.Angles = PanTilt(S.HomeAim, S.bFloor);
		MotorState.Base = Base;
		MotorState.Level = 1;
		MotorState.Colour = FLinearColor::White;
		MotorState.bReady = true;
	}
	const double Glide = 1 - FMath::Exp(-Dt * (F.Part == EPart::Dance ? 14 : 3.5));
	MotorState.Base.X += AngleDiff(Base.X, MotorState.Base.X) * Glide;
	MotorState.Base.Y = FMath::Lerp(MotorState.Base.Y, Base.Y, Glide);
	Motor(MotorState.Angles.X, MotorState.Velocity.X, MotorState.Base.X + MotorState.Effect.X, 4.5, Dt, true);
	Motor(MotorState.Angles.Y, MotorState.Velocity.Y, FMath::Clamp(MotorState.Base.Y + MotorState.Effect.Y, 0.0, S.bFloor ? 1.2 : 2.1), 3.8, Dt, false);

	const double Tilt = MotorState.Angles.Y, Pan = MotorState.Angles.X, Sin = FMath::Sin(Tilt);
	FVector Direction(Sin * FMath::Sin(Pan), Sin * FMath::Cos(Pan), (S.bFloor ? 1 : -1) * FMath::Cos(Tilt));
	if (F.Part == EPart::Pre || F.Part == EPart::Chorus)
	{
		const int32 K = F.Part == EPart::Chorus ? FMath::FloorToInt(F.Beat / 4.0) : 0;
		if (F.Look.Colour == 0) Colour = P[(I + K) % 5 == 0 ? 1 : 0];
		else if (F.Look.Colour == 1) Colour = P[Wrap(I + K, 2)];
		else if (F.Look.Colour == 2) Colour = S.Kind == EFixture::Beam || S.Kind == EFixture::Spot ? FLinearColor::White : P[Wrap(I + K, 2)];
	}
	if (MotorState.LastPart != F.Part)
	{
		MotorState.PartAge = 0;
		MotorState.PreviousLevel = MotorState.Level;
		MotorState.LastPart = F.Part;
	}
	MotorState.PartAge = FMath::Min(Crossfade, MotorState.PartAge + Dt);
	const float Mix = float(Ease(MotorState.PartAge / Crossfade));
	const bool bHit = Level > 1.1;
	if (Level > 1.2 && F.Look.Hit == 0) Colour = FMath::Lerp(Colour, FLinearColor::White, .7f);
	MotorState.Colour = bHit ? Colour : FMath::Lerp(MotorState.Colour, Colour, float(1 - FMath::Exp(-Dt * (Mix < 1 ? 3 : 12))));
	const float WantLevel = float(Level * F.Show * S.Lift);
	MotorState.Level = bHit ? WantLevel : FMath::Lerp(MotorState.PreviousLevel, WantLevel, Mix);

	// concert-equipment.js:485-506. The floor plot has its own post-adjustment.
	if (S.bFloor)
	{
		const bool bSoft = S.Kind == EFixture::Wash || S.Kind == EFixture::Par;
		const bool bQuiet = F.Part == EPart::Break || F.Part == EPart::Interlude;
		const bool bChorus = F.Part == EPart::Chorus || F.Part == EPart::Dance || F.Part == EPart::Post;
		const bool bIntro = F.Part == EPart::Intro;
		const FVector HouseTarget = S.Stage + FVector(FMath::Sin(F.Phase * Pi / 4 + I) * 784, 0, 1600 + (I % 3) * 200);
		const FVector Target = bChorus ? (HouseTarget - S.Mount).GetSafeNormal() : S.HomeAim;
		const double Blend = bChorus ? (bSoft ? .23 : .53) : (bSoft || bQuiet ? .95 : .66);
		Direction = S.Kind == EFixture::Par ? S.HomeAim : FMath::Lerp(Direction, Target, Blend).GetSafeNormal();
		if (bSoft) MotorState.Colour = FMath::Lerp(MotorState.Colour, FLinearColor(FColor(0xff, 0xd3, 0xa7)), bQuiet || bIntro ? .28f : .1f);
		const float Accent = S.bTip == (Wrap(Bar, 4) >= 2) ? 1.f : .55f;
		MotorState.Level *= bChorus ? .83f : bQuiet ? (bSoft ? .53f : .23f) : bIntro ? (bSoft ? .88f : .47f) : Accent * (bSoft ? .9f : .64f);
		if (bIntro && bSoft) MotorState.Level = FMath::Max(MotorState.Level, .075f * F.Show);
	}
	return Direction;
}
}
