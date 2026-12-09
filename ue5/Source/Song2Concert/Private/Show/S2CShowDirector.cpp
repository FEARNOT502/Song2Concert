#include "Show/S2CShowDirector.h"

#include "Analysis/S2CSongMap.h"
#include "Audio/S2CAudioSubsystem.h"
#include "Async/Async.h"

#include "Song2Concert.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/LocalFogVolumeComponent.h"
#include "Components/LightComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Materials/Material.h"
#include "Components/SpotLightComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/PostProcessVolume.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"
#include "UObject/UnrealType.h"
#include "Show/S2CScreenArt.h"
#include "Show/S2CPalette.h"
#include "App/S2CHud.h"
#include "App/S2CLibrary.h"
#include "App/S2CVenues.h"
#include "Misc/App.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Components/RectLightComponent.h"
#include "TextureResource.h"
#include "Show/S2CTrackMeta.h"
#include "Engine/Font.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

// Web units are metres with +Y up; UE is cm with +Z up: web (x, y, z) -> UE (x, z, y) * 100.
using namespace S2C::WebRig;

static FVector WebToUE(double X, double Y, double Z) { return FVector(X * 100.0, Z * 100.0, Y * 100.0); }

static FLinearColor Hex(uint32 Rgb)
{
	return FLinearColor(FColor((Rgb >> 16) & 0xff, (Rgb >> 8) & 0xff, Rgb & 0xff));   // sRGB -> linear
}

static ES2CLightSection SectionFromName(const FString& Name)
{
	// songmap.js LIGHT: intro/outro/break -> break, pre -> pre, chorus/post/dance/bridge/solo -> chorus, else verse
	const FString N = Name.ToLower();
	if (N == TEXT("chorus") || N == TEXT("post") || N == TEXT("dance") || N == TEXT("bridge") || N == TEXT("solo")) return ES2CLightSection::Chorus;
	if (N == TEXT("pre")) return ES2CLightSection::Pre;
	if (N == TEXT("break") || N == TEXT("intro") || N == TEXT("outro")) return ES2CLightSection::Break;
	return ES2CLightSection::Verse;
}

namespace
{
	struct FPreviewCaptureCue
	{
		const TCHAR* Name;
		double Start;
	};

	constexpr FPreviewCaptureCue PreviewCaptureCues[] = {
		{TEXT("chorus"), 28.0}, {TEXT("verse"), 0.0}, {TEXT("pre"), 14.0}, {TEXT("break"), 38.0}
	};
	constexpr double PreviewCaptureTime = 4.25;
}

// ---------------------------------------------------------------------------------------------- reflection

static bool ReadNumber(const FProperty* P, const void* Container, double& Out)
{
	if (const FNumericProperty* N = CastField<FNumericProperty>(P))
	{
		const void* V = N->ContainerPtrToValuePtr<void>(Container);
		Out = N->IsFloatingPoint() ? N->GetFloatingPointPropertyValue(V) : double(N->GetSignedIntPropertyValue(V));
		return true;
	}
	return false;
}

static bool ReadString(const FProperty* P, const void* Container, FString& Out)
{
	if (const FStrProperty* S = CastField<FStrProperty>(P)) { Out = *S->ContainerPtrToValuePtr<FString>(Container); return true; }
	if (const FNameProperty* N = CastField<FNameProperty>(P)) { Out = N->ContainerPtrToValuePtr<FName>(Container)->ToString(); return true; }
	if (const FEnumProperty* E = CastField<FEnumProperty>(P))
	{
		const int64 V = E->GetUnderlyingProperty()->GetSignedIntPropertyValue(E->ContainerPtrToValuePtr<void>(Container));
		Out = E->GetEnum()->GetNameStringByValue(V);
		return true;
	}
	return false;
}


struct FParams
{
	UFunction* Fn = nullptr;
	uint8* Mem = nullptr;
	explicit FParams(UFunction* InFn) : Fn(InFn)
	{
		Mem = static_cast<uint8*>(FMemory::Malloc(FMath::Max<int32>(1, Fn->ParmsSize), Fn->GetMinAlignment()));
		FMemory::Memzero(Mem, Fn->ParmsSize);
		for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It) It->InitializeValue_InContainer(Mem);
	}
	~FParams()
	{
		for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It) It->DestroyValue_InContainer(Mem);
		FMemory::Free(Mem);
	}
};

UObject* AS2CShowDirector::AudioSubsystem() const
{
	static UClass* Cls = nullptr;
	if (!Cls) Cls = FindObject<UClass>(nullptr, TEXT("/Script/Song2Concert.S2CAudioSubsystem"));
	UGameInstance* GI = GetGameInstance();
	return (Cls && GI) ? GI->GetSubsystemBase(Cls) : nullptr;
}

bool AS2CShowDirector::CallAudio(FName Function, TFunctionRef<void(UFunction*, uint8*)> SetArgs, TFunctionRef<void(UFunction*, uint8*)> ReadOut) const
{
	UObject* Obj = AudioSubsystem();
	UFunction* Fn = Obj ? Obj->FindFunction(Function) : nullptr;
	if (!Fn) return false;
	FParams P(Fn);
	SetArgs(Fn, P.Mem);
	Obj->ProcessEvent(Fn, P.Mem);
	ReadOut(Fn, P.Mem);
	return true;
}

// ---------------------------------------------------------------------------------------------- lifecycle

AS2CShowDirector::AS2CShowDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	Palette = { Hex(0xFF9745), Hex(0xC86BFF), Hex(0x7FB8FF), Hex(0xFFD08A) };
	// engine faces (the web's fonts are not in the repository): Roboto has a CJK fallback for Korean/Japanese titles
	static ConstructorHelpers::FObjectFinder<UFont> Sans(TEXT("/Engine/EngineFonts/Roboto.Roboto"));
	static ConstructorHelpers::FObjectFinder<UFont> Mono(TEXT("/Engine/EngineFonts/DroidSansMono.DroidSansMono"));
	ScreenSans = Sans.Object;
	ScreenMono = Mono.Object;
}

void AS2CShowDirector::BeginPlay()
{
	Super::BeginPlay();
	// which room this map is (the venue picker's catalog, the FOH, the seats) before the HUD reads it
	S2C::FVenueCatalog::SetCurrentMap(UGameplayStatics::GetCurrentLevelName(this, true));
	if (Palette.Num() < 4) Palette = { Hex(0xFF9745), Hex(0xC86BFF), Hex(0x7FB8FF), Hex(0xFFD08A) };
	TargetPalette = Palette;
	// -S2CPreview=<seconds>: run the show as if a song were playing from there (captures, tests)
	FParse::Value(FCommandLine::Get(), TEXT("S2CPreview="), PreviewSongTime);
	FParse::Value(FCommandLine::Get(), TEXT("S2CCaptureDir="), CaptureDirectory);
	FParse::Value(FCommandLine::Get(), TEXT("S2CCapturePrefix="), CapturePrefix);
	bFanPhones = FParse::Param(FCommandLine::Get(), TEXT("S2CFanPhones"));
	// -S2CPlay=<file>: load and play that file through the audio player on the first frame (tests without the dialog)
	// (once per run: a later map, after the venue picker or -S2CTravelAt, carries the song on instead of starting it again)
	static bool bAutoPlayed = false;
	if (!bAutoPlayed && FParse::Value(FCommandLine::Get(), TEXT("S2CPlay="), AutoPlayPath)) bAutoPlayed = true;
	FParse::Value(FCommandLine::Get(), TEXT("S2CScreenDump="), ScreenDumpDirectory);
	Look = MakeLook(TEXT(""), TEXT(""));
	FindRig();
	// the room's own exposure lift (S2CVenues: KSPO DOME), over the bias its show script set
	if (const float Ev = S2C::FVenueCatalog::Current().ExposureBoost; Ev != 0.f)
	{
		for (TActorIterator<APostProcessVolume> It(GetWorld()); It; ++It)
		{
			It->Settings.bOverride_AutoExposureBias = true;
			It->Settings.AutoExposureBias += Ev;
		}
	}
	UpdateScreens(FString());
	// the app's chrome (top/bottom bars, song and venue pickers); -S2CNoHud for clean captures
	if (!FParse::Param(FCommandLine::Get(), TEXT("S2CNoHud"))) Hud = S2C::CreateHud(this);
	// keep playing when the window is in the background or minimised (the engine mutes an unfocused game by default)
	FApp::SetUnfocusedVolumeMultiplier(1.f);
	// test hooks: -S2CLibraryFolder=<dir>, -S2CEnqueueAll (once the scan is done), -S2CPanel=library|venue|help
	if (US2CLibrarySubsystem* Library = GetGameInstance()->GetSubsystem<US2CLibrarySubsystem>())
	{
		FString Folder;
		if (FParse::Value(FCommandLine::Get(), TEXT("S2CLibraryFolder="), Folder)) Library->AddFolder(Folder);
		if (FParse::Param(FCommandLine::Get(), TEXT("S2CEnqueueAll")))
		{
			TWeakObjectPtr<US2CLibrarySubsystem> Weak(Library);
			auto Handle = MakeShared<FDelegateHandle>();
			*Handle = Library->OnLibraryChanged.AddLambda([Weak, Handle]
			{
				US2CLibrarySubsystem* L = Weak.Get();
				if (!L || L->IsScanning() || L->GetTracks().IsEmpty()) return;
				L->OnLibraryChanged.Remove(*Handle);
				L->Enqueue(L->GetTracks());
			});
		}
	}
	FString Panel;
	if (Hud && FParse::Value(FCommandLine::Get(), TEXT("S2CPanel="), Panel))
	{
		S2C::ToggleHudPanel(Hud, Panel == TEXT("library") ? S2C::EHudPanel::Library : Panel == TEXT("venue") ? S2C::EHudPanel::Venue : S2C::EHudPanel::Help);
	}
	if (US2CAudioSubsystem* Audio = Cast<US2CAudioSubsystem>(AudioSubsystem()))
	{
		Audio->OnPlaybackError.AddDynamic(this, &AS2CShowDirector::HandleAudioError);
		Audio->OnSongLoaded.AddDynamic(this, &AS2CShowDirector::HandleSongLoaded);
		// -S2CWet=<percent>: the dome's wet/dry mix (the sync probe measures with the dry path alone)
		float Wet = -1.f;
		if (FParse::Value(FCommandLine::Get(), TEXT("S2CWet="), Wet) && Wet >= 0.f) Audio->SetWetPercent(Wet);
		else
		{
			// the room's wet share (data.js position.wet: club 46 … dome 62)
			for (const S2C::FVenueInfo& V : S2C::FVenueCatalog::Get().Venues)
				if (V.Id == S2C::FVenueCatalog::Current().VenueId) Audio->SetWetPercent(V.Wet);
		}
		// -S2CVolume=<0..1>: the output level (graphics tests run silent: -S2CVolume=0; the song and the show run on)
		float Level = -1.f;
		if (FParse::Value(FCommandLine::Get(), TEXT("S2CVolume="), Level) && Level >= 0.f) Audio->SetVolume(Level);
		FParse::Value(FCommandLine::Get(), TEXT("S2COutputLatencyMs="), OutputLatencyMs);
		Audio->OutputLatencyOffsetSec = FMath::Clamp(OutputLatencyMs, 0.f, 250.f) / 1000.0;
	}
	// -S2CSyncProbe=<dir>: record the output (WASAPI loopback) and the lights' song time on one clock
	FString ProbeDir;
	if (FParse::Value(FCommandLine::Get(), TEXT("S2CSyncProbe="), ProbeDir)) SyncProbe = S2C::FSyncProbe::Start(ProbeDir);
	UE_LOG(LogSong2Concert, Log, TEXT("ShowDirector: %d beam sets, %d house lights, %d key lights, %d mover lights, fog %s, audio %s"),
		Beams.Num(), HouseLights.Num(), KeyLights.Num(), MoverLights.Num(), Fog ? TEXT("yes") : TEXT("no"),
		AudioSubsystem() ? TEXT("found") : TEXT("not built yet"));
}

