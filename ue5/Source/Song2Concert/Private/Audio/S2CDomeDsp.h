#pragma once

#include "CoreMinimal.h"
#include "SourceEffects/SourceEffectConvolutionReverb.h"

namespace S2CAudio
{
constexpr int32 RenderFrames = 1024;
constexpr int32 ConvolutionFrames = 256;

struct FStereo
{
    float L = 0, R = 0;

    FStereo operator+(FStereo Other) const { return {L + Other.L, R + Other.R}; }
    FStereo operator*(float Gain) const { return {L * Gain, R * Gain}; }
    float Mid() const { return .5f * (L + R); }
    float Side() const { return .5f * (L - R); }
    float Peak() const { return FMath::Max(FMath::Abs(L), FMath::Abs(R)); }
    static FStereo FromMS(float M, float S) { return {M + S, M - S}; }
};

enum class EFilter { HighPass, LowPass, BandPass, Peak, LowShelf, HighShelf };
struct FFilterSpec
{
    const TCHAR* Name;
    EFilter Type;
    double Hz, Q, Db = 0;
    bool bWebQ = true;
};

enum class EEq : int32
{
    Input, Air4, Air10, Kick, Snare, Attack, Anchor, AnchorLow, AnchorHigh, Bright, LiveVoice,
    DrySide, DryLow, WetMid, WetLow, WetMud, WetHigh, BusLow, BusSub,
    CrowdLow, CrowdHigh, CrowdDetect, GlueDetect, LimiterLow, LimiterHigh, Count
};
TArrayView<const FFilterSpec> EqSpecs();

class FBiquad
{
public:
    void Init(const FFilterSpec& Spec);
    float Run(float X, int32 Channel = 0);
    FStereo Run(FStereo X) { return {Run(X.L, 0), Run(X.R, 1)}; }
private:
    double B0 = 1, B1 = 0, B2 = 0, A1 = 0, A2 = 0;
    double Z1[2]{}, Z2[2]{};
};

float DbGain(double Db);
double Smoothing(double Seconds);
double Envelope(double State, double Target, double Attack, double Release);

TUniquePtr<FSourceEffectConvolutionReverb> MakeConvolution(TArray<float>&& Samples);
void InitConvolution(FSourceEffectConvolutionReverb& Effect);
void ProcessConvolution(FSourceEffectConvolutionReverb& Effect, float* Input, float* Output, int32 Frames);
float WetGain(float Percent, bool bLive);

class FCrowdLift;
class FDomeDsp
{
public:
    FDomeDsp(TUniquePtr<FSourceEffectConvolutionReverb> InReverb, bool bInLive);
    ~FDomeDsp();
    void Process(float* Interleaved, int32 Frames, float WetPercent, float Volume);
    static double DirectDelaySeconds();

private:
    FStereo Programme(FStereo Input, FStereo& Crowd);
    float Anchor(FStereo X);
    FStereo Glue(FStereo X);
    FStereo Limit(FStereo X);
    FBiquad& Eq(EEq Stage) { return Filters[int32(Stage)]; }

    struct FTransient
    {
        float Process(FStereo X, double Amount);
        double Fast = 0, Slow = 0, Gain = 0;
    };
    struct FBand
    {
        float Step(float Peak);
        double Hold = 0, Gain = 1;
    };

    FBiquad Filters[int32(EEq::Count)];
    FBiquad LimiterLow2, LimiterHigh2;
    FTransient Transients[3];
    TUniquePtr<FSourceEffectConvolutionReverb> Reverb;
    TUniquePtr<FCrowdLift> CrowdLift;
    float Send[2 * RenderFrames]{}, Wet[2 * RenderFrames]{};
    double EnvV = 0, EnvP = 0, NormV = 0, Primed = 0, PeakV = 1.e-6, AnchorGain = 0;
    double GlueDb = -100.0;
    float CurrentWet, CurrentVolume = .85f;
    bool bLive;
    bool bMixPrimed = false;

    static constexpr int32 Lookahead = 96;
    FStereo LowDelay[Lookahead]{}, HighDelay[Lookahead]{};
    int32 DelayPos = 0;
    FBand Low, High;

    // Two symmetrical 2x half-band stages before and after the nonlinearity.
    struct FHalfBand
    {
        static constexpr int32 Size = 32;
        static constexpr int32 Center = 15;
        FStereo History[Size]{};
        int32 Pos = 0;
        void Push(FStereo X);
        FStereo Filter() const;
        void Upsample(FStereo Input, FStereo (&Out)[2]);
        FStereo Downsample(FStereo Even, FStereo Odd);
    };
    FHalfBand Up1, Up2, Down2, Down1;
    FStereo Saturate(FStereo X);
};
}
