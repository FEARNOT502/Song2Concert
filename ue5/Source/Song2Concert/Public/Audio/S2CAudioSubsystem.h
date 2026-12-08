#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "S2CPlaybackTypes.h"
#include <atomic>
#include "S2CAudioSubsystem.generated.h"

class US2CAudioSynthComponent;
class US2CSongSound;
class UAudioComponent;
namespace S2CAudio { class FGenerator; struct FTrack; }

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FS2CSongLoaded, FString, Path, double, DurationSeconds);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FS2CPlaybackError, FString, Message);

UCLASS()
class SONG2CONCERT_API US2CAudioSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    UFUNCTION(BlueprintCallable, Category="Song2Concert|Audio")
    bool OpenAudioFileDialog(FString& OutPath);

    /** Returns true when a decode was queued. Completion is reported on the game thread. */
    UFUNCTION(BlueprintCallable, Category="Song2Concert|Audio")
    bool LoadAndPlay(const FString& Path);

    UFUNCTION(BlueprintCallable, Category="Song2Concert|Audio") void Play();
    UFUNCTION(BlueprintCallable, Category="Song2Concert|Audio") void Pause();
    UFUNCTION(BlueprintCallable, Category="Song2Concert|Audio") void Seek(double Seconds);
    UFUNCTION(BlueprintCallable, Category="Song2Concert|Audio") void SetWetPercent(float P = 62.f);
    UFUNCTION(BlueprintCallable, Category="Song2Concert|Audio") void SetVolume(float V = 0.85f);
    UFUNCTION(BlueprintCallable, Category="Song2Concert|Audio") FS2CPlaybackState GetPlaybackState() const;
    /** Whether the loaded track was taken for a live recording (its tags, live.js) and the dome runs live mode. */
    UFUNCTION(BlueprintCallable, Category="Song2Concert|Audio") bool IsLiveTrack() const;
    /** Live mode can apply here (live.js LIVE_VENUES: arena, dome, stadium, KSPO DOME); the toggle is shown only then. */
    UFUNCTION(BlueprintCallable, Category="Song2Concert|Audio") bool IsLiveAvailable() const;
    /** The LIVE toggle (App.jsx toggleLive): override the tags' guess for this song; the sound changes in place. */
    UFUNCTION(BlueprintCallable, Category="Song2Concert|Audio") void ToggleLive();
    UFUNCTION(BlueprintCallable, Category="Song2Concert|Audio")
    bool GetAnalysisPcm(TArray<float>& OutMono, int32& OutSampleRate) const;

    /** The room changed (a new venue map): rebuild the song's renderer with that room's impulse response and carry on
     *  from the same place (the same steps as a song load, on the same track; no-op if the room's IR is already in use). */
    void UseRoomImpulse();
    /** Get the next song ready while this one plays (decoded, its renderer built with this room's IR), so that
     *  LoadAndPlay(Path) starts it at once instead of decoding then. A newer Preload or a room change replaces it. */
    void Preload(const FString& Path);

    /** EXPORT FLAC (App.jsx handleExport, engine.renderOffline): the loaded song through this room at full volume with
     *  the current wet and LIVE, its reverb tail included, to Downloads/<song> — <venue type>.flac (48 kHz, 24-bit),
     *  off the game thread. False when no song is loaded or an export is running. */
    UFUNCTION(BlueprintCallable, Category="Song2Concert|Audio") bool ExportFlac();
    UFUNCTION(BlueprintCallable, Category="Song2Concert|Audio") bool IsExporting() const { return bExporting; }
    /** 0..1 while exporting. */
    UFUNCTION(BlueprintCallable, Category="Song2Concert|Audio") float GetExportProgress() const;
    bool HasSong() const { return Track.IsValid(); }

    UPROPERTY(BlueprintAssignable, Category="Song2Concert|Audio") FS2CSongLoaded OnSongLoaded;
    /** An export finished: the file written. */
    UPROPERTY(BlueprintAssignable, Category="Song2Concert|Audio") FS2CPlaybackError OnExported;
    UPROPERTY(BlueprintAssignable, Category="Song2Concert|Audio") FS2CPlaybackError OnPlaybackError;

    /** Starting estimate for 48 kHz / 1024 frames plus WASAPI scheduling and DSP. Calibrate per device. */
    UPROPERTY(BlueprintReadWrite, EditAnywhere, Category="Song2Concert|Audio", meta=(ClampMin="0", ClampMax="0.25"))
    double OutputLatencyOffsetSec = 0.035;

private:
    void BeginRenderPreparation(uint64 Request, const FString& Path,
        TSharedPtr<const S2CAudio::FTrack> NewTrack, TArray<float>&& IR);
    void FinishLoad(const FString& Path, TSharedPtr<const S2CAudio::FTrack> NewTrack,
        TSharedPtr<S2CAudio::FGenerator> NewGenerator);
    void SwapGenerator(TSharedPtr<S2CAudio::FGenerator> NewGenerator, const FString& IRPath);
    /** A map going away (the venue picker changed it): the synth is that world's component, let it go while the
     *  world is still whole (the song and its renderer stay; the next map starts a new synth). */
    void HandleWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources);
    FDelegateHandle WorldCleanupHandle;
    void DisposeSynth();
    bool EnsureSynth();
    void UpdateTransport();
    FS2CPlaybackState GetPlaybackStateAt(uint64 Now) const;
    friend class FS2CAudioClockTest;

    UPROPERTY(Transient)
    TObjectPtr<UAudioComponent> Synth;    // the song's player: kept across map changes (CreateSound2D, persistent)
    UPROPERTY(Transient)
    TObjectPtr<US2CSongSound> SongSound;

    TSharedPtr<const S2CAudio::FTrack> Track;
    TSharedPtr<S2CAudio::FGenerator> Generator;

    FS2CPlaybackState Transport;
    uint64 LoadSerial = 0;
    uint64 ImpulseSerial = 0;   // a room change's IR rebuild; a song load or a newer room change drops an older one
    FString LoadedIRPath;       // the impulse response the current renderer was built with
    bool bLoadedLive = false;   // live mode in the current renderer
    TOptional<bool> LiveOverride;   // the LIVE toggle over the tags' guess (reset with each new song, App.jsx)
    bool WantLive(const S2CAudio::FTrack& ForTrack) const;
    uint64 PreloadSerial = 0;
    FString PreloadPath, PreloadIRPath;   // what is being (or has been) readied
    TSharedPtr<const S2CAudio::FTrack> PreloadTrack;
    TSharedPtr<S2CAudio::FGenerator> PreloadGenerator;
    bool bPreloadLive = false;
    uint64 TransportSerial = 0;
    int64 StartFrame = 0;
    float WetPercent = 62.f;
    float Volume = 0.85f;
    mutable double LastReportedSeconds = 0.0;
    bool bExporting = false;
    TSharedPtr<std::atomic<float>, ESPMode::ThreadSafe> ExportProgress;
};