void AS2CShowDirector::PlaceStart()
{
	// the game's default pawn (a sphere) stands at the map's PlayerStart, 30 m in front of the FOH camera: the listener
	// is the camera, so it goes (KSPO 360 looked straight at it), and out of the walk's traces
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (APawn* Pawn = PC->GetPawn())
		{
			Pawn->SetActorHiddenInGame(true);
			Pawn->SetActorEnableCollision(false);
		}
	}
	// the seat: the picker's ?S2CSeat=<block>-<row>-<num> (or FOH), else -S2CSeat= on the command line, else the room's
	FString SeatArg;
	if (const TCHAR* Option = GetWorld()->URL.GetOption(TEXT("S2CSeat="), nullptr)) SeatArg = Option;
	else FParse::Value(FCommandLine::Get(), TEXT("S2CSeat="), SeatArg);   // -S2CSeat=A12-3-7
	const S2C::FVenueCatalog& Venues = S2C::FVenueCatalog::Get();
	bool bPlaced = false;
	if (SeatArg == TEXT("FOH")) bPlaced = MoveToFoh();
	else if (!SeatArg.IsEmpty())
	{
		TArray<FString> P;
		SeatArg.ParseIntoArray(P, TEXT("-"));
		if (P.Num() == 3) bPlaced = MoveToSeat(P[0], FCString::Atoi(*P[1]), FCString::Atoi(*P[2]));
	}
	if (!bPlaced) bPlaced = MoveToSeat(Venues.DefaultBlock, Venues.DefaultRow, Venues.DefaultNum);   // "FOH" goes to MoveToFoh
	if (!bPlaced) UE_LOG(LogSong2Concert, Warning, TEXT("ShowDirector: no start place (seat '%s'), the map's camera stays"), *SeatArg);
	// -S2CPitch=<degrees>: look down (or up) from the start place, as a hand on the mouse would (tests: the FOH desk)
	// -S2CYaw=<degrees>: and turn that far round from it (tests: a stand off to the side)
	float Pitch = 0.f, Yaw = 0.f;
	const bool bPitch = FParse::Value(FCommandLine::Get(), TEXT("S2CPitch="), Pitch);
	if (FParse::Value(FCommandLine::Get(), TEXT("S2CYaw="), Yaw) || bPitch)
	{
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController(); PC && PC->GetViewTarget())
		{
			AActor* Camera = PC->GetViewTarget();
			FRotator R = Camera->GetActorRotation();
			if (bPitch) R.Pitch = Pitch;
			R.Yaw += Yaw;
			Camera->SetActorRotation(R);
			Walk.Home(Camera->GetActorLocation(), Camera->GetActorLocation() + R.Vector() * 1000.0, Walk.IsSitting() ? 120.f : 171.f);
		}
	}
	// the song the picker paused to change the map carries on from where it was, then in this room's response
	if (US2CAudioSubsystem* Audio = Cast<US2CAudioSubsystem>(AudioSubsystem()))
	{
		if (GetWorld()->URL.HasOption(TEXT("S2CResume"))) Audio->Play();
		Audio->UseRoomImpulse();
	}
}

void AS2CShowDirector::RestoreSeatCrowd()
{
	for (const FHiddenInstance& H : HiddenAtSeat)
	{
		if (H.Ism) H.Ism->UpdateInstanceTransform(H.Index, H.Transform, true, true, true);
	}
	HiddenAtSeat.Reset();
}

bool AS2CShowDirector::MoveToFoh()
{
	APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	AActor* Camera = PC ? PC->GetViewTarget() : nullptr;
	if (!Camera) return false;
	// the web's camera at FOH (dome.js buildDome: (0, 1.6 + 1.0, 122) m; the other rooms' <key>.ue.json fohEye),
	// the standing eye raised to the user's 1.71 m, looking at the stage
	const FVector Eye = S2C::FVenueCatalog::Get().FohEyeUE();
	const FVector Target = S2C::FVenueCatalog::Get().StageTargetUE();
	Camera->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation());
	Walk.Home(Eye, Target, 171.f);
	bWalkHome = true;
	RestoreSeatCrowd();
	SeatBlock = HomeBlock = TEXT("FOH");
	SeatRow = SeatNum = HomeRow = HomeNum = 0;
	UE_LOG(LogSong2Concert, Log, TEXT("ShowDirector: FOH"));
	return true;
}

bool AS2CShowDirector::MoveToSeat(const FString& Block, int32 Row, int32 Num)
{
	// walk.js sitAt: the seated eye over the seat, looking at the stage; the person and the light stick that
	// were in that place step out (the listener's own place stays empty, as create_dome_crowd.py leaves A25 6-4)
	const S2C::FVenueCatalog& Venues = S2C::FVenueCatalog::Get();
	const S2C::FSeat* Seat = Venues.Find(Block, Row, Num);
	APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	AActor* Camera = PC ? PC->GetViewTarget() : nullptr;
	if (Block == TEXT("FOH")) return MoveToFoh();
	if (!Seat || !Camera) return false;
	const FVector Eye = Venues.EyeUE(*Seat);
	Camera->SetActorLocationAndRotation(Eye, (Venues.StageTargetUE() - Eye).Rotation());
	Walk.Home(Eye, Venues.StageTargetUE(), Seat->bStanding ? 171.f : 120.f);
	bWalkHome = true;

	RestoreSeatCrowd();
	HideCrowdAt(S2C::FVenueCatalog::SeatUE(*Seat));
	SeatBlock = HomeBlock = Block; SeatRow = HomeRow = Row; SeatNum = HomeNum = Num;
	UE_LOG(LogSong2Concert, Log, TEXT("ShowDirector: seat %s row %d seat %d, eye %s, %d instances stepped out"), *Block, Row, Num, *Eye.ToCompactString(), HiddenAtSeat.Num());
	return true;
}

void AS2CShowDirector::HideCrowdAt(const FVector& Place)
{
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		TArray<UInstancedStaticMeshComponent*> Isms;
		It->GetComponents(Isms);
		const bool bSticks = It->ActorHasTag(TEXT("S2C.Sticks"));
		for (UInstancedStaticMeshComponent* Ism : Isms)
		{
			const UStaticMesh* Mesh = Ism->GetStaticMesh();
			if (!bSticks && !(Mesh && Mesh->GetName().StartsWith(TEXT("P_h")))) continue;
			const float Reach = bSticks ? 70.f : 45.f;
			for (int32 I = 0; I < Ism->GetInstanceCount(); ++I)
			{
				FTransform T;
				Ism->GetInstanceTransform(I, T, true);
				const FVector D = T.GetLocation() - Place;
				if (FVector2D(D.X, D.Y).Size() > Reach || D.Z < -60.f || D.Z > 260.f) continue;
				HiddenAtSeat.Add({ Ism, I, T });
				FTransform Away = T;
				Away.AddToTranslation(FVector(0, 0, -100000.f));
				Ism->UpdateInstanceTransform(I, Away, true, true, true);
			}
		}
	}
}

int32 AS2CShowDirector::FindSeatNear(const FVector& Feet)
{
	if (SeatSpots.IsEmpty())
	{
		for (const auto& [Block, Rows] : S2C::FVenueCatalog::Get().Rows)
			for (const auto& [Row, Seats] : Rows)
				for (const S2C::FSeat& S : Seats)
				{
					if (S.bStanding) continue;
					const int32 Id = SeatSpots.Add({ S2C::FVenueCatalog::SeatUE(S), Block, Row, S.Num });
					const FVector& P = SeatSpots[Id].Place;
					SeatCells.FindOrAdd(FIntPoint(FMath::FloorToInt(P.X / 200.f), FMath::FloorToInt(P.Y / 200.f))).Add(Id);
				}
		UE_LOG(LogSong2Concert, Log, TEXT("ShowDirector: %d seats to sit in, %d cells"), SeatSpots.Num(), SeatCells.Num());
	}
	// stands.js seatFinder: within 0.9 m, the feet no lower than 5 cm under the seat's place and no more than 0.5 m over
	const int32 Cx = FMath::FloorToInt(Feet.X / 200.f), Cy = FMath::FloorToInt(Feet.Y / 200.f);
	int32 Best = -1;
	float Bd = 90.f;
	for (int32 I = -1; I <= 1; ++I)
		for (int32 J = -1; J <= 1; ++J)
			if (const TArray<int32>* Cell = SeatCells.Find(FIntPoint(Cx + I, Cy + J)))
				for (int32 Id : *Cell)
				{
					const FVector& P = SeatSpots[Id].Place;
					if (Feet.Z < P.Z - 5.f || Feet.Z > P.Z + 50.f) continue;
					const float D = FVector2D(P.X - Feet.X, P.Y - Feet.Y).Size();
					if (D < Bd) { Bd = D; Best = Id; }
				}
	return Best;
}

void AS2CShowDirector::ProbeGround()
{
	FString File, Text;
	TArray<TSharedPtr<FJsonValue>> Points;
	if (!FParse::Value(FCommandLine::Get(), TEXT("S2CGroundProbe="), File) || !FFileHelper::LoadFileToString(Text, *File)) return;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Points)) return;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(S2CProbe), true);
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		TArray<UInstancedStaticMeshComponent*> Isms;
		It->GetComponents(Isms);
		for (UInstancedStaticMeshComponent* Ism : Isms) if (S2C::FWalk::PassesThrough(*It, Ism)) Params.AddIgnoredComponent(Ism);   // as the walk
	}
	auto Down = [&](double X, double Y, double From, double& Z) -> bool
	{
		FHitResult H;
		if (!GetWorld()->LineTraceSingleByChannel(H, FVector(X, Y, From), FVector(X, Y, -40000.0), ECC_Visibility, Params)) return false;
		Z = H.ImpactPoint.Z;
		return true;
	};
	for (const TSharedPtr<FJsonValue>& V : Points)
	{
		const TSharedPtr<FJsonObject> O = V->AsObject();
		if (O->HasField(TEXT("ux")))
		{
			// the walk's own rules (S2CWalk CanStand / Slide) along a line, 25 cm a step
			const FVector2D Dir(O->GetNumberField(TEXT("ux")), O->GetNumberField(TEXT("uy")));
			FVector2D At(O->GetNumberField(TEXT("x")), O->GetNumberField(TEXT("y")));
			double Gz = 0.0;
			if (!Down(At.X, At.Y, O->GetNumberField(TEXT("floor")) + 150.0, Gz)) { UE_LOG(LogSong2Concert, Log, TEXT("S2CWalkProbe %s %d s=%.2f: no start ground"), *O->GetStringField(TEXT("lv")), int32(O->GetNumberField(TEXT("i"))), O->GetNumberField(TEXT("s"))); continue; }
			FString Profile = FString::Printf(TEXT("%.0f"), Gz), Why = TEXT("through");
			const double Len = (O->GetNumberField(TEXT("L")) + 6.0) * 100.0;
			double Gone = 0.0;
			for (; Gone < Len; Gone += 25.0)
			{
				const FVector2D Next = At + Dir * 25.0;
				// a wall at the knee or the eye
				FHitResult Wall;
				bool bWall = false;
				for (const double H : { 155.0, 171.0 })
					bWall |= GetWorld()->LineTraceSingleByChannel(Wall, FVector(At.X, At.Y, Gz + H), FVector(Next.X + Dir.X * 30.0, Next.Y + Dir.Y * 30.0, Gz + H), ECC_Visibility, Params);
				if (bWall) { Why = FString::Printf(TEXT("wall (%s)"), Wall.GetComponent() ? *Wall.GetComponent()->GetName() : TEXT("?")); break; }
				double G = 0.0;
				if (!Down(Next.X, Next.Y, Gz + 150.0, G)) { Why = TEXT("no ground ahead"); break; }
				if (G < Gz - 150.0) { Why = FString::Printf(TEXT("drop %.0f"), Gz - G); break; }
				const double Rise = G - Gz;
				if (Rise > 85.0)
				{
					int32 On = 0;
					const FVector2D C = Next + Dir * 30.0;
					for (int32 K = 0; K < 8; ++K) { double Hk = 0.0; const double A = K * PI / 4; if (Down(C.X + FMath::Cos(A) * 60.0, C.Y + FMath::Sin(A) * 60.0, G + 50.0, Hk) && Hk >= G - 15.0) ++On; }
					if (On < 5) { Why = FString::Printf(TEXT("rise %.0f too narrow (%d/8)"), Rise, On); break; }
				}
				if (Rise > 2.0)
				{
					FHitResult Head;
					if (GetWorld()->LineTraceSingleByChannel(Head, FVector(Next.X, Next.Y, G + 5.0), FVector(Next.X, Next.Y, G + 186.0), ECC_Visibility, Params))
					{ Why = FString::Printf(TEXT("headroom %.0f (%s)"), Head.Distance, Head.GetComponent() ? *Head.GetComponent()->GetName() : TEXT("?")); break; }
				}
				At = Next;
				Gz = G;
				if (int32(Gone) % 50 == 0) Profile += FString::Printf(TEXT(" %.0f"), Gz);
			}
			UE_LOG(LogSong2Concert, Log, TEXT("S2CWalkProbe %s %d %s s=%.2f: %s after %.2f m (L %.2f) | %s"), *O->GetStringField(TEXT("lv")), int32(O->GetNumberField(TEXT("i"))),
				*O->GetStringField(TEXT("label")), O->GetNumberField(TEXT("s")), *Why, Gone / 100.0, O->GetNumberField(TEXT("L")), *Profile);
			continue;
		}
		const double X = O->GetNumberField(TEXT("x")), Y = O->GetNumberField(TEXT("y")), Top = O->GetNumberField(TEXT("top"));
		FHitResult Hit;
		const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, FVector(X, Y, Top + 300.0), FVector(X, Y, -40000.0), ECC_Visibility, Params);
		UE_LOG(LogSong2Concert, Log, TEXT("S2CProbe %s %d %s t=%.2f (%.0f, %.0f): %s"), *O->GetStringField(TEXT("lv")), int32(O->GetNumberField(TEXT("i"))),
			*O->GetStringField(TEXT("label")), O->GetNumberField(TEXT("t")), X, Y,
			bHit ? *FString::Printf(TEXT("ground %.0f on %s (%s)"), Hit.ImpactPoint.Z, Hit.GetActor() ? *Hit.GetActor()->GetName() : TEXT("?"),
				Hit.GetComponent() && Cast<UStaticMeshComponent>(Hit.GetComponent()) && Cast<UStaticMeshComponent>(Hit.GetComponent())->GetStaticMesh()
					? *Cast<UStaticMeshComponent>(Hit.GetComponent())->GetStaticMesh()->GetName() : TEXT("?")) : TEXT("no ground"));
	}
}

