#include "Audio/S2CAudioSubsystem.h"
#include "App/S2CVenues.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "S2CAudioRender.h"
#include "S2CFlacExport.h"
#include "S2CAudioSynthComponent.h"

#include "Async/Async.h"
#include "AudioDeviceHandle.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "Widgets/SWindow.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <shobjidl.h>
#include <wrl/client.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace
{
// the current room's impulse response (S2CVenues: the web's IR for that room), read when a song loads
FString ImpulseFile()
{
    const FString File = S2C::FVenueCatalog::Current().ImpulseFile();
    return FPaths::FileExists(FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir(), File)) ? File : FString(TEXT("NonAssets/IR/tokyo-dome-general.wav"));
}

void AdvanceEpoch(FS2CPlaybackState& Playback)
{
    Playback.SeekEpoch = Playback.SeekEpoch == MAX_int32 ? MIN_int32 : Playback.SeekEpoch + 1;
}

#if PLATFORM_WINDOWS
struct FScopedFileDialogCom
{
    HRESULT Result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    ~FScopedFileDialogCom() { if (SUCCEEDED(Result)) CoUninitialize(); }
};
#endif
}

bool US2CAudioSubsystem::IsLiveAvailable() const
{
    static const TCHAR* Rooms[] = { TEXT("arena"), TEXT("dome"), TEXT("stadium"), TEXT("gymnastic-arena") };   // live.js LIVE_VENUES
    const FString& Venue = S2C::FVenueCatalog::Current().VenueId;
    for (const TCHAR* R : Rooms) if (Venue == R) return true;
    return false;
}

bool US2CAudioSubsystem::WantLive(const S2CAudio::FTrack& ForTrack) const
{
    return IsLiveAvailable() && (LiveOverride.IsSet() ? LiveOverride.GetValue() : ForTrack.bLive);
}

void US2CAudioSubsystem::ToggleLive()
{
    check(IsInGameThread());
    if (!Track || !IsLiveAvailable()) return;
    LiveOverride = !WantLive(*Track);
    UE_LOG(LogTemp, Log, TEXT("S2CAudio: LIVE %s"), LiveOverride.GetValue() ? TEXT("on") : TEXT("off"));
    UseRoomImpulse();   // rebuilds the renderer in place when live mode (or the room's IR) changed
}

bool US2CAudioSubsystem::IsLiveTrack() const
{
    return Track.IsValid() && bLoadedLive;
}

