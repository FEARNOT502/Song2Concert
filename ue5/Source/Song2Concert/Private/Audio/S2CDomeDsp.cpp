#include "S2CDomeDsp.h"
#include "S2CAudioDecode.h"
#include "S2CCrowdLift.h"
#include "EffectConvolutionReverb.h"

#include <cmath>

namespace S2CAudio
{
namespace
{
const FFilterSpec Specs[] =
{
    // src/audio/graph.js:237-245,392-422 and src/audio/venuerooms.js:89-96.
    {TEXT("Input HP"), EFilter::HighPass, 30, .7},
    {TEXT("Air 4 kHz"), EFilter::HighShelf, 4000, 1, -.759942},
    {TEXT("Air 10 kHz"), EFilter::HighShelf, 10000, 1, -1.922206},
    // src/audio/graph.js:275-285,420-441.
    {TEXT("Transient 70 Hz"), EFilter::BandPass, 70, 1.2},
    {TEXT("Transient 220 Hz"), EFilter::BandPass, 220, 1.2},
    {TEXT("Transient 4.2 kHz"), EFilter::BandPass, 4200, .9},
    // src/audio/graph.js:451-484,584-635.
    {TEXT("Anchor BP"), EFilter::BandPass, 2600, .8},
    {TEXT("Anchor low shelf"), EFilter::LowShelf, 300, 1, 7},
    {TEXT("Anchor high shelf"), EFilter::HighShelf, 5000, 1, -6},
    {TEXT("Vocal Bright BP"), EFilter::BandPass, 4000, .6},
    {TEXT("Live Voice BP"), EFilter::BandPass, 1000, .35},
    // src/audio/graph.js:536-582,647-722,877-889.
    {TEXT("Dry side"), EFilter::LowShelf, 700, .6, -5.5},
    {TEXT("Dry rig"), EFilter::LowShelf, 70, .7, 1.6},
    {TEXT("Wet mid"), EFilter::Peak, 1400, .7, -1.712293},
    {TEXT("Wet low"), EFilter::LowShelf, 160, 1, -15.456171},
    {TEXT("Wet mud"), EFilter::Peak, 320, .8, -1.593142},
    {TEXT("Wet high"), EFilter::HighShelf, 1439, 1, -7.14},
    // src/audio/graph.js:61-68,732-744.
    {TEXT("Bus low"), EFilter::LowShelf, 90, .5, 11},
    {TEXT("Bus sub"), EFilter::LowShelf, 45, .7, 3},
    // src/audio/graph.js:486-534.
    {TEXT("Crowd HP"), EFilter::HighPass, 250, .707},
    {TEXT("Crowd LP"), EFilter::LowPass, 8000, .707},
    {TEXT("Crowd detectors"), EFilter::BandPass, 1500, .3},
    // public/glue-processor.js:25-54 and public/limiter-processor.js:29-30,48-57.
    {TEXT("Glue detector HP"), EFilter::HighPass, 120, .7071067811865475, 0, false},
    {TEXT("Limiter LP section"), EFilter::LowPass, 160, .7071067811865475, 0, false},
    {TEXT("Limiter HP section"), EFilter::HighPass, 160, .7071067811865475, 0, false},
};
static_assert(UE_ARRAY_COUNT(Specs) == int32(EEq::Count));

const float InputTrim = DbGain(-9);
const float BrightGain = DbGain(2.5) - 1;
const float LiveVoiceGain = DbGain(1.5) - 1;
const float LiveBusGain = DbGain(-1.5);
const float OutputGain = DbGain(1.08);
const float LimitThreshold = DbGain(-1.5);
const double Smooth20ms = Smoothing(.02);
const double FastAttack = Smoothing(.0008), FastRelease = Smoothing(.03);
const double SlowAttack = Smoothing(.04), SlowRelease = Smoothing(.25);
const double TransientGlide = Smoothing(.002);
const double AnchorAttack = Smoothing(.1), AnchorRelease = Smoothing(.8);
const double AnchorNorm = Smoothing(15), AnchorPeak = Smoothing(8);
const double AnchorUp = Smoothing(.2), AnchorDown = Smoothing(1.5);
const double GlueAttack = Smoothing(.03), GlueRelease = Smoothing(.25);

float SoftLimit(float X)
{
    const float Excess = FMath::Abs(X) - LimitThreshold;
    return Excess <= 0 ? X : std::copysign(LimitThreshold + Excess / (1.f + 4.f * Excess / LimitThreshold), X);
}

// Windowed half-band FIR. The even taps apart from the centre are exactly zero
// when measured relative to the centre, allowing a sparse polyphase interpolator.
struct FHalfBandCoefficients
{
    double Taps[31]{};
    FHalfBandCoefficients()
    {
        double Sum = 0;
        for (int32 I = 0; I < 31; ++I)
        {
            const int32 K = I - 15;
            if ((K & 1) == 0) continue;
            const double W = UE_DOUBLE_PI * K / 15;
            Taps[I] = (.42 + .5 * std::cos(W) + .08 * std::cos(2 * W)) * std::sin(.5 * UE_DOUBLE_PI * K) / (UE_DOUBLE_PI * K);
            Sum += Taps[I];
        }
        for (double& Tap : Taps) Tap *= .5 / Sum;
        Taps[15] = .5;
    }
};
const FHalfBandCoefficients HalfBand;
}

TArrayView<const FFilterSpec> EqSpecs() { return Specs; }

float DbGain(double Db) { return float(std::pow(10.0, Db / 20.0)); }
double Smoothing(double Seconds) { return std::exp(-1.0 / (Seconds * PlaybackRate)); }

double Envelope(double State, double Target, double Attack, double Release)
{
    const double Coef = Target > State ? Attack : Release;
    return Target + (State - Target) * Coef;
}

void FBiquad::Init(const FFilterSpec& Spec)
{
    const double W = 2 * UE_DOUBLE_PI * Spec.Hz / PlaybackRate;
    const double C = std::cos(W), S = std::sin(W);
    const bool bPass = Spec.Type == EFilter::HighPass || Spec.Type == EFilter::LowPass;
    // Web Audio defines LP/HP Q in dB; the worklets' hand-coded Butterworth stages use linear Q.
    const double Q = bPass && Spec.bWebQ ? std::pow(10.0, Spec.Q / 20.0) : Spec.Q;
    const double Alpha = S / (2 * Q);
    const double G = std::pow(10.0, Spec.Db / 40.0);
    double A0 = 1 + Alpha;
    A1 = -2 * C;
    A2 = 1 - Alpha;
    switch (Spec.Type)
    {
    case EFilter::HighPass:
        B0 = B2 = (1 + C) / 2;
        B1 = -(1 + C);
        break;
    case EFilter::LowPass:
        B0 = B2 = (1 - C) / 2;
        B1 = 1 - C;
        break;
    case EFilter::BandPass:
        B0 = Alpha; B1 = 0; B2 = -Alpha;
        break;
    case EFilter::Peak:
        B0 = 1 + Alpha * G; B1 = -2 * C; B2 = 1 - Alpha * G;
        A0 = 1 + Alpha / G; A2 = 1 - Alpha / G;
        break;
    case EFilter::LowShelf:
    case EFilter::HighShelf:
        {
            // Web Audio shelves use slope S=1, independent of Q.
            const double SqrtTerm = std::sqrt(2 * G) * S;
            const double Plus = G + 1, Minus = G - 1;
            const double Sign = Spec.Type == EFilter::LowShelf ? -1.0 : 1.0;
            B0 = G * (Plus + Sign * Minus * C + SqrtTerm);
            B1 = -2 * Sign * G * (Minus + Sign * Plus * C);
            B2 = G * (Plus + Sign * Minus * C - SqrtTerm);
            A0 = Plus - Sign * Minus * C + SqrtTerm;
            A1 = 2 * Sign * (Minus - Sign * Plus * C);
            A2 = Plus - Sign * Minus * C - SqrtTerm;
        }
        break;
    }
    B0 /= A0; B1 /= A0; B2 /= A0; A1 /= A0; A2 /= A0;
    Z1[0] = Z1[1] = Z2[0] = Z2[1] = 0;
}

float FBiquad::Run(float X, int32 Channel)
{
    const double Y = B0 * X + Z1[Channel];
    Z1[Channel] = B1 * X - A1 * Y + Z2[Channel];
    Z2[Channel] = B2 * X - A2 * Y;
    return float(Y);
}

TUniquePtr<FSourceEffectConvolutionReverb> MakeConvolution(TArray<float>&& Samples)
{
    check(IsInGameThread());
    // src/audio/graph.js:698-722, src/audio/impulse.js:480-512. Web normalize=false.
    // UE 5.8.4 does not export ~FConvolutionReverb from its editor DLL.
    // The exported source-effect wrapper owns it inside Synthesis. True stereo
    // uses IR[0/1] from L and IR[2/3] from R (EffectConvolutionReverb.cpp:190-204).
    auto* Preset = NewObject<USourceEffectConvolutionReverbPreset>();
    auto* IR = NewObject<UAudioImpulseResponse>(Preset);
    IR->ImpulseResponse = MoveTemp(Samples);
    IR->SampleRate = PlaybackRate;
    IR->NumChannels = 4;
    IR->bTrueStereo = true;
    IR->NormalizationVolumeDb = 0.f; // The plugin converts to linear NormalizationVolume = 1.
    Preset->ImpulseResponse = IR;
    Preset->BlockSize = ESubmixEffectConvolutionReverbBlockSize::BlockSize256;
    Preset->bEnableHardwareAcceleration = false;

    FSourceEffectConvolutionReverbSettings Settings;
    Settings.NormalizationVolumeDb = 0.f;
    Settings.WetVolumeDb = 0.f;
    Settings.DryVolumeDb = -96.f; // Below the engine's dry mixing cutoff.
    Preset->SetSettings(Settings);

    // The native effect copies IR data from the preset in its constructor.
    return MakeUnique<FSourceEffectConvolutionReverb>(Preset);
}

void InitConvolution(FSourceEffectConvolutionReverb& Effect)
{
    FSoundEffectSourceInitData Init;
    Init.NumSourceChannels = 2;
    Init.SampleRate = PlaybackRate;
    Effect.Init(Init);
}

void ProcessConvolution(FSourceEffectConvolutionReverb& Effect, float* Input, float* Output, int32 Frames)
{
    FSoundEffectSourceInputData Block;
    Block.InputSourceEffectBufferPtr = Input;
    Block.NumSamples = 2 * Frames;
    Effect.ProcessAudio(Block, Output);
}

// src/audio/graph.js:994-998, src/audio/venuerooms.js:126-138,174-181.
float WetGain(float Percent, bool bLive)
{
    return DbGain(FMath::Max(-40.0, 6.313061 + .24 * (FMath::Clamp(Percent, 0.f, 100.f) - 62) - (bLive ? 1.4 : 0.0)));
}

FDomeDsp::FDomeDsp(TUniquePtr<FSourceEffectConvolutionReverb> InReverb, bool bInLive)
    : Reverb(MoveTemp(InReverb)), CurrentWet(WetGain(62, bInLive)), bLive(bInLive)
{
    for (int32 I = 0; I < int32(EEq::Count); ++I) Filters[I].Init(Specs[I]);
    LimiterLow2.Init(Specs[int32(EEq::LimiterLow)]);
    LimiterHigh2.Init(Specs[int32(EEq::LimiterHigh)]);
    if (bLive) CrowdLift = MakeUnique<FCrowdLift>();
    ProcessConvolution(*Reverb, Send, Wet, ConvolutionFrames);
}

FDomeDsp::~FDomeDsp() = default;

float FDomeDsp::FTransient::Process(FStereo X, double Amount)
{
    // public/transient-processor.js:32-46,73-105.
    const double Peak = X.Peak();
    Fast = Envelope(Fast, Peak, FastAttack, FastRelease);
    Slow = Envelope(Slow, Peak, SlowAttack, SlowRelease);
    const double Excess = Slow > 1.e-7 ? FMath::Max(0.0, Fast / Slow - 1) : 0.0;
    Gain = Envelope(Gain, FMath::Min(2.0, Amount * Excess), TransientGlide, TransientGlide);
    return float(Gain);
}

float FDomeDsp::Anchor(FStereo X)
{
    // src/audio/graph.js:584-635, public/vocal-anchor-processor.js:52-79,105-145.
    const float Voice = Eq(EEq::Anchor).Run(X.Mid());
    const FStereo Ref = Eq(EEq::AnchorHigh).Run(Eq(EEq::AnchorLow).Run(X));
    EnvV = Envelope(EnvV, FMath::Abs(Voice), AnchorAttack, AnchorRelease);
    EnvP = Envelope(EnvP, Ref.Peak(), AnchorAttack, AnchorRelease);
    PeakV = FMath::Max(EnvV, PeakV * AnchorPeak);
    if (EnvV > PeakV * .12 && EnvP > 1.e-5)
    {
        const double Ratio = EnvV / (EnvP + 1.e-9);
        NormV = Envelope(NormV, Ratio, AnchorNorm, AnchorNorm);
        Primed = FMath::Min(1.0, Primed + 1.0 / (8 * PlaybackRate));
        const double Want = Ratio > 1.e-9 ? FMath::Clamp(NormV / Ratio - 1, 0.0, .63) : 0.0;
        AnchorGain = Envelope(AnchorGain, Want * Primed, AnchorUp, AnchorDown);
    }
    return Voice * float(AnchorGain);
}

FStereo FDomeDsp::Programme(FStereo Input, FStereo& Crowd)
{
    // src/audio/graph.js:392-441,451-534. Crowd splits before the air shelves.
    const FStereo In = Eq(EEq::Input).Run(Input * InputTrim);
    if (CrowdLift)
    {
        const float Side = In.Side();
        const float Lift = Eq(EEq::CrowdHigh).Run(Eq(EEq::CrowdLow).Run(Side));
        Crowd = CrowdLift->Process(Lift, Eq(EEq::CrowdDetect).Run(Side, 0), Eq(EEq::CrowdDetect).Run(In.Mid(), 1));
    }

    const FStereo Air = Eq(EEq::Air10).Run(Eq(EEq::Air4).Run(In));
    FStereo X = Air;
    constexpr EEq Bands[] = {EEq::Kick, EEq::Snare, EEq::Attack};
    constexpr double Amount[] = {1.5, 1.3, 1.35};
    constexpr float Return[] = {1, .9f, .8f};
    for (int32 Band = 0; Band < 3; ++Band)
    {
        const FStereo Signal = Eq(Bands[Band]).Run(Air);
        X = X + Signal * (Transients[Band].Process(Signal, Amount[Band]) * Return[Band]);
    }

    const float Lift = Anchor(X);
    X = X + FStereo{Lift, Lift};
    const float Mid = X.Mid();
    const float Bright = Eq(EEq::Bright).Run(Mid) * BrightGain;
    const float Voice = bLive ? Eq(EEq::LiveVoice).Run(Mid) * LiveVoiceGain : 0;
    return X + FStereo{Bright + Voice, Bright + Voice};
}

FStereo FDomeDsp::Glue(FStereo X)
{
    // public/glue-processor.js:98-155; src/audio/graph.js:745-773.
    constexpr double Threshold = -13.8, Slope = 1 - 1.0 / 1.44;
    constexpr double Makeup = (-6 - Threshold) * Slope;
    const double Peak = Eq(EEq::GlueDetect).Run(X).Peak();
    GlueDb = Envelope(GlueDb, Peak > 1.e-7 ? 20 * std::log10(Peak) : -140, GlueAttack, GlueRelease);
    const double Over = GlueDb - Threshold;
    const double Knee = FMath::Max(0.0, Over + 6);
    const double Reduction = Over >= 6 ? Over * Slope : Slope * Knee * Knee / 24;
    return X * DbGain(Makeup - Reduction);
}

void FDomeDsp::FHalfBand::Push(FStereo X)
{
    Pos = (Pos + 1) & (Size - 1);
    History[Pos] = X;
}

FStereo FDomeDsp::FHalfBand::Filter() const
{
    FStereo X = History[(Pos - Center) & (Size - 1)] * .5f;
    for (int32 I = 0; I < Center; I += 2)
    {
        const FStereo Pair = History[(Pos - I) & (Size - 1)] + History[(Pos - (2 * Center - I)) & (Size - 1)];
        X = X + Pair * float(HalfBand.Taps[I]);
    }
    return X;
}

void FDomeDsp::FHalfBand::Upsample(FStereo X, FStereo (&Out)[2])
{
    Push(X);
    Out[0] = Filter() * 2;
    Push({});
    Out[1] = History[(Pos - Center) & (Size - 1)];
}

FStereo FDomeDsp::FHalfBand::Downsample(FStereo Even, FStereo Odd)
{
    Push(Even);
    const FStereo X = Filter();
    Push(Odd);
    return X;
}

FStereo FDomeDsp::Saturate(FStereo X)
{
    // src/audio/graph.js:248-264,745-770. The WaveShaper clamps its input to [-1,1].
    FStereo Twice[2];
    Up1.Upsample(X, Twice);
    const auto Shape = [](float V) { return 4.f * std::tanh(.25f * FMath::Clamp(V, -6.f, 6.f)); };
    for (FStereo& Sample : Twice)
    {
        FStereo Four[2];
        Up2.Upsample(Sample, Four);
        for (FStereo& V : Four) V = {Shape(V.L), Shape(V.R)};
        Sample = Down2.Downsample(Four[0], Four[1]);
    }
    return Down1.Downsample(Twice[0], Twice[1]);
}

float FDomeDsp::FBand::Step(float Peak)
{
    // public/limiter-processor.js:79-116.
    static const double Decay = std::exp(-1.0 / (.7 * Lookahead));
    static const double Attack = std::exp(-1.0 / (.5 * Lookahead));
    static const double Release = Smoothing(.12);
    Hold = FMath::Max(Hold * Decay, double(Peak));
    const double Target = Hold > LimitThreshold ? LimitThreshold / Hold : 1.0;
    Gain = Envelope(Gain, Target, Release, Attack);
    return float(Gain);
}

FStereo FDomeDsp::Limit(FStereo X)
{
    // public/limiter-processor.js:133-146,208-246. Two linked LR4 bands.
    X = {FMath::Clamp(X.L, -8.f, 8.f), FMath::Clamp(X.R, -8.f, 8.f)};
    const FStereo L = LimiterLow2.Run(Eq(EEq::LimiterLow).Run(X));
    const FStereo H = LimiterHigh2.Run(Eq(EEq::LimiterHigh).Run(X));
    LowDelay[DelayPos] = L;
    HighDelay[DelayPos] = H;
    DelayPos = (DelayPos + 1) % Lookahead;
    const FStereo Y = LowDelay[DelayPos] * Low.Step(L.Peak()) + HighDelay[DelayPos] * High.Step(H.Peak());
    return {SoftLimit(Y.L), SoftLimit(Y.R)};
}

double FDomeDsp::DirectDelaySeconds()
{
    return (Lookahead - 1 + 2 * FHalfBand::Center * (.5 + .25)) / double(PlaybackRate);
}

void FDomeDsp::Process(float* Samples, int32 Frames, float WetPercent, float Volume)
{
    check(Frames <= RenderFrames);
    for (int32 I = 0; I < Frames; ++I)
    {
        FStereo Crowd;
        const FStereo X = Programme({Samples[I * 2], Samples[I * 2 + 1]}, Crowd);
        // src/audio/graph.js:536-582,647-730,877-889. Dry remains unity.
        const FStereo Dry = Eq(EEq::DryLow).Run(FStereo::FromMS(X.Mid(), Eq(EEq::DrySide).Run(X.Side())));
        const FStereo Mapped = FStereo::FromMS(Eq(EEq::WetMid).Run(X.Mid()), X.Side());
        const FStereo ToWet = Eq(EEq::WetHigh).Run(Eq(EEq::WetMud).Run(Eq(EEq::WetLow).Run(Mapped)));
        Send[2 * I] = ToWet.L; Send[2 * I + 1] = ToWet.R;
        const FStereo DryAndCrowd = Dry + Crowd;
        Samples[2 * I] = DryAndCrowd.L; Samples[2 * I + 1] = DryAndCrowd.R;
    }

    ProcessConvolution(*Reverb, Send, Wet, Frames);
    const float TargetWet = WetGain(WetPercent, bLive);
    if (!bMixPrimed)
    {
        CurrentWet = TargetWet;
        CurrentVolume = Volume;
        bMixPrimed = true;
    }
    const float MixGain = bLive ? LiveBusGain : 1.f;
    for (int32 I = 0; I < Frames; ++I)
    {
        // src/audio/engine.js:718-738, src/audio/graph.js:724-795.
        CurrentWet = FMath::Lerp(TargetWet, CurrentWet, float(Smooth20ms));
        CurrentVolume = FMath::Lerp(Volume, CurrentVolume, float(Smooth20ms));
        const FStereo Mix = (FStereo{Samples[I * 2], Samples[I * 2 + 1]} + FStereo{Wet[I * 2], Wet[I * 2 + 1]} * CurrentWet) * MixGain;
        const FStereo EQ = Eq(EEq::BusSub).Run(Eq(EEq::BusLow).Run(Mix));
        const FStereo Out = Limit(Saturate(Glue(EQ)) * (OutputGain * CurrentVolume));
        Samples[2 * I] = Out.L; Samples[2 * I + 1] = Out.R;
    }
}
}