void AS2CShowDirector::HandleWalkSeat(int32 Seat, bool bSitting)
{
	// App.jsx setActiveSeat: the seat underfoot is the one shown; off the seats, the one the listener came in by
	if (SeatSpots.IsValidIndex(Seat))
	{
		const FSeatSpot& S = SeatSpots[Seat];
		SeatBlock = S.Block; SeatRow = S.Row; SeatNum = S.Num;
	}
	else { SeatBlock = HomeBlock; SeatRow = HomeRow; SeatNum = HomeNum; }
	if (bSitting && SeatSpots.IsValidIndex(Seat))
	{
		RestoreSeatCrowd();
		HideCrowdAt(SeatSpots[Seat].Place);
		UE_LOG(LogSong2Concert, Log, TEXT("ShowDirector: sat down at %s row %d seat %d, %d instances stepped out"), *SeatBlock, SeatRow, SeatNum, HiddenAtSeat.Num());
	}
}

void AS2CShowDirector::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Hud) { S2C::DestroyHud(Hud); Hud.Reset(); }
	if (SyncProbe) { SyncProbe->Finish(); SyncProbe.Reset(); }
	Super::EndPlay(Reason);
}

void AS2CShowDirector::HandleAudioError(FString Message)
{
	PendingLoad.Reset();
	UE_LOG(LogSong2Concert, Warning, TEXT("ShowDirector: audio error: %s"), *Message);
}

void AS2CShowDirector::HandleSongLoaded(FString Path, double DurationSeconds)
{
	// Audio's public contract supplies the path; the tags are read from the file here (web metadata.js).
	// The look is seeded from what the walls show, title|artist (stage.js songLook).
	PendingLoad.Reset();
	FS2CTrackMeta Meta;
	S2C::ReadTrackMeta(Path, Meta);
	const FString LookArtist = Meta.Artist.IsEmpty() ? TEXT("your file") : Meta.Artist;
	Look = MakeLook(S2C::DisplayTitle(Path, Meta), LookArtist);
	CurrentTitle = S2C::DisplayTitle(Path, Meta);
	CurrentArtist = Meta.Artist;
	CurrentAlbum = Meta.Album;
	UE_LOG(LogSong2Concert, Log, TEXT("ShowDirector: song loaded %s (%.2fs) title '%s' artist '%s' picture %d bytes"), *Path, DurationSeconds,
		*S2C::DisplayTitle(Path, Meta), *Meta.Artist, Meta.Picture.Num());
	UpdateScreens(Path);
}

void AS2CShowDirector::UpdateScreens(const FString& Path)
{
	if (ScreenMids.Num() == 0) return;
	const FString Covers = FPaths::ProjectContentDir() / TEXT("NonAssets/Screens");
	S2C::FSleeve Sleeve;
	S2C::FScreenText Text;
	// art.js install: the rig takes its colours from a real picture, the app's own palette otherwise
	S2C::FPalette Pal = S2C::AppPalette();
	if (Path.IsEmpty())
	{
		// art.js idleSleeve: before a file is loaded, the app's mark small on black
		S2C::LoadSleeveFile(Covers / TEXT("cover-idle.png"), Sleeve);
	}
	else
	{
		FS2CTrackMeta Meta;
		S2C::ReadTrackMeta(Path, Meta);
		// a file's own picture, else the drawn sleeve the app gives a file without one (App.jsx cover: 'blueRoom')
		if (Meta.Picture.Num() && S2C::DecodeSleeve(Meta.Picture, Sleeve)) Pal = S2C::ExtractPalette(Sleeve);
		else S2C::LoadSleeveFile(Covers / TEXT("cover-blueRoom.png"), Sleeve);
		Text.Label = TEXT("NOW PLAYING");
		Text.Title = S2C::DisplayTitle(Path, Meta);
		Text.Artist = Meta.Artist;
		// art.js labelColor: the lead colour at full brightness, a quarter of the way to white
		const FLinearColor A = Pal.A / FMath::Max(1e-4f, Pal.A.GetMax());
		Text.Accent = FMath::Lerp(A, FLinearColor::White, .25f);
		Text.Accent.A = 1.f;
	}
	TargetPalette = { Pal.A, Pal.B, Pal.C, Pal.D };
	PaletteKind = Pal.Kind;
	UE_LOG(LogSong2Concert, Log, TEXT("ShowDirector: palette %s a #%s b #%s c #%s d #%s"), *Pal.Kind, *Pal.A.ToFColor(true).ToHex(),
		*Pal.B.ToFColor(true).ToHex(), *Pal.C.ToFColor(true).ToHex(), *Pal.D.ToFColor(true).ToHex());
	FohScreens.SetCover(Path.IsEmpty() ? nullptr : &Sleeve);
	if (!Sleeve.IsValid())
	{
		UE_LOG(LogSong2Concert, Warning, TEXT("ShowDirector: no sleeve for the screens (%s)"), *Covers);
		return;
	}
	const S2C::FScreenFonts Fonts{ ScreenSans, ScreenMono };
	for (int32 I = 0; I < ScreenMids.Num(); ++I)
	{
		if (!S2C::DrawScreen(this, ScreenTargets[I], Sleeve, Text, Fonts))
		{
			UE_LOG(LogSong2Concert, Warning, TEXT("ShowDirector: screen %d not drawn"), I);
			continue;
		}
		ScreenMids[I]->SetScalarParameterValue(TEXT("Expo"), Sleeve.Expo());
	}
	// stage.js applyArt: the main wall's light takes the average of what it shows (regionColor: the sRGB
	// average, linearised), normalised for its colour, its brightest channel times the sleeve's grading for its level
	int32 Main = INDEX_NONE;
	for (int32 I = 0; I < ScreenAspects.Num(); ++I) if (Main == INDEX_NONE || ScreenAspects[I] > ScreenAspects[Main]) Main = I;
	if (ScreenLight && Main != INDEX_NONE)
	{
		TArray<FColor> Px;
		if (FTextureRenderTargetResource* Res = ScreenTargets[Main]->GameThread_GetRenderTargetResource(); Res && Res->ReadPixels(Px) && Px.Num())
		{
			double R = 0, G = 0, B = 0;
			int32 N = 0;
			for (int32 i = 0; i < Px.Num(); i += 7) { R += Px[i].R; G += Px[i].G; B += Px[i].B; ++N; }
			const FLinearColor Avg = FLinearColor::FromSRGBColor(FColor(uint8(R / N + .5), uint8(G / N + .5), uint8(B / N + .5)));
			const float Max = FMath::Max3(Avg.R, Avg.G, Avg.B);
			ScreenLightTint = Avg / FMath::Max(.05f, Max);
			ScreenLightTint.A = 1.f;
			ScreenLightLum = Max * Sleeve.Expo();
			UE_LOG(LogSong2Concert, Log, TEXT("ShowDirector: screen light tint #%s level %.3f"), *ScreenLightTint.ToFColor(true).ToHex(), ScreenLightLum);
		}
		float Bright = 1.85f;
		if (ScreenMids[Main]->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Bright")), Bright)) ScreenLightBright = Bright;
	}
	if (!ScreenDumpDirectory.IsEmpty())
	{
		const int32 Shot = ScreenDumpCount++;
		GetWorldTimerManager().SetTimerForNextTick([this, Shot]()
		{
			for (int32 I = 0; I < ScreenTargets.Num(); ++I)
			{
				UKismetRenderingLibrary::ExportRenderTarget(this, ScreenTargets[I], ScreenDumpDirectory, FString::Printf(TEXT("screen-%d-%d.png"), Shot, I));
			}
		});
	}
}

void AS2CShowDirector::BindFlashFaces(FFlashBank& Bank, TSet<const UStaticMeshComponent*>& Taken)
{
	static const FName FaceMaterialName(TEXT("M_S2C_FlashFace"));
	const FName Kind = Bank.bBlinder ? FName(TEXT("blinder")) : FName(TEXT("strobe"));
	const FString& Map = S2C::FVenueCatalog::Current().Map;
	// Compatibility for maps baked before the flash face material was assigned.
	auto IsLegacyFace = [&](FName Name)
	{
		if (Map == TEXT("Stadium")) return Name == (Bank.bBlinder ? FName(TEXT("I_SG2_51")) : FName(TEXT("I_SG2_53")));
		if (Map == TEXT("Stadium360")) return Bank.bBlinder
			? Name == TEXT("I_SR3_69") || Name == TEXT("I_Concert_equipment_2") : Name == TEXT("I_SR3_71");
		return Map == TEXT("Club") && Bank.bBlinder && (Name == TEXT("S_Mesh_8") || Name == TEXT("S_Mesh_9")
			|| Name == TEXT("S_Mesh_10") || Name == TEXT("S_Mesh_11"));
	};
	TArray<FVector> Origins;
	for (int32 I = 0; I < Bank.Level.Num(); ++I)
	{
		FTransform T;
		Bank.Beam->GetInstanceTransform(I, T, true);
		Origins.Add(T.GetLocation());
	}
	TArray<FVector> OtherOrigins;
	for (const FFlashBank& Other : Flashes)
	{
		if (&Other == &Bank) continue;
		for (int32 I = 0; I < Other.Level.Num(); ++I)
		{
			FTransform T;
			if (Other.Beam->GetInstanceTransform(I, T, true)) OtherOrigins.Add(T.GetLocation());
		}
	}
	UMaterialInterface* FlashFaceMaterial = nullptr;
	TSet<int32> BoundUnits;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		TArray<UStaticMeshComponent*> Meshes;
		It->GetComponents(Meshes);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (Taken.Contains(Mesh) || !Mesh->GetStaticMesh()) continue;
			const bool bTagged = Mesh->ComponentHasTag(TEXT("S2C.FlashFace"));
			const bool bLegacy = IsLegacyFace(Mesh->GetStaticMesh()->GetFName());
			UMaterialInterface* Material = Mesh->GetMaterial(0);
			const UMaterial* BaseMaterial = Material ? Material->GetBaseMaterial() : nullptr;
			const bool bFaceMaterial = BaseMaterial && BaseMaterial->GetFName() == FaceMaterialName;
			if ((!bTagged && !bLegacy && !bFaceMaterial) || (bTagged && !Mesh->ComponentHasTag(Kind))) continue;

			UInstancedStaticMeshComponent* Face = Cast<UInstancedStaticMeshComponent>(Mesh);
			TArray<int32> Units;
			const int32 Count = Face ? Face->GetInstanceCount() : 1;
			int32 Matched = 0;
			for (int32 I = 0; I < Count; ++I)
			{
				FTransform T;
				if (Face && !Face->GetInstanceTransform(I, T, true)) { Units.Add(INDEX_NONE); continue; }
				const FVector Position = Face ? T.GetLocation() : Mesh->Bounds.Origin;
				int32 Unit = INDEX_NONE;
				double Best = FMath::Square(150.0);
				for (int32 J = 0; J < Origins.Num(); ++J)
				{
					const double Distance = FVector::DistSquared(Position, Origins[J]);
					if (Distance < Best) { Best = Distance; Unit = J; }
				}
				// Existing authored face material does not encode its bank.
				// Adjacent strobes and blinders can both fall within the matching radius.
				if (!bTagged && !bLegacy && Unit != INDEX_NONE)
				{
					for (const FVector& Other : OtherOrigins)
						if (FVector::DistSquared(Position, Other) < Best) { Unit = INDEX_NONE; break; }
				}
				Units.Add(Unit);
				Matched += Unit != INDEX_NONE;
			}
			// A component shares its material across instances. Leave unrelated geometry alone.
			if (!Matched || Matched != Count) continue;
			if (!bFaceMaterial)
			{
				if (!FlashFaceMaterial) FlashFaceMaterial = LoadObject<UMaterialInterface>(nullptr,
					TEXT("/Game/Porting/Materials/M_S2C_FlashFace.M_S2C_FlashFace"));
				if (!FlashFaceMaterial) continue;
			}
			if (!Face)
			{
				// Club exports its lamp faces as individual world-baked static meshes.
				Face = NewObject<UInstancedStaticMeshComponent>(this);
				Face->SetMobility(EComponentMobility::Movable);
				Face->SetStaticMesh(Mesh->GetStaticMesh());
				Face->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Face->SetCastShadow(false);
				Face->SetNumCustomDataFloats(3);
				Face->SetMaterial(0, bFaceMaterial ? Mesh->GetMaterial(0) : FlashFaceMaterial);
				AddInstanceComponent(Face);
				Face->RegisterComponent();
				Face->AddInstance(Mesh->GetComponentTransform(), true);
				Mesh->SetVisibility(false);
			}
			else
			{
				if (Face->NumCustomDataFloats < 3) Face->SetNumCustomDataFloats(3);
				if (!bFaceMaterial) Face->SetMaterial(0, FlashFaceMaterial);
			}
			for (int32 Unit : Units) BoundUnits.Add(Unit);
			Taken.Add(Mesh);
			Bank.Faces.Add(Face, MoveTemp(Units));
		}
	}
	if (BoundUnits.Num() != Origins.Num())
		UE_LOG(LogSong2Concert, Warning, TEXT("ShowDirector: %s faces bound for %d/%d units"), *Kind.ToString(), BoundUnits.Num(), Origins.Num());
}