bool US2CAudioSubsystem::OpenAudioFileDialog(FString& OutPath)
{
    check(IsInGameThread());
    OutPath.Reset();

#if PLATFORM_WINDOWS
    const UGameViewportClient* Viewport = GetGameInstance()->GetGameViewportClient();
    const TSharedPtr<SWindow> Window = Viewport ? Viewport->GetWindow() : nullptr;
    const auto Native = Window ? Window->GetNativeWindow() : nullptr;
    const HWND Owner = Native ? static_cast<HWND>(Native->GetOSWindowHandle()) : nullptr;
    if (!Owner)
    {
        OnPlaybackError.Broadcast(TEXT("The game window is unavailable for the audio file dialog."));
        return false;
    }

    FScopedFileDialogCom Com;
    Microsoft::WRL::ComPtr<IFileOpenDialog> Dialog;
    HRESULT Result = Com.Result;
    if (SUCCEEDED(Result))
    {
        Result = CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(Dialog.GetAddressOf()));
    }
    constexpr COMDLG_FILTERSPEC Filters[] = {{L"FLAC / WAV (*.flac; *.wav)", L"*.flac;*.wav"}};
    if (SUCCEEDED(Result)) Result = Dialog->SetFileTypes(UE_ARRAY_COUNT(Filters), Filters);
    if (SUCCEEDED(Result)) Result = Dialog->SetOptions(FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
    if (SUCCEEDED(Result)) Result = Dialog->SetTitle(L"Open audio for Tokyo Dome");
    if (SUCCEEDED(Result)) Result = Dialog->Show(Owner);
    if (Result == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return false;

    Microsoft::WRL::ComPtr<IShellItem> Item;
    if (SUCCEEDED(Result)) Result = Dialog->GetResult(Item.GetAddressOf());
    PWSTR Path = nullptr;
    if (SUCCEEDED(Result)) Result = Item->GetDisplayName(SIGDN_FILESYSPATH, &Path);
    if (SUCCEEDED(Result) && Path) OutPath = Path;
    CoTaskMemFree(Path);
    if (!OutPath.IsEmpty()) return true;

    OnPlaybackError.Broadcast(FString::Printf(TEXT("Windows could not open the audio file dialog (0x%08x)."), uint32(Result)));
#else
    OnPlaybackError.Broadcast(TEXT("The audio file dialog is currently available on Windows."));
#endif
    return false;
}

bool US2CAudioSubsystem::LoadAndPlay(const FString& Path)
{
    check(IsInGameThread());
    if (Path.IsEmpty())
    {
        OnPlaybackError.Broadcast(TEXT("Choose a FLAC or WAV file."));
        return false;
    }
    const FString Absolute = FPaths::ConvertRelativePathToFull(Path);
    const FString Extension = FPaths::GetExtension(Absolute).ToLower();
    if ((Extension != TEXT("flac") && Extension != TEXT("wav")) || !FPaths::FileExists(Absolute))
    {
        OnPlaybackError.Broadcast(FString::Printf(TEXT("Cannot open audio file: %s"), *Absolute));
        return false;
    }

    const uint64 Request = ++LoadSerial;
    const TWeakObjectPtr<US2CAudioSubsystem> Weak(this);
    const FString IRPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir(), ImpulseFile());
    LiveOverride.Reset();
    UE_LOG(LogTemp, Log, TEXT("S2CAudio: room IR %s"), *IRPath);
    // the song readied while the last one played: start it now
    if (PreloadGenerator && PreloadTrack && PreloadPath.Equals(Absolute, ESearchCase::IgnoreCase) && PreloadIRPath == IRPath
        && bPreloadLive == WantLive(*PreloadTrack))
    {
        UE_LOG(LogTemp, Log, TEXT("S2CAudio: %s was readied, starting at once"), *FPaths::GetCleanFilename(Absolute));
        LoadedIRPath = IRPath;
        bLoadedLive = bPreloadLive;
        ++ImpulseSerial;
        TSharedPtr<const S2CAudio::FTrack> ReadyTrack = MoveTemp(PreloadTrack);
        TSharedPtr<S2CAudio::FGenerator> Ready = MoveTemp(PreloadGenerator);
        PreloadPath.Reset();
        ++PreloadSerial;
        FinishLoad(Absolute, ReadyTrack, MoveTemp(Ready));
        return true;
    }
    LoadedIRPath = IRPath;
    ++ImpulseSerial;
    Async(EAsyncExecution::ThreadPool, [Weak, Request, Absolute, IRPath]()
    {
        FString Error;
        TSharedRef<S2CAudio::FTrack> Decoded = MakeShared<S2CAudio::FTrack>();
        TArray<float> IR;
        const bool bDecoded = S2CAudio::DecodeTrack(Absolute, *Decoded, Error)
            && S2CAudio::DecodeImpulse(IRPath, IR, Error);
        AsyncTask(ENamedThreads::GameThread, [Weak, Request, Absolute, Decoded, bDecoded,
            IR = MoveTemp(IR), Error = MoveTemp(Error)]() mutable
        {
            US2CAudioSubsystem* Self = Weak.Get();
            if (!Self || Self->LoadSerial != Request) return;
            if (bDecoded) Self->BeginRenderPreparation(Request, Absolute, Decoded, MoveTemp(IR));
            else Self->OnPlaybackError.Broadcast(Error);
        });
    });
    return true;
}

