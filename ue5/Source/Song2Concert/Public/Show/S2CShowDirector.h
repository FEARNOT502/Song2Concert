#pragma once

// The show: follows the song position from the audio player (Audio/, via reflection so the two can be built
// apart) and drives the Tokyo Dome rig the way the web's stage.js / show.js / concert-production.js do
// (docs/ue5/lighting/LIGHT_SYNC_SPEC.md). First pass: house transition, beat/kick/energy/section follower
// (song map when the analysis is available, the web's fallback otherwise), palette, movers as beam cones with
// a few real spot lights, 4F stand beams, house spots, key lights, haze, and the shared material parameters.

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "S2CPlaybackTypes.h"
#include "Show/S2CWebRig.h"
#include "Show/S2CSyncProbe.h"
#include "Show/S2CFanMap.h"
#include "Show/S2CFohScreens.h"
#include "Show/S2CWalk.h"
#include "S2CShowDirector.generated.h"

class UMaterialParameterCollection;
class UMaterialInterface;
class ULocalFogVolumeComponent;
class UInstancedStaticMeshComponent;
class UStaticMeshComponent;
class USpotLightComponent;
class ULightComponent;
class UExponentialHeightFogComponent;
class UFont;
class UMaterialInstanceDynamic;
class UTextureRenderTarget2D;

UENUM(BlueprintType)
enum class ES2CLightSection : uint8 { Break, Verse, Pre, Chorus };

/** One beat-aligned sample of the music, what the rig reads each frame. */
USTRUCT(BlueprintType)
struct FS2CMusicSample
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") double SongTime = 0.0;
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") double Phase = 0.0;     // beats since the first beat (fractional)
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") double Bpm = 120.0;
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") int32 Bar = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") ES2CLightSection Section = ES2CLightSection::Verse;
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") double SectionStart = 0.0;
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") double SectionProgress = 0.0;
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") float Kick = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") float Energy = 0.3f;
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") bool bFromSongMap = false;
};

UCLASS()
class SONG2CONCERT_API AS2CShowDirector : public AActor
{
	GENERATED_BODY()

public:
	AS2CShowDirector();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Shared show parameters (House, Show, Time, Phase, Kick, Energy, PalA..D, RoofSky, ScreenGlow, Section). */
	UPROPERTY(EditAnywhere, Category = "Song2Concert")
	TObjectPtr<UMaterialParameterCollection> ShowParameters;

	UPROPERTY(EditAnywhere, Category = "Song2Concert")
	TObjectPtr<UMaterialInterface> FixtureLensMaterial;

	/** Palette a, b, c, d (web defaults #FF9745, #C86BFF, #7FB8FF, #FFD08A), linear. */
	UPROPERTY(EditAnywhere, Category = "Song2Concert")
	TArray<FLinearColor> Palette;

	/** Overall level of the beam cones and mover lights (web beamGain .58). */
	UPROPERTY(EditAnywhere, Category = "Song2Concert") float BeamGain = 0.58f;
	UPROPERTY(EditAnywhere, Category = "Song2Concert") float MoverCandela = 60000.f;
	UPROPERTY(EditAnywhere, Category = "Song2Concert") float KeyCandela = 23100.f;
	UPROPERTY(EditAnywhere, Category = "Song2Concert") float StageZ = 28.f;   // web metres

	/** The LED walls' type (web: Inter Tight for the title, JetBrains Mono for the label and artist). */
	UPROPERTY(EditAnywhere, Category = "Song2Concert") TObjectPtr<UFont> ScreenSans;
	UPROPERTY(EditAnywhere, Category = "Song2Concert") TObjectPtr<UFont> ScreenMono;

	/** The output's latency up to where Windows hands the mix to the device, measured with -S2CSyncProbe
	 *  (2026-11-24: 81 ms on the dev PC, against the audio player's 35 ms starting estimate). Set on the audio
	 *  player at start so its song time is the song as it leaves the PC. -S2COutputLatencyMs=<ms> overrides. */
	UPROPERTY(EditAnywhere, Category = "Song2Concert") float OutputLatencyMs = 81.f;
	/** Draw the lights for the song time that will be heard when the frame reaches the screen (about two frames
	 *  of the render pipeline later). */
	UPROPERTY(EditAnywhere, Category = "Song2Concert") bool bLeadForDisplay = true;