void AS2CShowDirector::ConfigureRoundCues(FBeamSet& Set)
{
	const S2C::FRoom& Room = S2C::FVenueCatalog::Current();
	const FVector Centre(0, StageZ * 100, 0);

	// KSPO 360 and Arena 360: drive overhead rows directly in world space so each
	// truss keeps the web's cardinal/long-side aim (crossing beams in front of the
	// screens) and floor fixtures stay world-aimed, while hiding milky wash cones.
	if (Room.VenueId == TEXT("gymnastic-arena") || Room.VenueId == TEXT("arena"))
	{
		const bool bKspo = Room.VenueId == TEXT("gymnastic-arena");
		const double DeckZ = bKspo ? 138.0 : 155.0;
		const double RigZ = bKspo ? 2020.0 : 2480.0;
		int32 GroupCounts[16]{};
		for (int32 I = 0; I < Set.Fixtures.Num(); ++I)
		{
			FPose& Pose = Set.Fixtures[I];
			Pose.SectorCue.Reset();
			Pose.SectorYaw = 0.0;
			FFixture& S = Pose.Fixture;
			if (S.Kind == EFixture::Wash) S.BeamGain = 0.f;
			if (S.bFloor) continue;

			const double Reach = Set.Scale[I].X;
			S.Stage = FVector(Centre.X, Centre.Y, DeckZ);
			S.Span = Reach * .48;
			S.Lift = 1.f;
			S.bStrobe = (S.Kind == EFixture::Beam || S.Kind == EFixture::Spot);

			double Yaw = 0.0;
			int32 Group = 0;
			float Gain = 0.58f;
			if (bKspo)
			{
				if (S.Kind == EFixture::Beam && (S.Mount - Centre).Size2D() < 300.0)
				{
					Group = 12;
					Yaw = 0.0;
					Gain = 0.50f;
				}
				else
				{
					const FVector D = S.Mount - Centre;
					const int32 Side = (FMath::Abs(D.Y) >= FMath::Abs(D.X)) ? (D.Y >= 0 ? 0 : 2) : (D.X >= 0 ? 1 : 3);
					static constexpr double Yaws[] = { 0.0, HALF_PI, PI, -HALF_PI };
					Yaw = Yaws[Side];
					const int32 KindOff = S.Kind == EFixture::Beam ? 0 : S.Kind == EFixture::Spot ? 1 : 2;
					Group = Side * 3 + KindOff;
				}
			}
			else
			{
				if (S.Kind == EFixture::Beam)
				{
					const int32 Side = S.Mount.X < Centre.X ? 0 : 1;
					Yaw = Side == 0 ? -HALF_PI : HALF_PI;
					Group = Side;
				}
				else
				{
					const int32 Side = S.Mount.Y < Centre.Y ? 0 : 1;
					Yaw = Side == 0 ? PI : 0.0;
					Group = 2 + Side;
				}
			}
			if (S.Kind == EFixture::Wash) Gain = 0.f;
			S.BeamGain = Gain;
			S.House = Centre + FVector(FMath::Sin(Yaw) * Reach * 55.0, FMath::Cos(Yaw) * Reach * 55.0, RigZ * .39);
			S.Group = Group;
			S.Index = GroupCounts[Group]++;
		}
		for (FPose& Pose : Set.Fixtures)
		{
			if (!Pose.Fixture.bFloor) Pose.Fixture.Count = GroupCounts[Pose.Fixture.Group];
		}
		return;
	}

	int32 Counts[8]{};
	for (int32 I = 0; I < Set.Fixtures.Num(); ++I)
	{
		FPose& Pose = Set.Fixtures[I];
		if (Pose.Fixture.bFloor)
		{
			Pose.SectorCue.Reset();
			continue;
		}
		Pose.Fixture.Lift = 1.f;
		Pose.Fixture.BeamGain = Pose.Fixture.Kind == EFixture::Par ? .12f : .58f;
		FFixture& Cue = Pose.SectorCue.Emplace(Pose.Fixture);
		FVector Radial = Cue.Mount - Centre;
		if (Radial.SizeSquared2D() < FMath::Square(100.0)) Radial = Cue.HomeAim;
		const double Angle = FMath::RadiansToDegrees(FMath::Atan2(-Radial.X, Radial.Y));
		const int32 Sector = (FMath::RoundToInt(Angle / 90.0) + 4) % 4;
		Pose.SectorYaw = Sector * 90.0;
		const auto Local = [&](FVector V) { return V.RotateAngleAxis(-Pose.SectorYaw, FVector::UpVector); };
		Cue.Mount = Local(Cue.Mount - Centre);
		Cue.Stage = Local(Cue.Stage - Centre);
		Cue.HomeAim = Local(Cue.HomeAim);
		const double Reach = Set.Scale[I].X;
		Cue.House = FVector(Cue.Stage.X, Cue.Stage.Y + Reach * 55, Cue.Mount.Z * .39);
		Cue.Span = Reach * .48;
		Cue.Group = Sector * 2;
		Cue.Index = Counts[Cue.Group]++;
	}
	for (FPose& Pose : Set.Fixtures)
	{
		if (Pose.SectorCue.IsSet()) Pose.SectorCue->Count = Counts[Pose.SectorCue->Group];
	}
}

static void ReadRoundBeamBounds(const FString& MapKey, FBox& Bounds)
{
	FString Text;
	TSharedPtr<FJsonObject> Map;
	if (!FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("NonAssets/Venues") / (MapKey + TEXT("-block-map.json"))))
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Map) || !Map) return;
	const TArray<TSharedPtr<FJsonValue>>* Outline = nullptr;
	double Offset = 0;
	if (!Map->TryGetArrayField(TEXT("outer"), Outline) || !Outline || Outline->IsEmpty() || !Map->TryGetNumberField(TEXT("dz"), Offset)) return;
	FBox Footprint(ForceInit);
	for (const auto& Point : *Outline)
	{
		const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
		if (Point->TryGetArray(Pair) && Pair && Pair->Num() == 2)
			Footprint += FVector((*Pair)[0]->AsNumber(), (*Pair)[1]->AsNumber() + Offset, 0);
	}
	if (!Footprint.IsValid || Footprint.GetSize().X <= 0 || Footprint.GetSize().Y <= 0) return;
	const double Height = FMath::Max(63.0, Footprint.GetExtent().GetMax());
	Bounds = FBox(FVector(Footprint.Min.X - 3, Footprint.Min.Y - 3, -1),
		FVector(Footprint.Max.X + 3, Footprint.Max.Y + 3, Height));
}

void AS2CShowDirector::FindRig()
{
	TMap<FName, UInstancedStaticMeshComponent*> FixtureMeshes;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		AActor* A = *It;
		TArray<UInstancedStaticMeshComponent*> Isms;
		A->GetComponents(Isms);
		if (A->ActorHasTag(TEXT("S2C.Beams")))
		{
			for (UInstancedStaticMeshComponent* Ism : Isms)
			{
				if (Ism->ComponentTags.Num() == 0) continue;
				FBeamSet Set;
				Set.Ism = Ism;
				Set.Kind = Ism->ComponentTags[0];
				for (const FName& Tag : Ism->ComponentTags)
				{
					FString K, V;
					if (Tag.ToString().Split(TEXT("="), &K, &V))
					{
						if (K == TEXT("aperture")) Set.Aperture = FCString::Atof(*V);
					}
				}
				for (int32 i = 0; i < Ism->GetInstanceCount(); ++i)
				{
					FTransform T;
					Ism->GetInstanceTransform(i, T, true);
					Set.Origin.Add(T.GetLocation());
					const FVector Optical = Set.Kind == TEXT("stand4f") ? T.GetRotation().GetUpVector() : T.GetRotation().GetRightVector();
					Set.Dir.Add(Optical);
					Set.Scale.Add(T.GetScale3D());
					Set.DrawTransforms.Add(T);
				}
				Beams.Add(MoveTemp(Set));
			}
		}
		else
		{
			for (UInstancedStaticMeshComponent* Ism : Isms)
			{
				const UStaticMesh* Mesh = Ism->GetStaticMesh();
				if (Mesh && Mesh->GetName().StartsWith(TEXT("I_"))) FixtureMeshes.Add(Mesh->GetFName(), Ism);
			}
		}
		if (A->ActorHasTag(TEXT("S2C.HouseSpot")))
		{
			TArray<ULightComponent*> Lights;
			A->GetComponents(Lights);
			for (ULightComponent* Light : Lights) HouseLights.Add({ Light, Light->Intensity });
		}
		TArray<USpotLightComponent*> Spots;
		A->GetComponents(Spots);
		for (USpotLightComponent* S : Spots)
		{
			if (A->ActorHasTag(TEXT("S2C.KeyLight"))) KeyLights.Add(S);
			if (A->ActorHasTag(TEXT("S2C.MoverLight"))) MoverLights.Add(S);
		}
		if (A->ActorHasTag(TEXT("S2C.Fog"))) Fog = A->FindComponentByClass<UExponentialHeightFogComponent>();
		if (A->ActorHasTag(TEXT("S2C.ScreenLight"))) ScreenLight = A->FindComponentByClass<URectLightComponent>();
		if (A->ActorHasTag(TEXT("S2C.Screen")))
		{
			// an LED wall (create_dome_screens.py): its face material takes the drawn content as "Art"
			float Aspect = 16.f / 9.f;
			for (const FName& Tag : A->Tags)
			{
				FString K, V;
				if (Tag.ToString().Split(TEXT("="), &K, &V) && K == TEXT("aspect")) Aspect = FCString::Atof(*V);
			}
			UStaticMeshComponent* Face = A->FindComponentByClass<UStaticMeshComponent>();
			UMaterialInstanceDynamic* Mid = Face ? Face->CreateDynamicMaterialInstance(0) : nullptr;
			if (Mid)
			{
				UTextureRenderTarget2D* Target = S2C::MakeScreenTarget(this, Aspect, Aspect >= 2.0f ? 4096 : 2048);
				Mid->SetTextureParameterValue(TEXT("Art"), Target);
				ScreenMids.Add(Mid);
				ScreenTargets.Add(Target);
				ScreenAspects.Add(Aspect);
			}
		}
		if (A->ActorHasTag(TEXT("S2C.LocalHaze")))
		{
			if (auto* Volume = A->FindComponentByClass<ULocalFogVolumeComponent>()) LocalHaze.Add(Volume);
		}
	}
	BankTaken.Reset();
	const S2C::FRoom& Room = S2C::FVenueCatalog::Current();
	if (Room.VenueId == TEXT("theater")) FindTheaterRig(Room.Mode == TEXT("op"), FixtureMeshes);
	const bool bRound = Room.Mode == TEXT("360");
	if (bRound) ReadRoundBeamBounds(Room.MapKey, BeamRoomBounds);
	for (FBeamSet& Set : Beams)
	{
		BindFixtureParts(Set, FixtureMeshes);
		if (bRound && Set.Kind != TEXT("stand4f")) ConfigureRoundCues(Set);
	}

	// blinders and strobes (create_dome_show.py): the wide beams and flares on Show_Flash, the lamp faces in the venue's
	// instanced meshes (concert-production.js flashUnits), a real light per unit
	TArray<UInstancedStaticMeshComponent*> FlashFlares;
	TSet<const UStaticMeshComponent*> FacesTaken;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (!It->ActorHasTag(TEXT("S2C.Flash"))) continue;
		TArray<UInstancedStaticMeshComponent*> Isms;
		It->GetComponents(Isms);
		for (UInstancedStaticMeshComponent* Ism : Isms)
		{
			if (Ism->ComponentHasTag(TEXT("flare"))) { FlashFlares.Add(Ism); continue; }
			const bool bBlinder = Ism->ComponentHasTag(TEXT("blinder"));
			if (!bBlinder && !Ism->ComponentHasTag(TEXT("strobe"))) continue;
			FFlashBank Bank;
			Bank.bBlinder = bBlinder;
			Bank.Beam = Ism;
			Bank.Level.SetNumZeroed(Ism->GetInstanceCount());
			Flashes.Add(Bank);
		}
	}
	for (FFlashBank& Bank : Flashes)
	{
		BindFlashFaces(Bank, FacesTaken);
		for (UInstancedStaticMeshComponent* F : FlashFlares)
		{
			if (F->ComponentHasTag(Bank.bBlinder ? TEXT("blinder") : TEXT("strobe"))) { Bank.Flare = F; break; }
		}
	}
	TArray<USpotLightComponent*> FlashLights;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (!It->ActorHasTag(TEXT("S2C.FlashLight"))) continue;
		if (USpotLightComponent* L = It->FindComponentByClass<USpotLightComponent>()) FlashLights.Add(L);
	}
	FlashLights.Sort([](const USpotLightComponent& A, const USpotLightComponent& B) { return A.GetOwner()->GetName() < B.GetOwner()->GetName(); });
	for (FFlashBank& Bank : Flashes)
	{
		for (USpotLightComponent* L : FlashLights)
		{
			if (L->GetOwner()->ActorHasTag(Bank.bBlinder ? TEXT("blinder") : TEXT("strobe")))
			{
				Bank.Candela = FMath::Max(Bank.Candela, L->Intensity);
				Bank.Lights.Add(L);
				L->SetIntensity(0.f);
			}
		}
		UE_LOG(LogSong2Concert, Log, TEXT("ShowDirector: %s: %d units, %d face components, flare %s, %d lights at %.0f cd"), Bank.bBlinder ? TEXT("blinders") : TEXT("strobes"),
			Bank.Level.Num(), Bank.Faces.Num(),
			Bank.Flare ? TEXT("yes") : TEXT("missing"), Bank.Lights.Num(), Bank.Candela);
	}
	MoverLights.Sort([](const USpotLightComponent& L, const USpotLightComponent& R) { return L.GetOwner()->GetName() < R.GetOwner()->GetName(); });
}