void US2CAudioSubsystem::BeginRenderPreparation(uint64 Request, const FString& Path,
    TSharedPtr<const S2CAudio::FTrack> NewTrack, TArray<float>&& IR)
{
    // Build the temporary UObjects on the game thread. The native effect does
    // not retain them; its CPU-heavy FFT partitions are initialized off-thread.
    auto Reverb = S2CAudio::MakeConvolution(MoveTemp(IR));
    const TWeakObjectPtr<US2CAudioSubsystem> Weak(this);
    const bool bLive = WantLive(*NewTrack);
    bLoadedLive = bLive;
    Async(EAsyncExecution::ThreadPool, [Weak, Request, Path, NewTrack, bLive, Reverb = MoveTemp(Reverb)]() mutable
    {
        S2CAudio::InitConvolution(*Reverb);
        auto Ready = MakeShared<S2CAudio::FGenerator>(NewTrack.ToSharedRef(), MoveTemp(Reverb), bLive);
        AsyncTask(ENamedThreads::GameThread, [Weak, Request, Path, NewTrack, Ready = MoveTemp(Ready)]() mutable
        {
            if (US2CAudioSubsystem* Self = Weak.Get(); Self && Self->LoadSerial == Request)
            {
                Self->FinishLoad(Path, NewTrack, MoveTemp(Ready));
            }
        });
    });
}

void US2CAudioSubsystem::FinishLoad(const FString& Path, TSharedPtr<const S2CAudio::FTrack> NewTrack,
    TSharedPtr<S2CAudio::FGenerator> NewGenerator)
{
    const UWorld* World = GetWorld();
    if (!World || !World->GetAudioDevice().IsValid())
    {
        OnPlaybackError.Broadcast(TEXT("The game world has no available audio device."));
        return;
    }

    DisposeSynth();
    Track = MoveTemp(NewTrack);
    Generator = MoveTemp(NewGenerator);
    Generator->SetMix(WetPercent, Volume);
    AdvanceEpoch(Transport);
    Transport.FilePath = Path;
    Transport.DurationSeconds = Track->Duration();
    Transport.bPlaying = true;
    StartFrame = 0;
    Transport.SongTimeSeconds = LastReportedSeconds = 0;
    UpdateTransport();
    if (!EnsureSynth())
    {
        Transport.bPlaying = false;
        UpdateTransport();
        OnPlaybackError.Broadcast(TEXT("The audio synth could not start."));
        return;
    }
    OnSongLoaded.Broadcast(Transport.FilePath, Transport.DurationSeconds);
}

bool US2CAudioSubsystem::EnsureSynth()
{
    if (IsValid(Synth) && Synth->IsPlaying()) return true;
    UWorld* World = GetWorld();
    if (!World || !World->GetAudioDevice().IsValid()) return false;

    DisposeSynth();
    // a sound of the song's renderer on a 2D audio component that outlives the map (the venue picker's change)
    SongSound = NewObject<US2CSongSound>(this);
    SongSound->Setup(Generator);
    Synth = UGameplayStatics::CreateSound2D(World, SongSound, 1.f, 1.f, 0.f, nullptr, /*bPersistAcrossLevelTransition*/ true, /*bAutoDestroy*/ false);
    if (!Synth) return false;
    Synth->bIsUISound = true;
    Synth->bAllowSpatialization = false;
    Synth->Play();
    return Synth->IsPlaying();
}

void US2CAudioSubsystem::DisposeSynth()
{
    if (IsValid(Synth))
    {
        Synth->Stop();
        Synth->DestroyComponent();
    }
    Synth = nullptr;
    if (IsValid(SongSound)) SongSound->Setup(nullptr);
    SongSound = nullptr;
}

void US2CAudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    WorldCleanupHandle = FWorldDelegates::OnWorldCleanup.AddUObject(this, &US2CAudioSubsystem::HandleWorldCleanup);
}

void US2CAudioSubsystem::HandleWorldCleanup(UWorld* World, bool, bool)
{
    // the song's player outlives the map now (persistent 2D sound): the song goes on through the change
    if (!IsValid(Synth) || Synth->GetWorld() != World || Synth->bIgnoreForFlushing) return;
    if (Transport.bPlaying)
    {
        // keep the place: the song carries on from here when the next map plays it
        Transport.SongTimeSeconds = GetPlaybackState().SongTimeSeconds;
        StartFrame = FMath::RoundToInt64(Transport.SongTimeSeconds * S2CAudio::PlaybackRate);
        Transport.bPlaying = false;
        UpdateTransport();
    }
    DisposeSynth();
}

void US2CAudioSubsystem::Deinitialize()
{
    FWorldDelegates::OnWorldCleanup.Remove(WorldCleanupHandle);
    ++LoadSerial;
    DisposeSynth();
    Generator.Reset();
    Track.Reset();
    Transport = {};
    Super::Deinitialize();
}