	/** For tests and screenshots: force the show as if playing at this song time (seconds), < 0 = off. */
	UPROPERTY(EditAnywhere, Category = "Song2Concert") double PreviewSongTime = -1.0;

	UFUNCTION() void HandleAudioError(FString Message);
	UFUNCTION() void HandleSongLoaded(FString Path, double DurationSeconds);

	/** Moves the view to a dome GENERAL seat (block, row, number), as the web's venue picker does. */
	UFUNCTION(BlueprintCallable, Category = "Song2Concert") bool MoveToSeat(const FString& Block, int32 Row, int32 Num);
	/** The FOH listener's place (dome.js: the back of the field's seats, on the 1 m deck, standing). */
	bool MoveToFoh();
	/** A file is being decoded for the player (the transport's loading ring). */
	bool IsLoading() const { return !PendingLoad.IsEmpty(); }
	FString SeatBlock = TEXT("A25");
	int32 SeatRow = 6, SeatNum = 4;
	/** The loaded track as the screens show it (tags, else the file name). */
	FString CurrentTitle, CurrentArtist, CurrentAlbum;

	// --- the lighting desk (LightPanel.jsx): a part called by hand until AUTO, the HIT, the crowd's lights
	/** -1 hands the rig back to the song; else a part (S2C::WebRig::EPart) held from now. */
	void CallPart(int32 PartIndex);
	int32 GetCalledPart() const { return ManualPart; }
	int32 GetLivePart() const { return int32(Part); }
	void Hit() { HitAt = SceneTime; }
	bool IsPhones() const { return bFanPhones; }
	void SetPhones(bool bOn) { bFanPhones = bOn; }
	bool IsPlaying() const { return Playback.bPlaying; }
	/** Scene effects (TopBar EffectsToggle): the crowd, the light shafts and the bloom. */
	void SetEffects(bool bOn);
	bool GetEffects() const { return bEffects; }

	UFUNCTION(BlueprintPure, Category = "Song2Concert") FS2CMusicSample GetMusic() const { return Music; }
	UFUNCTION(BlueprintPure, Category = "Song2Concert") float GetHouse() const { return House; }

private:
	enum class EFixturePart : uint8 { Yoke, Head, Lens };

	struct FPartBank
	{
		TObjectPtr<UInstancedStaticMeshComponent> Ism;
		EFixturePart Type = EFixturePart::Head;
		int32 LensesPerHead = 1;
		TArray<FTransform> Rest, Posed;
	};

	struct FPose
	{
		S2C::WebRig::FFixture Fixture;
		TOptional<S2C::WebRig::FFixture> SectorCue;
		double SectorYaw = 0;
		S2C::WebRig::FMover Mover;
		FVector HeadPivot = FVector::ZeroVector, RestLens = FVector::ZeroVector;
		FVector PosedHead = FVector::ZeroVector;
		FQuat PanDelta = FQuat::Identity, HeadDelta = FQuat::Identity;
	};

	struct FBeamSet
	{
		TObjectPtr<UInstancedStaticMeshComponent> Ism;
		FName Kind;
		TArray<FVector> Origin, Dir, Scale;
		TArray<FTransform> DrawTransforms;
		TArray<FPose> Fixtures;
		TArray<FPartBank> Parts;
		float Aperture = 0.108f;
	};

	/** The blinders (warm, at the house) and strobes (cold bars): lamp faces, a wide beam each, a flare each, a real light each. */
	struct FFlashBank
	{
		bool bBlinder = true;
		TObjectPtr<UInstancedStaticMeshComponent> Beam, Flare;
		TMap<UInstancedStaticMeshComponent*, TArray<int32>> Faces; // instance index -> flash unit, INDEX_NONE if unmatched
		TArray<TObjectPtr<USpotLightComponent>> Lights;
		TArray<float> Level;
		float Candela = 0.f;
	};
	TArray<FFlashBank> Flashes;
	float BlinderAvg = 0.f, StrobeAvg = 0.f;
	void BindFlashFaces(FFlashBank& Bank, TSet<const UStaticMeshComponent*>& Taken);
	void DriveFlashes(const S2C::WebRig::FFrame& Frame, float Dt);

