#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Audio/S2CAudioSubsystem.h"
#include "../S2CAudioDecode.h"
#include "../S2CAudioRender.h"
#include "../S2CDomeDsp.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include <cmath>

using namespace S2CAudio;

namespace
{
FString Fixture(const TCHAR* Name)
{
    return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), FString(TEXT("../docs/ue5/audio-impl/fixtures/")) + Name);
}

FString ImpulsePath()
{
    return FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir(), TEXT("NonAssets/IR/tokyo-dome-general.wav"));
}

double RatioDb(double Ratio)
{
    return 20 * std::log10(FMath::Max(1.e-20, Ratio));
}

double ToneRms(const TArray<float>& Signal)
{
    double Sum = 0;
    constexpr int32 Edge = 256;
    for (int32 I = Edge; I < Signal.Num() - Edge; ++I) Sum += double(Signal[I]) * Signal[I];
    return std::sqrt(Sum / (Signal.Num() - 2 * Edge));
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FS2CAudioDecodeTest, "Song2Concert.Audio.Decode",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FS2CAudioDecodeTest::RunTest(const FString&)
{
    constexpr int32 Pcm16[] = {-32768, -8192, 0, 1, 8192, 32767};
    constexpr int32 Pcm24[] = {-8388608, 8388607, -1234567, 2345678, 0, -1, 4194304, -4194304};
    struct FCase { const TCHAR* Name; TArrayView<const int32> Values; int32 Channels, Divisor; bool bLive; };
    const FCase Cases[] =
    {
        {TEXT("pcm16.wav"), Pcm16, 1, 32768, false},
        {TEXT("pcm16.flac"), Pcm16, 1, 32768, false},
        {TEXT("pcm24.wav"), Pcm24, 2, 8388608, false},
        {TEXT("pcm24.flac"), Pcm24, 2, 8388608, true},
    };
    for (const FCase& Test : Cases)
    {
        FTrack Track;
        FString Failure;
        if (!DecodeTrack(Fixture(Test.Name), Track, Failure)) { AddError(Failure); continue; }
        const int32 Frames = Test.Values.Num() * 64 / Test.Channels;
        if (!TestEqual(FString::Printf(TEXT("%s frames"), Test.Name), Track.NumFrames(), int64(Frames))) continue;
        TestEqual(TEXT("Live metadata detection"), Track.bLive, Test.bLive);
        TArray<float> ExpectedMono;
        double MaxError = 0;
        for (int32 I = 0; I < Frames; ++I)
        {
            float Mean = 0;
            for (int32 C = 0; C < 2; ++C)
            {
                const int32 OriginalChannel = Test.Channels == 1 ? 0 : C;
                const float Expected = float(Test.Values[(I * Test.Channels + OriginalChannel) % Test.Values.Num()]) / Test.Divisor;
                Mean += Expected * .5f;
                MaxError = FMath::Max(MaxError, double(FMath::Abs(Track.Stereo[I * 2 + C] - Expected)));
            }
            ExpectedMono.Add(Mean);
        }
        const TArray<float> Reference = Resample(ExpectedMono, 1, PlaybackRate, AnalysisRate);
        double MonoError = 0;
        if (TestEqual(TEXT("22050 Hz frame count"), Track.Mono.Num(), int32(FMath::RoundToInt64(double(Frames) * AnalysisRate / PlaybackRate))))
        {
            for (int32 I = 0; I < Reference.Num(); ++I)
            {
                MonoError = FMath::Max(MonoError, double(FMath::Abs(Reference[I] - Track.Mono[I])));
            }
        }
        AddInfo(FString::Printf(TEXT("%s: %d playback frames, %d mono frames, stereo max error %.9g FS, mono max error %.9g FS"),
            Test.Name, Frames, Track.Mono.Num(), MaxError, MonoError));
        TestTrue(TEXT("All decoded PCM samples match the integer source"), MaxError <= 1.e-7);
        TestTrue(TEXT("Analysis uses source-channel mean"), MonoError <= 1.e-7);
    }

    TArray<float> Signal;
    Signal.SetNumUninitialized(19200);
    for (const int32 Rate : {PlaybackRate, AnalysisRate})
    {
        for (const int32 Hz : {1000, 30000})
        {
            for (int32 I = 0; I < Signal.Num(); ++I) Signal[I] = float(std::sin(2 * UE_DOUBLE_PI * Hz * I / 192000));
            const double Gain = RatioDb(ToneRms(Resample(Signal, 1, 192000, Rate)) * std::sqrt(2.0));
            AddInfo(FString::Printf(TEXT("192000 -> %d Hz, %d Hz tone: %.5f dB"), Rate, Hz, Gain));
            TestTrue(TEXT("Passband or anti-alias rejection"), Hz == 1000 ? FMath::Abs(Gain) < .05 : Gain < -65);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FS2CAudioImpulseTest, "Song2Concert.Audio.TrueStereoImpulse",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FS2CAudioImpulseTest::RunTest(const FString&)
{
    TArray<float> IR;
    FString Error;
    if (!DecodeImpulse(ImpulsePath(), IR, Error)) { AddError(Error); return false; }

    for (int32 In = 0; In < 2; ++In)
    {
        TArray<float> Copy = IR;
        auto Conv = MakeConvolution(MoveTemp(Copy));
        if (!TestTrue(TEXT("UE convolver created"), Conv.IsValid())) return false;
        InitConvolution(*Conv);
        constexpr int32 N = ConvolutionFrames;
        float Input[N * 2]{}, Output[N * 2]{};
        Input[In] = 1;
        double ErrorMax[2]{}, ErrorSum[2]{}, IRPower[2]{}, OutPower[2]{};
        int32 Frames = IR.Num() / 4;
        for (int32 Offset = 0; Offset < Frames + N; Offset += N)
        {
            ProcessConvolution(*Conv, Input, Output, N);
            Input[In] = 0;
            for (int32 I = 0; I < N; ++I)
            {
                const int32 Frame = Offset + I;
                for (int32 Out = 0; Out < 2; ++Out)
                {
                    const float Expected = Frame < Frames ? IR[4 * Frame + 2 * In + Out] : 0.f;
                    const double Measured = Output[2 * I + Out];
                    const double Delta = Measured - Expected;
                    ErrorMax[Out] = FMath::Max(ErrorMax[Out], FMath::Abs(Delta));
                    ErrorSum[Out] += Delta * Delta;
                    IRPower[Out] += double(Expected) * Expected;
                    OutPower[Out] += Measured * Measured;
                }
            }
        }
        for (int32 Out = 0; Out < 2; ++Out)
        {
            const double LevelError = RatioDb(std::sqrt(OutPower[Out] / IRPower[Out]));
            const double ResidualDb = RatioDb(std::sqrt(ErrorSum[Out] / IRPower[Out]));
            AddInfo(FString::Printf(TEXT("%c->%c IR ch%d: offset 0 frames, gain delta %.7f dB, max error %.9g FS, residual %.2f dB"),
                In ? TCHAR('R') : TCHAR('L'), Out ? TCHAR('R') : TCHAR('L'), 2 * In + Out, LevelError, ErrorMax[Out], ResidualDb));
            TestTrue(TEXT("Zero-offset unity-gain path matches its stored IR"), ErrorMax[Out] < 2.e-5 && FMath::Abs(LevelError) < .01 && ResidualDb < -70);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FS2CAudioEqTest, "Song2Concert.Audio.Equalizer1kHz",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FS2CAudioEqTest::RunTest(const FString&)
{
    // Chromium 157.0.8103.79 OfflineAudioContext(1,48000,48000).
    // Reference: each Web Audio BiquadFilterNode.getFrequencyResponse([1000]).
    // The final three entries use Q=20*log10(sqrt(0.5)) for worklet Butterworth.
    constexpr double ReferenceDb[] =
    {
        0.00447608, -0.00271431, -0.00010303, -24.66633076, -14.47508843, -11.58998002,
        -6.24471707, 0.06204296, -0.00900314, -8.00586896, 0, -1.09691277, 0.00003831,
        -1.38838908, -0.01626488, -0.26409112, -1.41801774, 0.00092563, 0.00001243,
        0.30496414, 0.06412969, -0.26567369, -0.00089518, -31.86222537, -0.00282928
    };
    static_assert(UE_ARRAY_COUNT(ReferenceDb) == int32(EEq::Count));
    const auto Specs = EqSpecs();
    for (int32 Stage = 0; Stage < Specs.Num(); ++Stage)
    {
        FBiquad TestFilter;
        TestFilter.Init(Specs[Stage]);
        double InPower = 0, OutPower = 0;
        for (int32 I = 0; I < PlaybackRate; ++I)
        {
            const float X = .25f * float(std::sin(2 * UE_DOUBLE_PI * 1000 * I / PlaybackRate));
            const float Y = TestFilter.Run(X);
            if (I < PlaybackRate / 2) continue;
            InPower += double(X) * X;
            OutPower += double(Y) * Y;
        }
        const double Db = RatioDb(std::sqrt(OutPower / InPower));
        const double Delta = Db - ReferenceDb[Stage];
        AddInfo(FString::Printf(TEXT("%s: UE %.6f dB, web %.6f dB, delta %+.6f dB"),
            Specs[Stage].Name, Db, ReferenceDb[Stage], Delta));
        TestTrue(FString::Printf(TEXT("%s within 0.2 dB"), Specs[Stage].Name), FMath::Abs(Delta) <= .2);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FS2CAudioClockTest, "Song2Concert.Audio.PlaybackClock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FS2CAudioClockTest::RunTest(const FString&)
{
    // Drive the real generator and subsystem with a sample-paced synthetic
    // Cycles64 timeline. No physical sound device or wall-clock timer is assumed.
    UGameInstance* Instance = NewObject<UGameInstance>();
    US2CAudioSubsystem* Subsystem = NewObject<US2CAudioSubsystem>(Instance);
    TSharedRef<FTrack> Track = MakeShared<FTrack>();
    Track->Stereo.SetNumZeroed(2 * PlaybackRate * 20);
    Track->Mono.Init(.25f, 3);
    TArray<float> TestIR;
    TestIR.SetNumZeroed(4 * ConvolutionFrames);
    auto Conv = MakeConvolution(MoveTemp(TestIR));
    if (!TestTrue(TEXT("Test convolver"), Conv.IsValid())) return false;
    InitConvolution(*Conv);
    Subsystem->Track = Track;
    Subsystem->Generator = MakeShared<FGenerator>(Track, MoveTemp(Conv));
    Subsystem->Transport.DurationSeconds = Track->Duration();
    Subsystem->Transport.bPlaying = true;
    Subsystem->UpdateTransport();

    TArray<float> Analysis;
    int32 Rate = 0;
    TestTrue(TEXT("Analysis PCM available through subsystem"), Subsystem->GetAnalysisPcm(Analysis, Rate));
    TestEqual(TEXT("Analysis API sample rate"), Rate, AnalysisRate);
    TestEqual(TEXT("Analysis API sample count"), Analysis.Num(), 3);

    constexpr double Target = 2.345678;
    Subsystem->Seek(Target);
    const FS2CPlaybackState First = Subsystem->GetPlaybackState();
    const double SeekError = 1000 * FMath::Abs(First.SongTimeSeconds - Target);
    TestTrue(TEXT("First public clock value within 5 ms of pending seek"), SeekError <= 5.0);
    TestEqual(TEXT("Seek epoch increments immediately"), First.SeekEpoch, 1);
    const int64 Start = FMath::RoundToInt64(Target * PlaybackRate);
    const uint64 Base = FPlatformTime::Cycles64();
    float Output[2 * RenderFrames]{};
    int64 PublishedFrames = 0;
    double Last = First.SongTimeSeconds;
    double MaxError = 0;
    bool bMonotonic = true;
    constexpr int32 Checks = 10001;
    for (int32 Ms = 0; Ms < Checks; ++Ms)
    {
        const int64 Due = int64(Ms) * PlaybackRate / 1000;
        while (PublishedFrames <= Due)
        {
            const uint64 Stamp = Base + FPlatformTime::SecondsToCycles64(double(PublishedFrames) / PlaybackRate);
            Subsystem->Generator->RenderAt(Output, 2 * RenderFrames, Stamp);
            PublishedFrames += RenderFrames;
        }
        const uint64 ReadAt = Base + FPlatformTime::SecondsToCycles64(Ms / 1000.0);
        const FS2CPlaybackState State = Subsystem->GetPlaybackStateAt(ReadAt);
        const double Expected = double(Start) / PlaybackRate + FMath::Max(0.0, double(Due) / PlaybackRate - .035);
        MaxError = FMath::Max(MaxError, 1000.0 * FMath::Abs(Expected - State.SongTimeSeconds));
        bMonotonic &= State.SongTimeSeconds >= Last;
        Last = State.SongTimeSeconds;
    }
    FClockSnapshot Snapshot;
    TestTrue(TEXT("Rendered frame snapshot available"), Subsystem->Generator->ReadClock(Snapshot));
    TestEqual(TEXT("Audio counter matches supplied samples"), Snapshot.EndFrame, Start + PublishedFrames);
    TestTrue(TEXT("10s clock monotonically increasing"), bMonotonic);
    TestTrue(TEXT("10s clock vs rendered frames within 5 ms"), MaxError <= 5.0);
    AddInfo(FString::Printf(TEXT("Seek first read %.9f s, error %.6f ms; 10 s / %d reads, max frame-clock error %.6f ms, monotonic %s, %lld rendered frames"),
        First.SongTimeSeconds, SeekError, Checks, MaxError, bMonotonic ? TEXT("true") : TEXT("false"), PublishedFrames));

    // Pause has an immediate public effect and freezes through subsequent rendering.
    Subsystem->Pause();
    const FS2CPlaybackState Paused = Subsystem->GetPlaybackState();
    TestFalse(TEXT("Pause immediate"), Paused.bPlaying);
    Subsystem->Generator->RenderAt(Output, 2 * RenderFrames, Base + FPlatformTime::SecondsToCycles64(10.1));
    TestEqual(TEXT("Pause position frozen"), Subsystem->GetPlaybackState().SongTimeSeconds, Paused.SongTimeSeconds);
    Subsystem->Seek(1.0);
    const FS2CPlaybackState AfterBackSeek = Subsystem->GetPlaybackState();
    TestEqual(TEXT("Back seek while paused"), AfterBackSeek.SongTimeSeconds, 1.0);
    TestEqual(TEXT("Back seek increments epoch"), AfterBackSeek.SeekEpoch, 2);
    AddInfo(FString::Printf(TEXT("Pause froze at %.6f s; paused backward seek %.6f s, SeekEpoch %d"),
        Paused.SongTimeSeconds, AfterBackSeek.SongTimeSeconds, AfterBackSeek.SeekEpoch));
    return true;
}
#endif