void AS2CShowDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.1f);
	// -S2CFreezeAt=<scene seconds>: from then on the director drives nothing (lights, beams, haze, crowd and
	// screens hold still), so frame-to-frame change in a capture is the renderer's own (temporal noise checks)
	static const double FreezeAt = [] { double T = -1.0; FParse::Value(FCommandLine::Get(), TEXT("S2CFreezeAt="), T); return T; }();
	if (FreezeAt >= 0.0 && SceneTime >= FreezeAt) return;
	SceneTime += Dt;
	if (!AutoPlayPath.IsEmpty() && SceneTime > 1.0)
	{
		const FString Path = AutoPlayPath;
		AutoPlayPath.Reset();
		const bool bCalled = CallAudio(TEXT("LoadAndPlay"), [&Path](UFunction* Fn, uint8* Mem)
		{
			for (TFieldIterator<FProperty> It(Fn); It; ++It)
				if (FStrProperty* S = CastField<FStrProperty>(*It)) if (!It->HasAnyPropertyFlags(CPF_ReturnParm)) *S->ContainerPtrToValuePtr<FString>(Mem) = Path;
		}, [](UFunction*, uint8*) {});
		UE_LOG(LogSong2Concert, Log, TEXT("ShowDirector: -S2CPlay %s (%s)"), *Path, bCalled ? TEXT("sent") : TEXT("no audio player"));
		if (bCalled) PendingLoad = Path;
	}
	// -S2CTravelAt=<song seconds>:<Map>: change the map mid-song the venue picker's way (pause, open, resume) - tests
	{
		static FString TravelArg = [] { FString A; FParse::Value(FCommandLine::Get(), TEXT("S2CTravelAt="), A); return A; }();
		FString At, Map;
		if (!TravelArg.IsEmpty() && TravelArg.Split(TEXT(":"), &At, &Map) && Map != S2C::FVenueCatalog::Current().Map && Playback.bPlaying
			&& Playback.SongTimeSeconds >= FCString::Atod(*At))
		{
			TravelArg.Reset();
			UE_LOG(LogSong2Concert, Log, TEXT("ShowDirector: -S2CTravelAt %s at %.2f s"), *Map, Playback.SongTimeSeconds);
			if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
				UGameplayStatics::OpenLevel(PC, FName(*(TEXT("/Game/Maps/") + Map)), true, TEXT("S2CSeat=FOH"));   // the song plays on, as the picker's
			return;
		}
	}
	HandleKeys();
	// a load the library asked for (a track picked, the next one in the queue)
	if (const US2CLibrarySubsystem* Library = GetGameInstance() ? GetGameInstance()->GetSubsystem<US2CLibrarySubsystem>() : nullptr)
	{
		if (Library->GetLoadSerial() != SeenLoadSerial)
		{
			SeenLoadSerial = Library->GetLoadSerial();
			// a song readied while the last one played starts inside the library's call (OnSongLoaded already came):
			// it is not loading, or the spinners would wait for a load that has finished
			const FString Path = Library->GetPlayingPath();
			const US2CAudioSubsystem* Audio = Cast<US2CAudioSubsystem>(AudioSubsystem());
			const bool bLoaded = Audio && FPaths::ConvertRelativePathToFull(Audio->GetPlaybackState().FilePath)
				.Equals(FPaths::ConvertRelativePathToFull(Path), ESearchCase::IgnoreCase);
			if (!bLoaded) PendingLoad = Path;
		}
	}
	// walking and looking (walk.js): not while a picker is open
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		AActor* Camera = PC->GetViewTarget();
		if (!Walk.SeatNear)
		{
			Walk.SeatNear = [this](const FVector& Feet) { return FindSeatNear(Feet); };
			Walk.OnSeatChange = [this](int32 Seat, bool bSitting) { HandleWalkSeat(Seat, bSitting); };
			Walk.OnHome = [this] { if (HomeBlock == TEXT("FOH")) MoveToFoh(); else MoveToSeat(HomeBlock, HomeRow, HomeNum); };
		}
		if (Camera && !bStartPlaced)
		{
			bStartPlaced = true;
			PlaceStart();
		}
		if (Camera && !bWalkHome)
		{
			Walk.Home(Camera->GetActorLocation(), Camera->GetActorLocation() + Camera->GetActorForwardVector() * 1000.0, 120.f);
			bWalkHome = true;
		}
		Walk.Update(Dt, GetWorld(), PC, Camera, !Hud || S2C::OpenHudPanel(Hud) == S2C::EHudPanel::None);
		// the FOH desk's fan-light map (foh-screens.js), drawn while the camera is near the desk
		if (!bFanMapTried && SceneTime > .5) { bFanMapTried = true; FanMap.Init(this); }
		if (!bProbed && SceneTime > 1.0) { bProbed = true; ProbeGround(); }
		if (Camera) FanMap.Update(SceneTime, Camera->GetActorLocation());
		// and its other three monitors (foh-screens.js): the show, the room, the cues
		if (!bFohTried && SceneTime > .5)
		{
			bFohTried = true;
			if (FohScreens.Init(this)) UpdateScreens(Playback.FilePath);   // (the sleeve, once the monitors exist)
		}
		if (Camera)
		{
			S2C::FFohState St;
			St.bPlaying = Playback.bPlaying;
			St.Title = CurrentTitle;
			St.Artist = CurrentArtist;
			if (const US2CLibrarySubsystem* Lib = GetGameInstance() ? GetGameInstance()->GetSubsystem<US2CLibrarySubsystem>() : nullptr)
				if (Lib->GetQueue().Num() > 1) St.NextSong = Lib->GetQueue()[1].Title;
			St.Peaks = &MapPeaks;
			St.Position = Playback.SongTimeSeconds;
			St.Duration = Playback.DurationSeconds;
			St.bManual = ManualPart >= 0;
			St.Part = St.bManual ? ManualPart : Playback.bPlaying ? int32(Part) : -1;
			St.NextPart = NextPart;
			St.ToNext = ToNext;
			St.Beat = Music.Phase;
			St.HitT = Playback.bPlaying ? SceneTime - HitAt : 1e9;
			for (const S2C::FVenueInfo& V : S2C::FVenueCatalog::Get().Venues) if (V.Id == S2C::FVenueCatalog::Current().VenueId) St.Venue = &V;
			St.Pcm = &AnalysisPcm;
			St.PcmRate = AnalysisRate;
			FohScreens.Update(SceneTime, Camera->GetActorLocation(), St);
		}
	}
	ReadPlayback(Dt);
	// a frame computed now is on screen about two frames later (game -> render -> GPU -> present)
	SmoothedDt += (FMath::Clamp(DeltaSeconds, .002f, .1f) - SmoothedDt) * .1f;
	DisplayLead = bLeadForDisplay && Playback.bPlaying ? FMath::Clamp(2.0 * SmoothedDt, .008, .05) : 0.0;
	AnalyseIfNeeded();
	SampleMusic(Dt);
	if (SyncProbe) SyncProbe->Frame(Music.SongTime, DisplayLead, Playback.bPlaying);
	// stage.js: house += (target - house) * min(1, 1.4 dt), target 0 while playing
	const float Target = Playback.bPlaying ? 0.f : 1.f;
	House += (Target - House) * FMath::Min(1.f, 1.4f * Dt);
	UpdateFanLights(Dt);
	for (int32 K = 0; K < 4 && TargetPalette.Num() >= 4; ++K) Palette[K] = FMath::Lerp(Palette[K], TargetPalette[K], FMath::Min(1.f, 2.2f * Dt));
	// -S2CHitAt=<song seconds>[,...]: trigger manual HIT at those song times (testing/captures)
	{
		static TArray<double> HitAtList = []
		{
			TArray<double> T;
			FString S;
			if (FParse::Value(FCommandLine::Get(), TEXT("S2CHitAt="), S, false))
			{
				TArray<FString> Parts;
				S.ParseIntoArray(Parts, TEXT(","));
				for (const FString& P : Parts) T.Add(FCString::Atod(*P));
				T.Sort();
			}
			return T;
		}();
		if (HitAtList.Num() && Playback.bPlaying && Music.SongTime >= HitAtList[0])
		{
			Hit();
			while (HitAtList.Num() && HitAtList[0] <= Music.SongTime) HitAtList.RemoveAt(0);
		}
	}
	ApplyParameters();
	DriveBeams(Dt);
	ApplyCrowdParameters();
	DriveLights();
	DriveTheaterRig(Dt);
	CapturePreview();
	// -S2CShotAt=<song seconds>[,...] with -S2CShotDir=<dir>: a screenshot of the game view at those song times
	// (named by the song time and the part), to review the show against the web; -S2CShotUi keeps the app's bars in it
	{
		static FString ShotDir;
		static TArray<double> ShotAt = []
		{
			TArray<double> T;
			FString S;
			FParse::Value(FCommandLine::Get(), TEXT("S2CShotDir="), ShotDir);
			if (FParse::Value(FCommandLine::Get(), TEXT("S2CShotAt="), S, false))
			{
				TArray<FString> Parts;
				S.ParseIntoArray(Parts, TEXT(","));
				for (const FString& P : Parts) T.Add(FCString::Atod(*P));
				T.Sort();
			}
			return T;
		}();
		if (ShotAt.Num() && !ShotDir.IsEmpty() && Playback.bPlaying && Music.SongTime >= ShotAt[0])
		{
			static const TCHAR* PartNames[] = { TEXT("intro"), TEXT("verse"), TEXT("pre"), TEXT("chorus"), TEXT("post"), TEXT("break"),
				TEXT("bridge"), TEXT("dance"), TEXT("solo"), TEXT("outro"), TEXT("interlude") };
			const FString File = ShotDir / FString::Printf(TEXT("ue-%06.2f-%s.png"), Music.SongTime, PartNames[int32(Part)]);
			static const bool bUi = FParse::Param(FCommandLine::Get(), TEXT("S2CShotUi"));
			FScreenshotRequest::RequestScreenshot(File, bUi, false);
			while (ShotAt.Num() && ShotAt[0] <= Music.SongTime) ShotAt.RemoveAt(0);
		}
	}
	// -S2CProfileAt=<song seconds>[,<seconds>...]: a GPU profile (ProfileGPU, into the log) at those song times
	{
		static TArray<double> ProfileAt = []
		{
			TArray<double> T;
			FString S;
			if (FParse::Value(FCommandLine::Get(), TEXT("S2CProfileAt="), S, false))
			{
				TArray<FString> Parts;
				S.ParseIntoArray(Parts, TEXT(","));
				for (const FString& P : Parts) T.Add(FCString::Atod(*P));
			}
			return T;
		}();
		if (ProfileAt.Num() && Playback.bPlaying && Music.SongTime >= ProfileAt[0])
		{
			UE_LOG(LogSong2Concert, Log, TEXT("ShowDirector: ProfileGPU at song %.2f s (section %d)"), Music.SongTime, int32(Music.Section));
			ProfileAt.RemoveAt(0);
			GEngine->Exec(GetWorld(), TEXT("ProfileGPU"));
		}
	}

	if (SceneTime >= NextShowLog)
	{
		NextShowLog = SceneTime + 5.0;
		UE_LOG(LogSong2Concert, Log, TEXT("ShowDirector t=%.1f song=%.2f playing=%d house=%.3f section=%d phase=%.2f kick=%.2f energy=%.2f map=%d"),
			SceneTime, Music.SongTime, Playback.bPlaying, House, int32(Music.Section), Music.Phase, Music.Kick, Music.Energy, Music.bFromSongMap);
	}
}