void US2CAudioSubsystem::UseRoomImpulse()
{
    check(IsInGameThread());
    const FString IRPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir(), ImpulseFile());
    if (!Track) return;
    const bool bLive = WantLive(*Track);
    if (IRPath == LoadedIRPath && bLive == bLoadedLive) return;
    UE_LOG(LogTemp, Log, TEXT("S2CAudio: rebuilding with IR %s, live %s"), *IRPath, bLive ? TEXT("on") : TEXT("off"));
    const uint64 Request = ++ImpulseSerial;
    const TSharedPtr<const S2CAudio::FTrack> Same = Track;
    const TWeakObjectPtr<US2CAudioSubsystem> Weak(this);
    Async(EAsyncExecution::ThreadPool, [Weak, Request, Same, IRPath, bLive]()
    {
        FString Error;
        TArray<float> IR;
        const bool bDecoded = S2CAudio::DecodeImpulse(IRPath, IR, Error);
        AsyncTask(ENamedThreads::GameThread, [Weak, Request, Same, IRPath, bLive, bDecoded, IR = MoveTemp(IR), Error = MoveTemp(Error)]() mutable
        {
            US2CAudioSubsystem* Self = Weak.Get();
            if (!Self || Self->ImpulseSerial != Request || Self->Track != Same) return;
            if (!bDecoded) { UE_LOG(LogTemp, Warning, TEXT("S2CAudio: room IR not read (%s), keeping the last room's"), *Error); return; }
            // as BeginRenderPreparation: the convolution's UObjects here, its FFT partitions off the game thread
            auto Reverb = S2CAudio::MakeConvolution(MoveTemp(IR));
            Async(EAsyncExecution::ThreadPool, [Weak, Request, Same, IRPath, bLive, Reverb = MoveTemp(Reverb)]() mutable
            {
                S2CAudio::InitConvolution(*Reverb);
                auto Ready = MakeShared<S2CAudio::FGenerator>(Same.ToSharedRef(), MoveTemp(Reverb), bLive);
                AsyncTask(ENamedThreads::GameThread, [Weak, Request, Same, IRPath, bLive, Ready = MoveTemp(Ready)]() mutable
                {
                    US2CAudioSubsystem* Self = Weak.Get();
                    if (Self && Self->ImpulseSerial == Request && Self->Track == Same) { Self->bLoadedLive = bLive; Self->SwapGenerator(MoveTemp(Ready), IRPath); }
                });
            });
        });
    });
}

void US2CAudioSubsystem::Preload(const FString& Path)
{
    check(IsInGameThread());
    const FString Absolute = FPaths::ConvertRelativePathToFull(Path);
    const FString IRPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir(), ImpulseFile());
    if (PreloadPath.Equals(Absolute, ESearchCase::IgnoreCase) && PreloadIRPath == IRPath) return;   // readied or on its way (asked every frame)
    if (Absolute.IsEmpty() || !FPaths::FileExists(Absolute)) return;
    const uint64 Request = ++PreloadSerial;
    PreloadPath = Absolute;
    PreloadIRPath = IRPath;
    PreloadTrack.Reset();
    PreloadGenerator.Reset();
    UE_LOG(LogTemp, Log, TEXT("S2CAudio: readying the next song %s"), *FPaths::GetCleanFilename(Absolute));
    const TWeakObjectPtr<US2CAudioSubsystem> Weak(this);
    // as LoadAndPlay: decode the song and the room's IR off the game thread, the convolution's UObjects on it, its
    // FFT partitions and the renderer off it again; only the starting waits for the song's turn
    Async(EAsyncExecution::ThreadPool, [Weak, Request, Absolute, IRPath]()
    {
        FString Error;
        TSharedRef<S2CAudio::FTrack> Decoded = MakeShared<S2CAudio::FTrack>();
        TArray<float> IR;
        const bool bDecoded = S2CAudio::DecodeTrack(Absolute, *Decoded, Error) && S2CAudio::DecodeImpulse(IRPath, IR, Error);
        AsyncTask(ENamedThreads::GameThread, [Weak, Request, Absolute, Decoded, bDecoded, IR = MoveTemp(IR), Error = MoveTemp(Error)]() mutable
        {
            US2CAudioSubsystem* Self = Weak.Get();
            if (!Self || Self->PreloadSerial != Request) return;
            if (!bDecoded) { UE_LOG(LogTemp, Warning, TEXT("S2CAudio: could not ready %s (%s)"), *Absolute, *Error); Self->PreloadPath.Reset(); return; }
            auto Reverb = S2CAudio::MakeConvolution(MoveTemp(IR));
            const bool bLive = Self->IsLiveAvailable() && Decoded->bLive;   // a new song: no override yet
            Self->bPreloadLive = bLive;
            Async(EAsyncExecution::ThreadPool, [Weak, Request, Decoded, bLive, Reverb = MoveTemp(Reverb)]() mutable
            {
                S2CAudio::InitConvolution(*Reverb);
                auto Ready = MakeShared<S2CAudio::FGenerator>(Decoded, MoveTemp(Reverb), bLive);
                AsyncTask(ENamedThreads::GameThread, [Weak, Request, Decoded, Ready = MoveTemp(Ready)]() mutable
                {
                    US2CAudioSubsystem* Self = Weak.Get();
                    if (!Self || Self->PreloadSerial != Request) return;
                    Self->PreloadTrack = Decoded;
                    Self->PreloadGenerator = MoveTemp(Ready);
                    UE_LOG(LogTemp, Log, TEXT("S2CAudio: next song ready"));
                });
            });
        });
    });
}