	void FindRig();
	void FindTheaterRig(bool bConcert, const TMap<FName, UInstancedStaticMeshComponent*>& Meshes);
	void BindTheaterParts(const TMap<FName, UInstancedStaticMeshComponent*>& Meshes);
	void DriveTheaterRig(float Dt);
	void DriveTheaterSurfaces();
	void ConfigureRoundCues(FBeamSet& Set);
	FBox BeamRoomBounds = FBox(FVector(-110, -35, -1), FVector(110, 198, 63));
	void BindFixtureParts(FBeamSet& Set, const TMap<FName, UInstancedStaticMeshComponent*>& Meshes);
	void DriveFixtureParts(FBeamSet& Set);
	void ReadPlayback(float Dt);
	void AnalyseIfNeeded();
	void InstallSongMap(const struct FS2CSongMap& Map, double Seconds);
	void SampleMusic(float Dt);
	void HandleKeys();
	float BeamHaze() const;
	void UpdateFanLights(float Dt);
	void ApplyParameters();
	void ApplyCrowdParameters();
	void DriveBeams(float Dt);
	void DriveLights();
	void CapturePreview();
	/** Redraws the LED walls for a track (its tags and picture), or the idle mark when Path is empty. */
	void UpdateScreens(const FString& Path);

	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> ScreenMids;
	UPROPERTY() TArray<TObjectPtr<UTextureRenderTarget2D>> ScreenTargets;
	TArray<float> ScreenAspects;
	/** The main wall's light (web RectAreaLight): its average colour, normalised, and level from the drawn content. */
	TObjectPtr<class URectLightComponent> ScreenLight;
	FLinearColor ScreenLightTint = FLinearColor::White;
	float ScreenLightLum = .3f, ScreenLightBright = 1.85f;
	/** The palette the rig eases toward (stage.js: pal lerps to art.palette at min(1, 2.2 dt)). */
	TArray<FLinearColor> TargetPalette;
	FString PaletteKind = TEXT("app");
	FString ScreenDumpDirectory;
	TUniquePtr<class S2C::FSyncProbe> SyncProbe;
	TSharedPtr<class SS2CHud> Hud;
	int32 ManualPart = -1;
	double ManualAt = 0.0, ManualBeat = 0.0, HitAt = -1e9;
	bool bEffects = true;
	struct FHiddenInstance { TObjectPtr<UInstancedStaticMeshComponent> Ism; int32 Index = 0; FTransform Transform; };
	TArray<FHiddenInstance> HiddenAtSeat;
	void RestoreSeatCrowd();
	/** The person and the light stick in the place a listener takes step out (returned by RestoreSeatCrowd). */
	void HideCrowdAt(const FVector& Place);
	/** stands.js seatFinder: the catalogue's seats in 2 m cells, built on the first step. */
	struct FSeatSpot { FVector Place; FString Block; int32 Row = 0, Num = 0; };
	TArray<FSeatSpot> SeatSpots;
	TMap<FIntPoint, TArray<int32>> SeatCells;
	int32 FindSeatNear(const FVector& Feet);
	void HandleWalkSeat(int32 Seat, bool bSitting);
	/** -S2CGroundProbe=<json>: the ground the walk would find under each listed point (x, y, top in UE cm), logged once. */
	void ProbeGround();
	bool bProbed = false;
	FString HomeBlock = TEXT("A25");
	int32 HomeRow = 6, HomeNum = 4;
	S2C::FWalk Walk;
	S2C::FFanMap FanMap;
	S2C::FFohScreens FohScreens;
	bool bFohTried = false;
	TArray<float> AnalysisPcm, MapPeaks;   // the decoded song (the FOH analyser) and its waveform outline
	int32 AnalysisRate = 0, NextPart = -1;
	bool bFanMapTried = false;
	bool bWalkHome = false;
	bool bStartPlaced = false;
	/** The listener's first place on this map: the seat the venue picker sent (?S2CSeat=), else the room's default seat,
	 *  else FOH; and the song carries on if it was playing when the picker changed the map (?S2CResume). */
	void PlaceStart();
	/** A fixture part's bank in the venue's instanced meshes: the dome's name if that mesh sits at the fixtures, else
	 *  the mesh of Near.Num() * Stride instances that does (each venue's GLB names its meshes in its own order). */
	static UInstancedStaticMeshComponent* FindFixtureBank(const TMap<FName, UInstancedStaticMeshComponent*>& Meshes, const TCHAR* Name,
		const TArray<FVector>& Near, int32 Stride, double MaxCm, bool bSearch, TSet<const UInstancedStaticMeshComponent*>& Taken);
	TSet<const UInstancedStaticMeshComponent*> BankTaken;
	FString PendingLoad;
	int32 SeenLoadSerial = 0;
	float SmoothedDt = 1.f / 60.f;
	double DisplayLead = 0.0;
	int32 ScreenDumpCount = 0;