// ---------------------------------------------------------------------------------------------- playback

void AS2CShowDirector::ReadPlayback(float Dt)
{
	if (PreviewSongTime >= 0.0)
	{
		Playback.bPlaying = true;
		if (!CaptureDirectory.IsEmpty())
		{
			const int32 Index = FMath::Min(CaptureCue, int32(UE_ARRAY_COUNT(PreviewCaptureCues)) - 1);
			Playback.SongTimeSeconds = PreviewCaptureCues[Index].Start
				+ FMath::Min(PreviewCaptureTime, SceneTime - CaptureCueStartedAt);
		}
		else
		{
			Playback.SongTimeSeconds = PreviewSongTime + SceneTime;
		}
		return;
	}
	const bool bOk = CallAudio(TEXT("GetPlaybackState"), [](UFunction*, uint8*) {}, [this](UFunction* Fn, uint8* Mem)
	{
		const FStructProperty* Ret = CastField<FStructProperty>(Fn->GetReturnProperty());
		if (Ret && Ret->Struct == FS2CPlaybackState::StaticStruct()) Playback = *Ret->ContainerPtrToValuePtr<FS2CPlaybackState>(Mem);
	});
	if (!bOk) Playback = FS2CPlaybackState();
}

void AS2CShowDirector::HandleKeys()
{
	APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC) return;
	if (PC->WasInputKeyJustPressed(EKeys::L)) bFanPhones = !bFanPhones;
	// O: the music library (the song picker); V: the venue picker; Space: play / pause; N: next track
	if (PC->WasInputKeyJustPressed(EKeys::O) && Hud) S2C::ToggleHudPanel(Hud, S2C::EHudPanel::Library);
	if (PC->WasInputKeyJustPressed(EKeys::V) && Hud) S2C::ToggleHudPanel(Hud, S2C::EHudPanel::Venue);
	if (PC->WasInputKeyJustPressed(EKeys::Escape) && Hud && S2C::OpenHudPanel(Hud) != S2C::EHudPanel::None) S2C::ToggleHudPanel(Hud, S2C::OpenHudPanel(Hud));
	if (IsPlaying() && (!Hud || S2C::OpenHudPanel(Hud) == S2C::EHudPanel::None))
	{
		const FKey Keys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six,
			EKeys::Seven, EKeys::Eight, EKeys::Nine, EKeys::Zero, EKeys::Hyphen };
		const int32 DeskOrder[] = { 0, 1, 2, 3, 4, 10, 5, 6, 7, 8, 9 };
		for (int32 I = 0; I < UE_ARRAY_COUNT(Keys); ++I)
			if (PC->WasInputKeyJustPressed(Keys[I])) CallPart(DeskOrder[I]);
		if (PC->WasInputKeyJustPressed(EKeys::Tilde)) CallPart(-1);
		// =: the chorus's first moment, as LightPanel.jsx's Hit (the user's key; the web uses +)
		if (PC->WasInputKeyJustPressed(EKeys::Equals)) Hit();
	}

	US2CLibrarySubsystem* Library = GetGameInstance() ? GetGameInstance()->GetSubsystem<US2CLibrarySubsystem>() : nullptr;
	if (PC->WasInputKeyJustPressed(EKeys::SpaceBar) && Library) Library->PlayPause();
	if (PC->WasInputKeyJustPressed(EKeys::N) && Library) Library->Next();
	const double Step = PC->WasInputKeyJustPressed(EKeys::Right) ? 5.0 : PC->WasInputKeyJustPressed(EKeys::Left) ? -5.0 : 0.0;
	if (Step != 0.0)
	{
		const double To = FMath::Max(0.0, Playback.SongTimeSeconds + Step);
		CallAudio(TEXT("Seek"), [To](UFunction* Fn, uint8* Mem)
		{
			for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
				if (FNumericProperty* N = CastField<FNumericProperty>(*It)) if (N->IsFloatingPoint() && !It->HasAnyPropertyFlags(CPF_ReturnParm)) N->SetFloatingPointPropertyValue(N->ContainerPtrToValuePtr<void>(Mem), To);
		}, [](UFunction*, uint8*) {});
	}
}

void AS2CShowDirector::AnalyseIfNeeded()
{
	if (Playback.FilePath.IsEmpty() || Playback.FilePath == AnalysedPath) return;
	static double NextTry = 0.0;
	if (SceneTime < NextTry) return;
	NextTry = SceneTime + 1.0;

	TArray<float> Mono;
	int32 Rate = 0;
	bool bReady = false;
	CallAudio(TEXT("GetAnalysisPcm"), [](UFunction*, uint8*) {}, [&](UFunction* Fn, uint8* Mem)
	{
		for (TFieldIterator<FProperty> It(Fn); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_ReturnParm)) { if (const FBoolProperty* B = CastField<FBoolProperty>(*It)) bReady = B->GetPropertyValue_InContainer(Mem); continue; }
			if (const FArrayProperty* A = CastField<FArrayProperty>(*It)) Mono = *A->ContainerPtrToValuePtr<TArray<float>>(Mem);
			else { double V; if (ReadNumber(*It, Mem, V)) Rate = int32(V); }
		}
	});
	if (!bReady || Mono.Num() == 0 || Rate <= 0) return;
	AnalysedPath = Playback.FilePath;
	bHaveMap = false;
	AnalysisPcm = Mono;
	AnalysisRate = Rate;

	// songmap.js analyzeSong, ported in Analysis/ (matches the web on six reference vectors); run off the game
	// thread as the web runs it in a worker, then installed on the game thread
	const FString Path = AnalysedPath;
	TWeakObjectPtr<AS2CShowDirector> Self(this);
	Async(EAsyncExecution::ThreadPool, [Self, Path, Mono = MoveTemp(Mono), Rate]()
	{
		const double T0 = FPlatformTime::Seconds();
		TSharedRef<FS2CSongMap> Map = MakeShared<FS2CSongMap>();
		US2CSongMapLibrary::AnalyzeSong(Mono, Rate, *Map);
		const double Took = FPlatformTime::Seconds() - T0;
		AsyncTask(ENamedThreads::GameThread, [Self, Path, Map, Took]()
		{
			if (Self.IsValid() && Self->AnalysedPath == Path) Self->InstallSongMap(*Map, Took);
		});
	});
}

void AS2CShowDirector::InstallSongMap(const FS2CSongMap& Map, double Seconds)
{
	auto ToD = [](const TArray<float>& A) { TArray<double> O; O.Reserve(A.Num()); for (float V : A) O.Add(V); return O; };
	MapBeats = ToD(Map.Beats);
	MapDownbeats = ToD(Map.Downbeats);
	MapKicks = ToD(Map.Kicks);
	MapEnergy = Map.Energy;
	MapBpm = Map.Bpm;
	MapPeaks = Map.Peaks;
	MapSections.Reset();
	for (const FS2CSongSection& S : Map.Sections)
	{
		FSection O;
		O.Start = S.Start;
		O.End = S.End;
		O.Light = SectionFromName(!S.Light.IsEmpty() ? S.Light : S.Role);
		O.Part = PartFromName(!S.Role.IsEmpty() ? S.Role : S.Kind);
		O.bFinal = S.bFinal;
		MapSections.Add(O);
	}
	bHaveMap = MapBeats.Num() >= 16;
	LastKickIndex = -1;
	UE_LOG(LogSong2Concert, Log, TEXT("ShowDirector: song map %s: bpm %.2f, %d beats, %d downbeats, %d kicks, %d sections (%.2fs)"),
		bHaveMap ? TEXT("ready") : TEXT("too short, fallback"), MapBpm, MapBeats.Num(), MapDownbeats.Num(), MapKicks.Num(), MapSections.Num(), Seconds);
}

void AS2CShowDirector::SampleMusic(float Dt)
{
	const double T = Playback.SongTimeSeconds + DisplayLead;
	const bool bSeek = Playback.SeekEpoch != LastSeekEpoch;
	LastSeekEpoch = Playback.SeekEpoch;
	Music.SongTime = T;
	PartBar = -1;
	ToNext = -1;
	NextPart = -1;
	bNextChorus = bFinalChorus = false;
	float EnergyTarget = 0.3f;
	Music.Kick *= FMath::Exp(-6.f * Dt);

	if (bHaveMap && Playback.bPlaying)
	{
		Music.bFromSongMap = true;
		Music.Bpm = MapBpm > 0 ? MapBpm : 120.0;
		const int32 N = MapBeats.Num();
		const int32 Bi = Algo::UpperBound(MapBeats, T) - 1;
		if (Bi < 0) Music.Phase = (T - MapBeats[0]) * Music.Bpm / 60.0;
		else if (Bi + 1 < N) Music.Phase = Bi + (T - MapBeats[Bi]) / FMath::Max(1e-3, MapBeats[Bi + 1] - MapBeats[Bi]);
		else Music.Phase = (N - 1) + FMath::Min(1.0, (T - MapBeats[N - 1]) * Music.Bpm / 60.0);
		Music.Bar = FMath::Max(0, int32(Algo::UpperBound(MapDownbeats, T)) - 1);
		// beat.js: a kick only when the index moved on by one and it was less than 0.12 s ago
		const int32 Ki = Algo::UpperBound(MapKicks, T) - 1;
		if (!bSeek && Ki == LastKickIndex + 1 && Ki >= 0 && T - MapKicks[Ki] < 0.12) Music.Kick = 1.f;
		LastKickIndex = Ki;
		if (MapEnergy.IsValidIndex(Bi)) EnergyTarget = 0.25f + 0.75f * MapEnergy[Bi];
		const FSection* Sec = MapSections.FindByPredicate([T](const FSection& S) { return S.End > T; });
		if (!Sec && MapSections.Num()) Sec = &MapSections.Last();
		if (Sec)
		{
			Music.Section = Sec->Light;
			Music.SectionStart = Sec->Start;
			Part = Sec->Part;
			bFinalChorus = Sec->bFinal;
			PartBar = FMath::Max(0, Music.Bar - int32(Algo::UpperBound(MapDownbeats, Sec->Start + .05)) + 1);
			const int32 Next = int32(Sec - MapSections.GetData()) + 1;
			if (MapSections.IsValidIndex(Next))
			{
				ToNext = MapSections[Next].Start - T;
				NextPart = int32(MapSections[Next].Part);
				bNextChorus = MapSections[Next].Light == ES2CLightSection::Chorus;
			}
			Music.SectionProgress = FMath::Clamp((T - Sec->Start) / FMath::Max(0.1, Sec->End - Sec->Start), 0.0, 1.0);
		}
	}
	else
	{
		// no map (or paused): the web's fallback, a 120 BPM count and the 24-bar cycle verse 8, pre 4, chorus 8, break 4
		Music.bFromSongMap = false;
		Music.Bpm = 120.0;
		const double NewPhase = Playback.bPlaying ? T * 2.0 : Music.Phase + Dt * 2.0;
		if (Playback.bPlaying && FMath::FloorToInt(NewPhase) != FMath::FloorToInt(Music.Phase)) Music.Kick = 1.f;
		Music.Phase = NewPhase;
		Music.Bar = FMath::FloorToInt(Music.Phase / 4.0);
		const int32 InCycle = ((Music.Bar % 24) + 24) % 24;
		Music.Section = InCycle < 8 ? ES2CLightSection::Verse : InCycle < 12 ? ES2CLightSection::Pre : InCycle < 20 ? ES2CLightSection::Chorus : ES2CLightSection::Break;
		const int32 Start = InCycle < 8 ? 0 : InCycle < 12 ? 8 : InCycle < 20 ? 12 : 20, Len = InCycle < 8 ? 8 : InCycle < 12 ? 4 : InCycle < 20 ? 8 : 4;
		const double CycleStart = (Music.Bar - InCycle + Start) * 2.0;
		Music.SectionStart = CycleStart;
		Part = InCycle < 8 ? EPart::Verse : InCycle < 12 ? EPart::Pre : InCycle < 20 ? EPart::Chorus : EPart::Break;
		Music.SectionProgress = FMath::Clamp((Music.Phase / 4.0 - (Music.Bar - InCycle + Start)) / Len, 0.0, 1.0);
		EnergyTarget = !Playback.bPlaying ? 0.3f : Music.Section == ES2CLightSection::Chorus ? 0.95f : Music.Section == ES2CLightSection::Pre ? 0.7f
			: Music.Section == ES2CLightSection::Verse ? 0.5f : 0.3f;
	}
	Music.Energy += (EnergyTarget - Music.Energy) * FMath::Min(1.f, 2.5f * Dt);

	// a part called from the desk (stage.js manual): held from when it was called, sixteen seconds to build
	// through, its bars counted from there; the broad state is the part's BASE
	if (ManualPart >= 0 && Playback.bPlaying)
	{
		static const ES2CLightSection Base[] = { ES2CLightSection::Break, ES2CLightSection::Verse, ES2CLightSection::Pre, ES2CLightSection::Chorus,
			ES2CLightSection::Chorus, ES2CLightSection::Break, ES2CLightSection::Chorus, ES2CLightSection::Chorus, ES2CLightSection::Chorus,
			ES2CLightSection::Break, ES2CLightSection::Verse };
		Part = EPart(ManualPart);
		Music.Section = Base[ManualPart];
		Music.SectionStart = ManualAt;
		Music.SectionProgress = FMath::Clamp((T - ManualAt) / 16.0, 0.0, 1.0);
		PartBar = FMath::Max(0, FMath::FloorToInt((Music.Phase - ManualBeat) / 4.0));
		ToNext = -1;
		NextPart = -1;
		bNextChorus = bFinalChorus = false;
	}
}

