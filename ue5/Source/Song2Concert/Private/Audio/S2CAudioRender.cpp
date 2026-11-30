#include "S2CAudioRender.h"

#include "HAL/PlatformTime.h"

namespace S2CAudio
{
void FClockMailbox::Store(const FClockSnapshot& Value)
{
    ++Sequence;
    Serial.store(Value.Serial);
    Cycles.store(Value.Cycles);
    Frame.store(Value.Frame);
    EndFrame.store(Value.EndFrame);
    Playing.store(Value.bPlaying);
    ++Sequence;
}

bool FClockMailbox::TryRead(FClockSnapshot& Out) const
{
    for (int32 Attempt = 0; Attempt < 4; ++Attempt)
    {
        const uint64 Before = Sequence.load();
        if (Before & 1) continue;
        const FClockSnapshot Value{Serial.load(), Cycles.load(), Frame.load(), EndFrame.load(), Playing.load()};
        if (Sequence.load() == Before)
        {
            Out = Value;
            return true;
        }
    }
    return false;
}

FGenerator::FGenerator(TSharedRef<const FTrack> InTrack, TUniquePtr<FSourceEffectConvolutionReverb> Reverb)
    : Track(MoveTemp(InTrack)), Dome(MoveTemp(Reverb), Track->bLive)
{
}

FGenerator::FGenerator(TSharedRef<const FTrack> InTrack, TUniquePtr<FSourceEffectConvolutionReverb> Reverb, bool bLive)
    : Track(MoveTemp(InTrack)), Dome(MoveTemp(Reverb), bLive)
{
}

void FGenerator::SetTransport(uint64 Revision, int64 Frame, bool bShouldPlay)
{
    Commands.Store({Revision, 0, Frame, Frame, bShouldPlay});
}

void FGenerator::SetMix(float WetPercent, float InVolume)
{
    Wet.store(WetPercent, std::memory_order_relaxed);
    Volume.store(InVolume, std::memory_order_relaxed);
}

int32 FGenerator::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
    return Render(OutAudio, NumSamples, FPlatformTime::Cycles64());
}

#if WITH_DEV_AUTOMATION_TESTS
int32 FGenerator::RenderAt(float* OutAudio, int32 NumSamples, uint64 Now)
{
    return Render(OutAudio, NumSamples, Now);
}
#endif

int32 FGenerator::Render(float* OutAudio, int32 NumSamples, uint64 Now)
{
    FClockSnapshot Command;
    if (Commands.TryRead(Command) && Serial != Command.Serial)
    {
        Serial = Command.Serial;
        Cursor = PreparedFrame = FMath::Clamp<int64>(Command.Frame, 0, Track->NumFrames());
        bPlaying = Command.bPlaying;
        BlockRead = ConvolutionFrames;
    }

    const int32 Frames = NumSamples / 2;
    const int32 Advancing = bPlaying ? int32(FMath::Min<int64>(Frames, Track->NumFrames() - Cursor)) : 0;
    // src/audio/engine.js:768-773,848-858. Publish before rendering, from the
    // first source frame delivered by this callback rather than any prefetched PCM.
    if (Advancing > 0 || !bPlaying)
    {
        RenderClock.Store({Serial, Now, Cursor, Cursor + Advancing, bPlaying});
    }
    Cursor += Advancing;

    const float WetPercent = Wet.load(std::memory_order_relaxed);
    const float Level = Volume.load(std::memory_order_relaxed);
    for (int32 I = 0; I < Frames;)
    {
        if (BlockRead == ConvolutionFrames) FillBlock(WetPercent, Level);
        const int32 Size = FMath::Min(Frames - I, ConvolutionFrames - BlockRead);
        FMemory::Memcpy(OutAudio + 2 * I, Block + 2 * BlockRead, Size * 2 * sizeof(float));
        BlockRead += Size;
        I += Size;
    }
    if (NumSamples % 2) OutAudio[NumSamples - 1] = 0;
    return NumSamples;
}

void FGenerator::FillBlock(float WetPercent, float Level)
{
    const int32 Frames = bPlaying ? int32(FMath::Min<int64>(ConvolutionFrames, Track->NumFrames() - PreparedFrame)) : 0;
    if (Frames > 0)
    {
        FMemory::Memcpy(Block, Track->Stereo.GetData() + PreparedFrame * 2, Frames * 2 * sizeof(float));
        PreparedFrame += Frames;
        TailFrames = PlaybackRate * 6;
    }
    FMemory::Memzero(Block + 2 * Frames, (ConvolutionFrames - Frames) * 2 * sizeof(float));
    if (TailFrames > 0)
    {
        Dome.Process(Block, ConvolutionFrames, WetPercent, Level);
        TailFrames -= ConvolutionFrames;
    }
    BlockRead = 0;
}
}