	// reflection bridge to the audio subsystem / song map library (built separately)
	UObject* AudioSubsystem() const;
	bool CallAudio(FName Function, TFunctionRef<void(UFunction*, uint8*)> SetArgs, TFunctionRef<void(UFunction*, uint8*)> ReadOut) const;

	TArray<FBeamSet> Beams;
	TArray<TPair<TObjectPtr<ULightComponent>, float>> HouseLights;   // light, intensity with the house up
	enum class ETheaterLight : uint8 { Workbench, Shelf, FrontA, FrontB, Wash, Back, Follow };
	struct FTheaterLight
	{
		TObjectPtr<USpotLightComponent> Light;
		ETheaterLight Role;
	};
	struct FTheaterFixture
	{
		FTransform BeamRest;
		FVector Direction = FVector::ForwardVector;
		FLinearColor Colour = FLinearColor::Black;
		float Level = 0.f;
	};
	TObjectPtr<UInstancedStaticMeshComponent> TheaterBeams;
	TObjectPtr<UMaterialInstanceDynamic> TheaterApron;
	TArray<FPartBank> TheaterParts;
	TArray<FTheaterFixture> TheaterFixtures;
	TArray<FTheaterLight> TheaterLights;
	double TheaterAimTime = 0.0;
	bool bTheaterConcert = false;
	TArray<TObjectPtr<USpotLightComponent>> KeyLights;
	TArray<TObjectPtr<USpotLightComponent>> MoverLights;               // follow the first beams of the "spot" set
	TObjectPtr<UExponentialHeightFogComponent> Fog;
	TArray<TObjectPtr<ULocalFogVolumeComponent>> LocalHaze;

	FS2CPlaybackState Playback;
	FS2CMusicSample Music;
	S2C::WebRig::EPart Part = S2C::WebRig::EPart::Verse;
	S2C::WebRig::FLook Look;
	// The fan-light desk's current cue and outgoing cue (web stage.js).
	S2C::WebRig::EPart FanPart = S2C::WebRig::EPart::Verse, PreviousFanPart = S2C::WebRig::EPart::Verse;
	int32 FanScene = 1, FanSlot = 0, FanBeat = 0, FanStep = 0;
	double FanCueAge = 10.0, FanProgress = 0.0, PreviousFanProgress = -1.0;
	double FanStepAt = 0.0, FanStepLength = 2.0;
	bool bFanPhones = false;
	int32 PartBar = -1;
	double ToNext = -1;
	bool bNextChorus = false, bFinalChorus = false;
	float LastLocalHaze = -1.f;
	double SceneTime = 0.0, NextShowLog = 0.0;
	FString CaptureDirectory, CapturePrefix;
	int32 CaptureCue = 0;
	double CaptureCueStartedAt = 0.0;
	bool bPreviewShotRequested = false;
	TArray<float> CaptureGpuSamples;
	float House = 1.f;
	int32 LastSeekEpoch = -1;
	FString AnalysedPath;
	FString AutoPlayPath;
	bool bHaveMap = false;
	TArray<double> MapBeats, MapDownbeats, MapKicks;
	TArray<float> MapEnergy;
	struct FSection
	{
		double Start = 0, End = 0;
		ES2CLightSection Light = ES2CLightSection::Verse;
		S2C::WebRig::EPart Part = S2C::WebRig::EPart::Verse;
		bool bFinal = false;
	};
	TArray<FSection> MapSections;
	double MapBpm = 0.0;
	int32 LastKickIndex = -1;
};