namespace
{
// App.jsx handleExport: `<song> — <venue type>.flac`, here in the user's Downloads (a number added rather than overwrite)
FString ExportPath(const FString& SongPath)
{
    const S2C::FRoom& Room = S2C::FVenueCatalog::Current();
    FString Type = Room.VenueId;
    for (const S2C::FVenueInfo& Info : S2C::FVenueCatalog::Get().Venues)
    {
        if (Info.Id == Room.VenueId && !Info.Type.IsEmpty()) { Type = Info.Type; break; }
    }
    FString Stem = FPaths::GetBaseFilename(SongPath);
    if (Stem.IsEmpty()) Stem = TEXT("export");
    const FString Name = Stem + TEXT(" — ") + Type.ToLower();
    FString Dir = FPlatformMisc::GetEnvironmentVariable(TEXT("USERPROFILE"));
    Dir = Dir.IsEmpty() || !FPaths::DirectoryExists(Dir / TEXT("Downloads")) ? FString(FPlatformProcess::UserDir()) : Dir / TEXT("Downloads");
    FString Path = Dir / Name + TEXT(".flac");
    for (int32 N = 2; FPaths::FileExists(Path); ++N) Path = Dir / FString::Printf(TEXT("%s (%d).flac"), *Name, N);
    return FPaths::ConvertRelativePathToFull(Path);
}
}