void AS2CShowDirector::CallPart(int32 PartIndex)
{
	ManualPart = FMath::Clamp(PartIndex, -1, 10);
	ManualAt = Music.SongTime;
	ManualBeat = Music.Phase;
}

void AS2CShowDirector::SetEffects(bool bOn)
{
	bEffects = bOn;
	for (FBeamSet& Set : Beams) if (Set.Ism) Set.Ism->SetVisibility(bOn);
	if (TheaterBeams) TheaterBeams->SetVisibility(bOn);
	for (FFlashBank& Bank : Flashes) if (Bank.Beam) Bank.Beam->SetVisibility(bOn);
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		TArray<UInstancedStaticMeshComponent*> Isms;
		It->GetComponents(Isms);
		for (UInstancedStaticMeshComponent* Ism : Isms)
		{
			const UStaticMesh* Mesh = Ism->GetStaticMesh();
			if (Mesh && Mesh->GetName().StartsWith(TEXT("P_h"))) Ism->SetVisibility(bOn);
		}
	}
	if (GEngine) GEngine->Exec(GetWorld(), bOn ? TEXT("r.BloomQuality 5") : TEXT("r.BloomQuality 0"));
}

// ---------------------------------------------------------------------------------------------- outputs

float AS2CShowDirector::BeamHaze() const
{
	const float Show = 1.f - House;
	return 0.10f + 0.90f * Show;  // stage.js house haze multiplier
}

void AS2CShowDirector::UpdateFanLights(float Dt)
{
	// stage.js:415-446. New scene on a section change, at the section's
	// four/eight-bar boundaries, or after twenty seconds without a new scene.
	const bool bQuick = Part == EPart::Chorus || Part == EPart::Post || Part == EPart::Bridge
		|| Part == EPart::Dance || Part == EPart::Solo;
	const int32 Slot = FMath::FloorToInt(double(PartBar >= 0 ? PartBar : Music.Bar) / (bQuick ? 4 : 8));
	const double Progress = Music.bFromSongMap ? Music.SectionProgress
		: FMath::Clamp((Music.SongTime - Music.SectionStart) / 16.0, 0.0, 1.0);
	if (FanPart != Part || FanSlot != Slot || FanCueAge > 20.0)
	{
		PreviousFanProgress = FanPart != Part ? FanProgress : -1.0;
		PreviousFanPart = FanPart;
		FanPart = Part;
		FanSlot = Slot;
		++FanScene;
		FanCueAge = 0.0;
	}
	FanProgress = Progress;
	FanCueAge += Dt;
	const int32 Beat = FMath::FloorToInt(Music.Phase);
	if (Beat != FanBeat)
	{
		FanBeat = Beat;
		if (Part == EPart::Pre && (Progress >= .5 || Beat % 2 == 0))
		{
			++FanStep;
			FanStepAt = Music.Phase;
			FanStepLength = Progress >= .5 ? 1.0 : 2.0;
		}
	}
}

void AS2CShowDirector::ApplyParameters()
{
	if (!ShowParameters) return;
	const float Show = 1.f - House;
	auto S = [this](const TCHAR* N, float V) { UKismetMaterialLibrary::SetScalarParameterValue(this, ShowParameters, FName(N), V); };
	auto V = [this](const TCHAR* N, const FLinearColor& C) { UKismetMaterialLibrary::SetVectorParameterValue(this, ShowParameters, FName(N), C); };
	S(TEXT("House"), House);
	S(TEXT("Show"), Show);
	S(TEXT("BeamHaze"), BeamHaze());
	S(TEXT("Time"), float(FMath::Fmod(SceneTime, 3600.0)));
	S(TEXT("Phase"), float(FMath::Fmod(Music.Phase, 4096.0)));
	S(TEXT("Kick"), Music.Kick * Show);
	S(TEXT("Energy"), Music.Energy * (1.f - 0.8f * House));
	S(TEXT("Section"), float(uint8(Music.Section)));
	S(TEXT("RoofSky"), 0.06f + 0.94f * House);                             // dome.js uSky
	S(TEXT("ScreenGlow"), FMath::Clamp(0.6f * Music.Kick + 0.3f * Music.Energy, 0.f, 1.f) * Show);
	const float Blend = FMath::SmoothStep(0.f, 2.f, float(FanCueAge));
	const float PreviousProgress = float(PreviousFanProgress >= 0.0 ? PreviousFanProgress : FanProgress);
	const float StepTime = float(FMath::Clamp((Music.Phase - FanStepAt) / FanStepLength, 0.0, 1.0));
	const float Roll = float(BridgeRoll(Part, ToNext, Music.Bpm, PartBar >= 0 ? PartBar : Music.Bar, Music.Phase));
	V(TEXT("FanCue"), FLinearColor(float(FanPart), float(PreviousFanPart), float(FanScene), Blend));
	V(TEXT("FanMotion"), FLinearColor(float(Music.Phase), float(FMath::Max(0, FanBeat)), float(FanProgress), PreviousProgress));
	V(TEXT("FanChase"), FLinearColor(float(FanStep), StepTime, Roll, bFanPhones ? 1.f : 0.f));
	V(TEXT("FanSong"), FLinearColor(Music.Kick * Show, Music.Energy * (1.f - 0.8f * House), float(Look.Sticks), 0.f));
	V(TEXT("PalA"), Palette[0]); V(TEXT("PalB"), Palette[1]); V(TEXT("PalC"), Palette[2]); V(TEXT("PalD"), Palette[3]);
}

void AS2CShowDirector::ApplyCrowdParameters()
{
	if (!ShowParameters) return;
	const float Show = 1.f - House;
	const S2C::FRoom& Room = S2C::FVenueCatalog::Current();
	FLinearColor RimColor = FLinearColor::Black;
	FLinearColor Wash = FLinearColor::Black;
	FLinearColor Amb = FLinearColor::Black;
	FLinearColor StagePos = FLinearColor(0.f, StageZ * 100.f, 1300.f, 1.f);

	if (Room.VenueId == TEXT("club"))
	{
		const int32 BeatMod = ((FMath::FloorToInt(Music.Phase) % 4) + 4) % 4;
		const float ClubHit = (Music.Section == ES2CLightSection::Chorus && Music.Kick > 0.7f && BeatMod == 0) ? Music.Kick : 0.f;
		RimColor = FMath::Lerp(Palette[0], FLinearColor::White, 0.25f) * ((0.10f + 0.12f * Music.Kick + ClubHit * 0.5f) * Show + 0.01f);
		Wash = Palette[1] * (0.015f * Show + 0.08f * House);
		Amb = FLinearColor(0.004f, 0.004f, 0.005f, 1.f) * (1.f + House * 5.f);
		StagePos = FLinearColor(0.f, 100.f, 220.f, 1.f);
	}
	else if (Room.VenueId == TEXT("theater"))
	{
		const float Live = (Room.Mode == TEXT("op")) ? Show : 0.f;
		const float E = FMath::Clamp(Music.Energy, 0.f, 1.f);
		const FLinearColor Tung = S2C::Kelvin(3200.f);
		RimColor = FMath::Lerp(Tung, Palette[0], 0.35f) * (0.02f * Show + 0.01f + 0.04f * E * Live);
		Wash = FMath::Lerp(Tung, Palette[1], 0.6f * Live) * (0.02f * Show + 0.04f * E * Live);
		Amb = FLinearColor(0.008f, 0.006f, 0.005f, 1.f) * (1.f + House * 6.f);
		StagePos = FLinearColor(0.f, 0.f, 500.f, 1.f);
	}
	else
	{
		const bool bRound = Room.Mode == TEXT("360");
		const float MaxA = FMath::Max3(Palette[0].R, Palette[0].G, Palette[0].B);
		const FLinearColor RingA = MaxA > 1e-4f ? (Palette[0] / MaxA) : FLinearColor::White;
		RimColor = RingA * ((0.15f + 0.24f * Music.Kick) * Show);
		Wash = Palette[1] * (0.019f * Show + 0.24f * House)
			+ S2C::Kelvin(2900.f) * (BlinderAvg * 0.45f)
			+ S2C::Kelvin(7500.f) * (StrobeAvg * 0.22f);
		Amb = FLinearColor(0.005f, 0.005f, 0.009f, 1.f) * (1.f + House * 10.f);
		StagePos = FLinearColor(0.f, StageZ * 100.f, bRound ? 1000.f : 1300.f, 1.f);
	}

	RimColor.A = 1.f;
	Wash.A = 1.f;
	Amb.A = 1.f;
	StagePos.A = 1.f;
	// the silhouettes' edge light from the stage, under the web's 1: the user found it far stronger than a real crowd
	// catches it (2026-12-08)
	UKismetMaterialLibrary::SetScalarParameterValue(this, ShowParameters, FName(TEXT("CrowdRim")), 0.25f);
	UKismetMaterialLibrary::SetVectorParameterValue(this, ShowParameters, FName(TEXT("CrowdRimColor")), RimColor);
	UKismetMaterialLibrary::SetVectorParameterValue(this, ShowParameters, FName(TEXT("CrowdWash")), Wash);
	UKismetMaterialLibrary::SetVectorParameterValue(this, ShowParameters, FName(TEXT("CrowdAmb")), Amb);
	UKismetMaterialLibrary::SetVectorParameterValue(this, ShowParameters, FName(TEXT("CrowdStage")), StagePos);
}

