#include "Show/S2CShowDirector.h"

#include "Algo/Find.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Show/S2CPalette.h"
#include "Song2Concert.h"

namespace
{
	// The export preserves theater.js's fixture order in both its beam and body arrays.
	constexpr int32 BoomStart = 0, BackStart = 10, WingStart = 18, FollowStart = 22, FohStart = 24, FixtureCount = 38;
	constexpr int32 FollowCount = FohStart - FollowStart;
	constexpr double DeckCm = 93.0;

	FVector TheaterPosition(double X, double Y, double Z)
	{
		return FVector(X, Z, Y) * 100.0;
	}
}

void AS2CShowDirector::FindTheaterRig(bool bConcert)
{
	bTheaterConcert = bConcert;
	const int32 ExpectedBeams = bConcert ? FixtureCount : FollowCount;
	struct FStageSource { ETheaterLight Role; FVector Position; };
	const FStageSource Sources[] = {
		{ ETheaterLight::Workbench, TheaterPosition(-2.25, 7.7, 4.5) },
		{ ETheaterLight::Shelf, TheaterPosition(-4.6, 7.7, 1.45) },
		{ ETheaterLight::Shelf, TheaterPosition(4.6, 7.7, 1.45) },
		{ ETheaterLight::FrontA, TheaterPosition(-5, 19.204, 12) },
		{ ETheaterLight::FrontB, TheaterPosition(6, 14.797, 14) },
		{ ETheaterLight::Wash, TheaterPosition(0, 11.93, -2) },
		{ ETheaterLight::Back, TheaterPosition(0, 11.73, -5) },
		{ ETheaterLight::Follow, TheaterPosition(-3.48, 12.06, 28.08) },
		{ ETheaterLight::Follow, TheaterPosition(3.48, 12.06, 28.08) }
	};
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(TEXT("S2C.StageSpot")))
		{
			TArray<USpotLightComponent*> Lights;
			It->GetComponents(Lights);
			for (USpotLightComponent* Light : Lights)
			{
				const FStageSource* Source = Algo::FindByPredicate(Sources, [Light](const FStageSource& Candidate)
				{
					return Candidate.Position.Equals(Light->GetComponentLocation(), 30.0);
				});
				if (Source) TheaterLights.Add({ Light, Source->Role });
			}
		}
		TArray<UInstancedStaticMeshComponent*> Meshes;
		It->GetComponents(Meshes);
		for (UInstancedStaticMeshComponent* Mesh : Meshes)
		{
			// Accept the original baked theater bank as well as the tagged rebuilds.
			const UStaticMesh* Asset = Mesh->GetStaticMesh();
			if (Asset && Asset->GetFName() == TEXT("SM_S2C_BeamVolume") && Mesh->NumCustomDataFloats == 6
				&& Mesh->GetInstanceCount() == ExpectedBeams
				&& (It->ActorHasTag(TEXT("S2C.TheaterBeams")) || !It->ActorHasTag(TEXT("S2C.Beams"))))
			{
				TheaterBeams = Mesh;
			}
		}
	}
	TheaterFixtures.SetNum(FixtureCount);
	if (TheaterBeams)
	{
		for (int32 I = 0; I < ExpectedBeams; ++I)
		{
			TheaterBeams->GetInstanceTransform(I, TheaterFixtures[bConcert ? I : I + FollowStart].BeamRest, true);
		}
	}
	const int32 ExpectedLights = bConcert ? 6 : 5;
	UE_LOG(LogSong2Concert, Log, TEXT("Theater rig: %d/%d beams, %d/%d stage lights"),
		TheaterBeams ? TheaterBeams->GetInstanceCount() : 0, ExpectedBeams, TheaterLights.Num(), ExpectedLights);
	if (!TheaterBeams || TheaterLights.Num() != ExpectedLights)
	{
		UE_LOG(LogSong2Concert, Warning, TEXT("Theater rig has missing or unrecognized fixtures"));
	}
}

