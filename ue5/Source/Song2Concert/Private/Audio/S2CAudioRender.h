#pragma once

#include "S2CAudioDecode.h"
#include "S2CDomeDsp.h"
#include "Sound/SoundGenerator.h"
#include <atomic>

namespace S2CAudio
{
struct FClockSnapshot
{
    uint64 Serial = 0;
    uint64 Cycles = 0;
    int64 Frame = 0;
    int64 EndFrame = 0;
    bool bPlaying = false;
};

// Exactly one writer per mailbox. Atomic payloads avoid a C++ data race even
// when a reader sees an in-progress publication, and the sequence rejects it.
class FClockMailbox
{
public:
    void Store(const FClockSnapshot& Value);
    bool TryRead(FClockSnapshot& Out) const;
private:
    std::atomic<uint64> Sequence{0}, Serial{0}, Cycles{0};
    std::atomic<int64> Frame{0}, EndFrame{0};
    std::atomic<bool> Playing{false};
};

class FGenerator final : public ISoundGenerator
{
public:
    FGenerator(TSharedRef<const FTrack> InTrack, TUniquePtr<FSourceEffectConvolutionReverb> Reverb);
    /** bLive: live.js applied (App.jsx: the tags' guess, the LIVE toggle, only in the big rooms). */
    FGenerator(TSharedRef<const FTrack> InTrack, TUniquePtr<FSourceEffectConvolutionReverb> Reverb, bool bLive);

    int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;
    int32 GetDesiredNumSamplesToRenderPerCallback() const override { return RenderFrames * 2; }
    int32 GetNumChannels() const override { return 2; }

    void SetTransport(uint64 Serial, int64 Frame, bool bPlaying);
    void SetMix(float WetPercent, float Volume);
    bool ReadClock(FClockSnapshot& Out) const { return RenderClock.TryRead(Out); }

#if WITH_DEV_AUTOMATION_TESTS
    int32 RenderAt(float* OutAudio, int32 NumSamples, uint64 Now);
#endif

private:
    int32 Render(float* OutAudio, int32 NumSamples, uint64 Now);
    void FillBlock(float WetPercent, float Volume);

    TSharedRef<const FTrack> Track;
    FDomeDsp Dome;
    FClockMailbox Commands, RenderClock;
    std::atomic<float> Wet{62.f}, Volume{.85f};

    uint64 Serial = 0;
    int64 Cursor = 0, PreparedFrame = 0;
    bool bPlaying = false;
    int32 TailFrames = 0;
    int32 BlockRead = ConvolutionFrames;
    float Block[2 * ConvolutionFrames]{};
};
}