void AS2CShowDirector::DriveBeams(float Dt)
{
	S2C::WebRig::FFrame Frame;
	Frame.Part = Part;
	Frame.Beat = FMath::Max(0, FMath::FloorToInt(Music.Phase));
	Frame.Phase = Music.Phase;
	Frame.Bar = Music.Bar;
	Frame.PartBar = PartBar;
	Frame.Bpm = Music.Bpm;
	Frame.PartSeconds = FMath::Max(0.0, Music.SongTime - Music.SectionStart);
	Frame.Progress = Music.SectionProgress;
	Frame.ToNext = ToNext;
	Frame.bNextChorus = bNextChorus;
	Frame.bFinal = bFinalChorus;
	Frame.bMapped = Music.bFromSongMap && ManualPart < 0;
	Frame.HitT = SceneTime - HitAt;
	Frame.Kick = Music.Kick;
	Frame.Energy = Music.Energy;
	Frame.Show = 1.f - House;
	Frame.Palette = MakeArrayView(Palette);
	Frame.Look = Look;

	for (FBeamSet& Set : Beams)
	{
		if (!Set.Ism) continue;
		for (int32 I = 0; I < Set.Fixtures.Num(); ++I)
		{
			FPose& P = Set.Fixtures[I];
			const FFixture& S = P.Fixture;
			if (S.Kind == EFixture::Stand)
			{
				// dome-stand-lights.js:25-32. This bank uses scene time and the coarse section.
				const double Angle = FMath::Atan2(S.Mount.X, S.Mount.Y - 8100.0);
				const bool bChorus = Music.Section == ES2CLightSection::Chorus;
				const FVector Target = bChorus
					? WebToUE(FMath::Sin(SceneTime * .8 + I) * 22, 26, StageZ + FMath::Cos(SceneTime * .8 + I) * 3)
					: WebToUE(FMath::Sin(Angle) * 30, 56, 81 + FMath::Cos(Angle) * 30);
				Set.Dir[I] = FMath::Lerp(Set.Dir[I], (Target - S.Mount).GetSafeNormal(), FMath::Min(1.f, Dt * 2)).GetSafeNormal();
				P.Mover.Colour = Palette[I % 2 ? 0 : 2];
				P.Mover.Level = (bChorus ? .9f + .4f * Music.Kick : Music.Section == ES2CLightSection::Pre ? .5f : .18f) * Frame.Show;
			}
			else
			{
				Set.Dir[I] = P.SectorCue.IsSet()
					? StepMover(P.SectorCue.GetValue(), P.Mover, Frame, Dt).RotateAngleAxis(P.SectorYaw, FVector::UpVector)
					: StepMover(S, P.Mover, Frame, Dt);
			}

			const FVector Dir = Set.Dir[I];
			const FVector Initial = S.HomeAim;
			const double Pan = FMath::Atan2(Dir.Y, Dir.X) - FMath::Atan2(Initial.Y, Initial.X);
			P.PanDelta = FQuat(FVector::UpVector, Pan);
			P.HeadDelta = FQuat::FindBetweenNormals(P.PanDelta.RotateVector(Initial), Dir) * P.PanDelta;
			P.PosedHead = S.Mount + P.PanDelta.RotateVector(P.HeadPivot - S.Mount);
			Set.Origin[I] = P.PosedHead + P.HeadDelta.RotateVector(P.RestLens - P.HeadPivot);

			const float Level = P.Mover.Level * BeamGain * (S.BeamGain / .58f);
			FVector Size = Set.Scale[I];
			// Keep the web's optical angle. Limit the drawn proxy to a conservative
			// room envelope; finer occlusion against the scene is per pixel.
			const FVector OriginM = Set.Origin[I] / 100.0;
			const FVector& Min = BeamRoomBounds.Min;
			const FVector& Max = BeamRoomBounds.Max;
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				if (FMath::Abs(Dir[Axis]) > .001)
				{
					Size.X = FMath::Min(Size.X, FMath::Max(1.0, ((Dir[Axis] < 0 ? Min : Max)[Axis] - OriginM[Axis]) / Dir[Axis]));
				}
			}
			const double Fraction = Size.X / Set.Scale[I].X;
			Size.Y = Size.Z = FMath::Lerp(Set.Aperture * 1.12, Size.Y, Fraction);
			if (Level < .002f) Size = FVector(.001);
			Set.DrawTransforms[I] = FTransform(FRotationMatrix::MakeFromX(Dir).ToQuat(), Set.Origin[I], Size);

			const FLinearColor C = P.Mover.Colour;
			const float Data[] = {C.R, C.G, C.B, Level};
			Set.Ism->SetCustomData(I, MakeArrayView(Data), false);
		}
		Set.Ism->BatchUpdateInstancesTransforms(0, Set.DrawTransforms, true, false, true);
		Set.Ism->MarkRenderInstancesDirty();
		DriveFixtureParts(Set);
	}
	DriveFlashes(Frame, Dt);
}

void AS2CShowDirector::DriveFlashes(const S2C::WebRig::FFrame& Frame, float Dt)
{
	// show.js runBlinders / runStrobes, flashUnits: a lamp's level holds the larger of what it is driven to and
	// its own decay; the face glows with it (toneMapped: false in the web), its wide beam and its light follow
	static const FLinearColor Warm = S2C::Kelvin(2900.f), Cold = S2C::Kelvin(7500.f);
	const float Show = Frame.Show;
	float BlinderSum = 0.f, StrobeSum = 0.f;
	int32 BlinderCount = 0, StrobeCount = 0;
	for (FFlashBank& Bank : Flashes)
	{
		const float Fade = FMath::Exp(-Dt * (Bank.bBlinder ? 5.f : 30.f));
		const bool bTint = !Bank.bBlinder && Look.Hit == 1 && Frame.Part == EPart::Chorus && Frame.PartSeconds >= .6;
		const FLinearColor Colour = Bank.bBlinder ? Warm : bTint ? Palette[0] : Cold;
		for (int32 I = 0; I < Bank.Level.Num(); ++I)
		{
			float& L = Bank.Level[I];
			L = FMath::Max(S2C::WebRig::FlashTarget(Bank.bBlinder, I, Frame), L * Fade) * Show;
			if (Bank.bBlinder) { BlinderSum += L; ++BlinderCount; }
			else { StrobeSum += L; ++StrobeCount; }
			if (Bank.Beam)
			{
				const float Level = L * (Bank.bBlinder ? 0.65f : 0.85f);
				const float Data[] = { Colour.R, Colour.G, Colour.B, Level };
				Bank.Beam->SetCustomData(I, MakeArrayView(Data), false);
			}

			if (Bank.Flare && I < Bank.Flare->GetInstanceCount())
			{
				const float Data[] = { Colour.R, Colour.G, Colour.B, L * (Bank.bBlinder ? 1.15f : 1.35f) };
				Bank.Flare->SetCustomData(I, MakeArrayView(Data), false);
			}
			if (Bank.Lights.IsValidIndex(I) && Bank.Lights[I])
			{
				Bank.Lights[I]->SetLightColor(Colour);
				Bank.Lights[I]->SetIntensity(L * Bank.Candela);
			}
		}
		if (Bank.Beam) Bank.Beam->MarkRenderInstancesDirty();
		for (const auto& [Face, Units] : Bank.Faces)
		{
			for (int32 I = 0; I < Units.Num(); ++I)
			{
				if (!Bank.Level.IsValidIndex(Units[I])) continue;
				const float L = Bank.Level[Units[I]];
				const FLinearColor Glow = Bank.bBlinder
					? FLinearColor(.05f, .02f, .006f) * (.3f + Show) + FMath::Lerp(Warm, FLinearColor::White, 0.45f * L) * (L * 80.f)
					: FLinearColor(.02f, .022f, .026f) + FMath::Lerp(Colour, FLinearColor::White, 0.55f * L) * (L * 130.f);
				const float Data[] = { Glow.R, Glow.G, Glow.B };
				Face->SetCustomData(I, MakeArrayView(Data), false);
			}
			Face->MarkRenderInstancesDirty();
		}
		if (Bank.Flare) Bank.Flare->MarkRenderInstancesDirty();
	}
	BlinderAvg = BlinderCount > 0 ? BlinderSum / float(BlinderCount) : 0.f;
	StrobeAvg = StrobeCount > 0 ? StrobeSum / float(StrobeCount) : 0.f;
}

void AS2CShowDirector::DriveLights()
{
	const float Show = 1.f - House;
	// stopped, the house is lit a little brighter than the web's (the user found it too dark)
	constexpr float HouseGain = 1.8f;
	static float RoomBoost = 1.f;
	RoomBoost = S2C::FVenueCatalog::Current().HouseBoost;
	for (auto& [Light, Full] : HouseLights) if (Light) Light->SetIntensity(Full * House * HouseGain * RoomBoost);
	const FLinearColor Warm = FLinearColor::MakeFromColorTemperature(4600.f);
	for (int32 I = 0; I < KeyLights.Num(); ++I)
	{
		if (!KeyLights[I]) continue;
		const float Mix = Music.Section == ES2CLightSection::Chorus ? .37f : .18f;
		const float Trim = Music.Section == ES2CLightSection::Break ? .82f : 1.f + .32f * Music.Energy;
		KeyLights[I]->SetLightColor(FMath::Lerp(Warm, Palette[I % 2], Mix));
		KeyLights[I]->SetIntensity(KeyCandela * Show * Trim);
	}

	const FBeamSet* Spots = Beams.FindByPredicate([](const FBeamSet& Set) { return Set.Kind == TEXT("spot"); });
	for (int32 I = 0; Spots && I < MoverLights.Num(); ++I)
	{
		const int32 K = (I * Spots->Origin.Num()) / MoverLights.Num();
		if (!MoverLights[I] || !Spots->Fixtures.IsValidIndex(K)) continue;
		const FMover& M = Spots->Fixtures[K].Mover;
		MoverLights[I]->SetWorldLocationAndRotation(Spots->Origin[K], FRotationMatrix::MakeFromX(Spots->Dir[K]).ToQuat());
		MoverLights[I]->SetLightColor(M.Colour);
		// Aimed into the roof the pool lands on the membrane as a round light mark the user does not want: a spot
		// turned up fades out (the beam itself still shows), full level on the floor and stands.
		const float Up = FMath::SmoothStep(-.05f, .25f, float(Spots->Dir[K].Z));
		MoverLights[I]->SetIntensity(MoverCandela * FMath::Min(M.Level, 1.f) * .34f * (1.f - Up));
	}

	if (Fog)
	{
		const float Haze = BeamHaze();
		Fog->SetFogDensity(.0004f + .0031f * Haze);
		Fog->SetVolumetricFogExtinctionScale(.65f + 1.6f * Haze);
		const FLinearColor Stage = FMath::Lerp(Palette[0], Palette[1], .5f + .5f * FMath::Sin(.3f * float(SceneTime)));
		Fog->SetFogInscatteringColor(Stage * (.011f * Haze * Show)
			+ FLinearColor(.010f, .009f, .008f) * House);
	}
	if (ScreenLight)
	{
		// stage.js frame(): rect.intensity = lum * uBright * lightPower (.82) * (0.9 + 0.2 glow) * (1 - 0.45 house) * 1.6,
		// glow = clamp(0.6 kick + 0.3 energy) * (1 - house); three's RectAreaLight intensity is luminance (nits)
		const float Glow = FMath::Clamp(.6f * Music.Kick + .3f * Music.Energy, 0.f, 1.f) * Show;
		ScreenLight->SetLightColor(ScreenLightTint);
		static const float Scale = [] { float S = 1.f; FParse::Value(FCommandLine::Get(), TEXT("S2CScreenLightScale="), S); return S; }();
		ScreenLight->SetIntensity(Scale * ScreenLightLum * ScreenLightBright * .82f * (.9f + .2f * Glow) * (1.f - .45f * House) * 1.6f);
	}
	if (FMath::Abs(BeamHaze() - LastLocalHaze) > .02f)
	{
		LastLocalHaze = BeamHaze();
		for (ULocalFogVolumeComponent* Volume : LocalHaze)
		{
			if (!Volume) continue;
			Volume->SetRadialFogExtinction(.035f * LastLocalHaze);
			Volume->SetHeightFogExtinction(.045f * LastLocalHaze);
		}
	}
}

void AS2CShowDirector::CapturePreview()
{
	if (CaptureDirectory.IsEmpty() || PreviewSongTime < 0.0 || CaptureCue >= UE_ARRAY_COUNT(PreviewCaptureCues))
	{
		return;
	}
	const double Elapsed = SceneTime - CaptureCueStartedAt;
	const UGameViewportClient* Client = GetWorld()->GetGameViewport();
	const FStatUnitData* StatUnit = Client ? Client->GetStatUnitData() : nullptr;
	if (StatUnit && Elapsed >= 2.5 && !bPreviewShotRequested && StatUnit->RawGPUFrameTime[0] > 0.f)
	{
		CaptureGpuSamples.Add(StatUnit->RawGPUFrameTime[0]);
	}
	if (Elapsed >= PreviewCaptureTime && !bPreviewShotRequested)
	{
		const FString File = FPaths::Combine(CaptureDirectory,
			FString::Printf(TEXT("%s-%s.png"), *CapturePrefix, PreviewCaptureCues[CaptureCue].Name));
		FScreenshotRequest::RequestScreenshot(File, false, false);
		bPreviewShotRequested = true;

		CaptureGpuSamples.Sort();
		const int32 Count = CaptureGpuSamples.Num();
		const float Median = Count > 0 ? CaptureGpuSamples[Count / 2] : 0.f;
		UE_LOG(LogSong2Concert, Display, TEXT("BeamCapture %s at song=%.3f section=%d gpu=%.3f ms median=%.3f ms samples=%d"),
			PreviewCaptureCues[CaptureCue].Name, Music.SongTime, int32(Music.Section),
			StatUnit ? StatUnit->GPUFrameTime[0] : 0.f, Median, Count);
		UE_LOG(LogSong2Concert, Display, TEXT("FanCapture %s mode=%s part=%d scene=%d phase=%.2f step=%d"),
			PreviewCaptureCues[CaptureCue].Name, bFanPhones ? TEXT("phone") : TEXT("stick"),
			int32(FanPart), FanScene, Music.Phase, FanStep);
	}
	if (bPreviewShotRequested && Elapsed > PreviewCaptureTime + 0.6)
	{
		++CaptureCue;
		CaptureCueStartedAt = SceneTime;
		CaptureGpuSamples.Reset();
		bPreviewShotRequested = false;
	}
}