void AS2CShowDirector::DriveTheaterRig(float Dt)
{
	if (TheaterFixtures.IsEmpty()) return;
	const float Show = 1.f - House;
	const float Live = bTheaterConcert ? Show : 0.f;
	const float Energy = FMath::Clamp(Music.Energy, 0.f, 1.f);
	const FLinearColor Tungsten = S2C::Kelvin(3200);
	const FLinearColor Daylight = S2C::Kelvin(5600);
	// theater.js update(f). Only the upstage bank sweeps. The booms, wings,
	// ceiling bridges, and lead marks retain the aim authored by the web rig.
	TheaterAimTime += Dt * (.4 + .6 * Energy);
	TArray<FTransform, TInlineAllocator<FixtureCount>> Transforms;
	for (int32 I = 0; I < TheaterFixtures.Num(); ++I)
	{
		FTheaterFixture& Fixture = TheaterFixtures[I];
		FTransform Beam = Fixture.BeamRest;
		float Gain;
		if (I < BackStart)
		{
			Fixture.Colour = FMath::Lerp(Tungsten, Palette[2], .5f * Live);
			Fixture.Level = .1f * House + (.25f + .65f * Energy) * Live;
			Gain = .06f;
		}
		else if (I < WingStart)
		{
			const int32 Back = I - BackStart;
			const double X = -6.3 + Back * 1.8;
			const FVector Mount = TheaterPosition(X, 11.53, -3.4);
			const FVector Target(X * 100.0 + FMath::Sin(TheaterAimTime * 1.3 + Back * .8) * 220.0,
				180.0 + FMath::Cos(TheaterAimTime + Back) * 150.0, DeckCm);
			const FVector Direction = (Target - Mount).GetSafeNormal();
			const FVector Head = Mount - FVector(0, 0, .34 * .8 * 100.0);
			Beam.SetLocation(Head + Direction * (.23 * .8 * 100.0));
			Beam.SetRotation(FRotationMatrix::MakeFromX(Direction).ToQuat());
			Fixture.Colour = Palette[Back % 2];
			Fixture.Level = (.55f + Energy) * float(.8 + .2 * FMath::Square(FMath::Sin(TheaterAimTime * 3 + Back))) * Live;
			Gain = 1.f;
		}
		else if (I < FollowStart)
		{
			Fixture.Colour = Palette[I % 2 ? 2 : 3];
			Fixture.Level = (.35f + .7f * Energy) * Live;
			Gain = .3f;
		}
		else if (I < FohStart)
		{
			Fixture.Colour = Daylight;
			Fixture.Level = (bTheaterConcert ? .5f : 1.4f) * Show;
			Gain = .35f;
		}
		else
		{
			Fixture.Colour = FMath::Lerp(Tungsten, Palette[3], .3f * Live);
			Fixture.Level = .15f * House + (.2f + .5f * Energy) * Live;
			Gain = .02f;
		}
		if (!TheaterBeams || (!bTheaterConcert && (I < FollowStart || I >= FohStart))) continue;
		const float Level = Fixture.Level * Gain;
		if (Level < .001f) Beam.SetScale3D(FVector(.001));
		const float Data[] = { Fixture.Colour.R, Fixture.Colour.G, Fixture.Colour.B, Level };
		TheaterBeams->SetCustomData(Transforms.Num(), MakeArrayView(Data), false);
		Transforms.Add(Beam);
	}
	if (TheaterBeams)
	{
		TheaterBeams->BatchUpdateInstancesTransforms(0, Transforms, true, false, true);
		TheaterBeams->MarkRenderInstancesDirty();
	}

	// theater-lab.js derives the shelf hue and workbench contrast from this turn.
	const float Turn = FMath::SmoothStep(.32f, .89f, Energy) * Show;
	const FLinearColor Shelf = FMath::Lerp(FLinearColor(FColor(0x91, 0xaa, 0xff)), FLinearColor(FColor(0x73, 0xd0, 0x76)), Turn);
	for (const FTheaterLight& Source : TheaterLights)
	{
		USpotLightComponent* Light = Source.Light;
		switch (Source.Role)
		{
		case ETheaterLight::Workbench:
			Light->SetIntensity(295.f * House + (420.f - 240.f * Turn) * Show);
			break;
		case ETheaterLight::Shelf:
			Light->SetLightColor(Shelf);
			Light->SetIntensity(185.f * House + (520.f - 75.f * Turn) * Show);
			break;
		case ETheaterLight::FrontA:
			Light->SetLightColor(FMath::Lerp(Tungsten, Palette[0], .45f * Live));
			Light->SetIntensity(260.f * House + 390.f * Live);
			break;
		case ETheaterLight::FrontB:
			Light->SetLightColor(FMath::Lerp(Tungsten, Palette[1], .45f * Live));
			Light->SetIntensity(210.f * House + 320.f * Live);
			break;
		case ETheaterLight::Wash:
			Light->SetLightColor(Palette[0]);
			Light->SetIntensity((150.f + 600.f * Energy) * Live);
			break;
		case ETheaterLight::Back:
			Light->SetLightColor(Palette[1]);
			Light->SetIntensity((150.f + 450.f * Energy) * Live);
			break;
		case ETheaterLight::Follow:
			Light->SetLightColor(Daylight);
			Light->SetIntensity((bTheaterConcert ? .5f : 1.4f) * Show * 320.f);
			break;
		}
	}
}