bool US2CAudioSubsystem::ExportFlac()
{
    check(IsInGameThread());
    if (!Track || bExporting) return false;
    // engine.renderOffline: the song as it sounds now (this room's IR, wet, LIVE) at volume 1, the room's tail after it
    const FString IRPath = LoadedIRPath.IsEmpty() ? FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir(), ImpulseFile()) : LoadedIRPath;
    const bool bLive = bLoadedLive;
    const float Wet = WetPercent;
    const TSharedRef<const S2CAudio::FTrack> Song = Track.ToSharedRef();
    const FString OutPath = ExportPath(Transport.FilePath);
    bExporting = true;
    ExportProgress = MakeShared<std::atomic<float>, ESPMode::ThreadSafe>(0.f);
    const TSharedPtr<std::atomic<float>, ESPMode::ThreadSafe> Progress = ExportProgress;
    const TWeakObjectPtr<US2CAudioSubsystem> Weak(this);
    UE_LOG(LogTemp, Log, TEXT("S2CAudio: exporting FLAC to %s (IR %s, wet %.0f, live %s)"), *OutPath, *IRPath, Wet, bLive ? TEXT("on") : TEXT("off"));

    auto Finish = [Weak](bool bOk, FString OutPath, FString Error)
    {
        AsyncTask(ENamedThreads::GameThread, [Weak, bOk, OutPath = MoveTemp(OutPath), Error = MoveTemp(Error)]()
        {
            US2CAudioSubsystem* Self = Weak.Get();
            if (!Self) return;
            Self->bExporting = false;
            if (bOk)
            {
                UE_LOG(LogTemp, Log, TEXT("S2CAudio: exported %s"), *OutPath);
                FPlatformProcess::ExploreFolder(*OutPath);
                Self->OnExported.Broadcast(OutPath);
            }
            else
            {
                UE_LOG(LogTemp, Warning, TEXT("S2CAudio: export failed (%s)"), *Error);
                Self->OnPlaybackError.Broadcast(TEXT("Export failed: ") + Error);
            }
        });
    };
    // as LoadAndPlay: the IR read off the game thread, the convolution's UObjects on it, the rest off it again
    Async(EAsyncExecution::ThreadPool, [Weak, Song, IRPath, bLive, Wet, OutPath, Progress, Finish]()
    {
        FString Error;
        TArray<float> IR;
        if (!S2CAudio::DecodeImpulse(IRPath, IR, Error)) { Finish(false, OutPath, Error); return; }
        AsyncTask(ENamedThreads::GameThread, [Weak, Song, bLive, Wet, OutPath, Progress, Finish, IR = MoveTemp(IR)]() mutable
        {
            if (!Weak.IsValid()) return;
            auto Reverb = S2CAudio::MakeConvolution(MoveTemp(IR));
            Async(EAsyncExecution::ThreadPool, [Song, bLive, Wet, OutPath, Progress, Finish, Reverb = MoveTemp(Reverb)]() mutable
            {
                S2CAudio::InitConvolution(*Reverb);
                const TUniquePtr<S2CAudio::FGenerator> Render = MakeUnique<S2CAudio::FGenerator>(Song, MoveTemp(Reverb), bLive);
                Render->SetMix(Wet, 1.f);
                Render->SetTransport(1, 0, true);
                const int64 Total = Song->NumFrames() + int64(S2CAudio::PlaybackRate) * 6;   // the renderer's tail
                FString Error;
                const bool bOk = S2CAudio::EncodeFlac(OutPath, S2CAudio::PlaybackRate, 24, Total,
                    [&Render](float* Pcm, int32 Frames) { return Render->OnGenerateAudio(Pcm, Frames * 2) / 2; },
                    [&Progress](float P) { Progress->store(P, std::memory_order_relaxed); }, Error);
                Finish(bOk, OutPath, Error);
            });
        });
    });
    return true;
}

float US2CAudioSubsystem::GetExportProgress() const
{
    return bExporting && ExportProgress ? ExportProgress->load(std::memory_order_relaxed) : 0.f;
}

void US2CAudioSubsystem::SwapGenerator(TSharedPtr<S2CAudio::FGenerator> NewGenerator, const FString& IRPath)
{
    // the same song, the same place: only the room's response changes
    const FS2CPlaybackState State = GetPlaybackState();
    DisposeSynth();
    Generator = MoveTemp(NewGenerator);
    Generator->SetMix(WetPercent, Volume);
    LoadedIRPath = IRPath;
    StartFrame = FMath::RoundToInt64(State.SongTimeSeconds * S2CAudio::PlaybackRate);
    Transport.SongTimeSeconds = LastReportedSeconds = State.SongTimeSeconds;
    Transport.bPlaying = State.bPlaying;
    UpdateTransport();
    UE_LOG(LogTemp, Log, TEXT("S2CAudio: room IR swapped at %.2f s (%s)"), State.SongTimeSeconds, State.bPlaying ? TEXT("playing") : TEXT("paused"));
    if (State.bPlaying && !EnsureSynth())
    {
        Transport.bPlaying = false;
        UpdateTransport();
        OnPlaybackError.Broadcast(TEXT("The audio synth could not start."));
    }
}

void US2CAudioSubsystem::UpdateTransport()
{
    ++TransportSerial;
    if (Generator) Generator->SetTransport(TransportSerial, StartFrame, Transport.bPlaying);
}

void US2CAudioSubsystem::Play()
{
    check(IsInGameThread());
    if (!Track) return;
    const FS2CPlaybackState State = GetPlaybackState();
    if (State.bPlaying && IsValid(Synth) && Synth->IsPlaying()) return;

    const bool bRestart = State.SongTimeSeconds >= FMath::Max(0.0, Transport.DurationSeconds - .05);
    if (bRestart) AdvanceEpoch(Transport);
    Transport.SongTimeSeconds = LastReportedSeconds = bRestart ? 0 : State.SongTimeSeconds;
    StartFrame = FMath::RoundToInt64(Transport.SongTimeSeconds * S2CAudio::PlaybackRate);
    Transport.bPlaying = true;
    UpdateTransport();
    if (!EnsureSynth())
    {
        Transport.bPlaying = false;
        UpdateTransport();
        OnPlaybackError.Broadcast(TEXT("The audio synth could not start."));
    }
}

void US2CAudioSubsystem::Pause()
{
    check(IsInGameThread());
    if (!Transport.bPlaying) return;
    Transport.SongTimeSeconds = GetPlaybackState().SongTimeSeconds;
    StartFrame = FMath::RoundToInt64(Transport.SongTimeSeconds * S2CAudio::PlaybackRate);
    Transport.bPlaying = false;
    UpdateTransport();
}

void US2CAudioSubsystem::Seek(double Seconds)
{
    check(IsInGameThread());
    if (!Track || !FMath::IsFinite(Seconds)) return;
    const bool bWasPlaying = GetPlaybackState().bPlaying;
    StartFrame = FMath::RoundToInt64(FMath::Clamp(Seconds, 0.0, Track->Duration()) * S2CAudio::PlaybackRate);
    Transport.SongTimeSeconds = LastReportedSeconds = double(StartFrame) / S2CAudio::PlaybackRate;
    Transport.bPlaying = bWasPlaying && StartFrame < Track->NumFrames();
    AdvanceEpoch(Transport);
    UpdateTransport();
}

void US2CAudioSubsystem::SetWetPercent(float P)
{
    check(IsInGameThread());
    if (FMath::IsFinite(P)) WetPercent = FMath::Clamp(P, 0.f, 100.f);
    if (Generator) Generator->SetMix(WetPercent, Volume);
}

void US2CAudioSubsystem::SetVolume(float V)
{
    check(IsInGameThread());
    if (FMath::IsFinite(V)) Volume = FMath::Clamp(V, 0.f, 1.f);
    if (Generator) Generator->SetMix(WetPercent, Volume);
}

FS2CPlaybackState US2CAudioSubsystem::GetPlaybackState() const
{
    check(IsInGameThread());
    return GetPlaybackStateAt(FPlatformTime::Cycles64());
}

FS2CPlaybackState US2CAudioSubsystem::GetPlaybackStateAt(uint64 Now) const
{
    FS2CPlaybackState State = Transport;
    S2CAudio::FClockSnapshot Render;
    if (!Transport.bPlaying || !Generator || !Generator->ReadClock(Render)
        || Render.Serial != TransportSerial || !Render.bPlaying)
    {
        if (Transport.bPlaying) State.SongTimeSeconds = LastReportedSeconds;
        return State;
    }

    const double Elapsed = Now > Render.Cycles ? FPlatformTime::ToSeconds64(Now - Render.Cycles) : 0.0;
    const double Latency = FMath::IsFinite(OutputLatencyOffsetSec)
        ? FMath::Clamp(OutputLatencyOffsetSec, 0.0, .25) : .035;
    const double Audible = double(Render.Frame) / S2CAudio::PlaybackRate + Elapsed - Latency;
    const double LastRendered = double(Render.EndFrame) / S2CAudio::PlaybackRate;
    LastReportedSeconds = FMath::Clamp(Audible, LastReportedSeconds, FMath::Max(LastReportedSeconds, LastRendered));
    State.SongTimeSeconds = LastReportedSeconds;
    State.bPlaying = State.SongTimeSeconds < State.DurationSeconds;
    return State;
}

bool US2CAudioSubsystem::GetAnalysisPcm(TArray<float>& OutMono, int32& OutSampleRate) const
{
    check(IsInGameThread());
    if (!Track)
    {
        OutMono.Reset();
        OutSampleRate = 0;
        return false;
    }
    OutMono = Track->Mono;
    OutSampleRate = S2CAudio::AnalysisRate;
    return true;
}
