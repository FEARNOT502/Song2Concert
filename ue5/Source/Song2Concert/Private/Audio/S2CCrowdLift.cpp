#include "S2CCrowdLift.h"
#include "S2CAudioDecode.h"
#include <cmath>

namespace S2CAudio
{
namespace
{
const double Attack = Smoothing(.04), Release = Smoothing(.40), Glide = Smoothing(.25);
const double Rise = Smoothing(1), Fall = Smoothing(.3);

double Ease(double X)
{
    X = FMath::Clamp(X, 0.0, 1.0);
    return X * X * (3 - 2 * X);
}
}

FCrowdLift::FCrowdLift()
{
    // public/crowd-lift-processor.js:75-134,188-220.
    constexpr double LeftMs[] = {1.7, 3.9, 6.1};
    constexpr double RightMs[] = {2.3, 4.7, 7.3};
    for (int32 I = 0; I < 3; ++I)
    {
        Left[I].Delay.SetNumZeroed(FMath::RoundToInt(LeftMs[I] * PlaybackRate / 1000));
        Right[I].Delay.SetNumZeroed(FMath::RoundToInt(RightMs[I] * PlaybackRate / 1000));
    }
    for (int32 I = 0; I < Size; ++I)
    {
        Reverse[I] = I == 0 ? 0 : (Reverse[I / 2] / 2) | ((I & 1) * (Size / 2));
        const double Phase = 2 * UE_DOUBLE_PI * I / Size;
        Window[I] = .5 - .5 * std::cos(Phase);
        if (I < Size / 2) { Cos[I] = std::cos(Phase); Sin[I] = std::sin(Phase); }
    }
    HF[0] = 1;
    for (int32 I = 1; I < Bins; ++I)
    {
        const double Hz = double(I * PlaybackRate) / Size;
        const double T = FMath::Clamp(std::log(Hz / 2000) / std::log(7000.0 / 2000), 0.0, 1.0);
        HF[I] = DbGain(-15 * T);
    }
}

float FCrowdLift::FAllPass::Step(float X)
{
    const float Old = Delay[Pos];
    const float Now = X + .5f * Old;
    Delay[Pos] = Now;
    Pos = (Pos + 1) % Delay.Num();
    return Old - .5f * Now;
}

void FCrowdLift::Transform(bool bInverse)
{
    // public/crowd-lift-processor.js:137-168. Both transforms are unscaled.
    for (int32 I = 0; I < Size; ++I)
    {
        if (Reverse[I] > I) { Swap(Real[I], Real[Reverse[I]]); Swap(Imag[I], Imag[Reverse[I]]); }
    }
    for (int32 Width = 2; Width <= Size; Width *= 2)
    {
        const int32 Half = Width / 2, Step = Size / Width;
        for (int32 Start = 0; Start < Size; Start += Width)
        {
            for (int32 K = 0; K < Half; ++K)
            {
                const int32 A = Start + K, B = A + Half;
                const double Wr = Cos[K * Step], Wi = (bInverse ? 1 : -1) * Sin[K * Step];
                const double R = Wr * Real[B] - Wi * Imag[B], I = Wr * Imag[B] + Wi * Real[B];
                Real[B] = Real[A] - R; Imag[B] = Imag[A] - I;
                Real[A] += R; Imag[A] += I;
            }
        }
    }
}

void FCrowdLift::Frame()
{
    // public/crowd-lift-processor.js:227-290. Separate sustained notes from wide crowd noise.
    constexpr int32 Around = 8, Own = 2;
    for (int32 I = 0; I < Size; ++I)
    {
        Real[I] = Ring[(RingPos + I) & (Size - 1)] * Window[I];
        Imag[I] = 0;
    }
    Transform(false);
    for (int32 K = 0; K < Bins; ++K) Mag[K] = std::sqrt(Real[K] * Real[K] + Imag[K] * Imag[K]);
    constexpr double At = 3.3, At6 = At * At * At * At * At * At;
    for (int32 K = 0; K < Bins; ++K)
    {
        double Near[2 * Around];
        int32 Count = 0;
        for (int32 J = FMath::Max(0, K - Around); J < FMath::Min(Bins, K + Around + 1); ++J)
        {
            if (FMath::Abs(J - K) <= Own) continue;
            const double Value = Mag[J];
            int32 Slot = Count++;
            while (Slot > 0 && Near[Slot - 1] > Value) { Near[Slot] = Near[Slot - 1]; --Slot; }
            Near[Slot] = Value;
        }
        const double Ratio = Mag[K] / (Near[Count / 4] + 1.e-12);
        const double R3 = Ratio * Ratio * Ratio;
        const double R6 = R3 * R3;
        Note[K] = .5 * (Note[K] + R6 / (R6 + At6));
    }

    const double Holding = 1 - Ease((Audience - .7) / .3);
    const double Shaping = 1 - Ease((Audience - .85) / .15);
    const auto AtBin = [this](int32 K) { return K >= 0 && K < Bins ? Note[K] : 0.0; };
    for (int32 K = 0; K < Bins; ++K)
    {
        const double NoteMask = FMath::Max3(AtBin(K), .8 * FMath::Max(AtBin(K - 1), AtBin(K + 1)),
            .5 * FMath::Max(AtBin(K - 2), AtBin(K + 2)));
        const double Keep = (1 - .98 * Holding * NoteMask) * (1 - Shaping * (1 - HF[K]));
        Real[K] *= Keep; Imag[K] *= Keep;
        if (K > 0 && K < Size / 2) { Real[Size - K] *= Keep; Imag[Size - K] *= Keep; }
    }
    Transform(true);
    const double Scale = (1 + .23 * Holding) / (Size * 1.5);
    for (int32 I = 0; I < Size; ++I) Ola[(OlaPos + I) & (Size - 1)] += Real[I] * Window[I] * Scale;
}

FStereo FCrowdLift::Process(float Lift, float Side, float Mid)
{
    // src/audio/graph.js:371-377,486-534; public/crowd-lift-processor.js:294-355.
    EnvS = Envelope(EnvS, FMath::Abs(Side), Attack, Release);
    EnvM = Envelope(EnvM, FMath::Abs(Mid), Attack, Release);
    const double Target = EnvS + EnvM > 1.e-4 ? 4.5 : 0;
    const double Reading = Target > 0 ? FMath::Clamp((EnvS / FMath::Max(EnvM, 1.e-9) - .55) / .45, 0.0, 1.0) : 0.0;
    Audience = Envelope(Audience, Reading, Rise, Fall);
    Gain = Envelope(Gain, Target, Glide, Glide);
    if (Target == 0 && Gain < 1.e-6) Gain = 0;

    Ring[RingPos] = Lift;
    RingPos = (RingPos + 1) & (Size - 1);
    if (++HopPos == Hop)
    {
        HopPos = 0;
        if (Gain > 0 || Target > 0) { bIdle = false; Frame(); }
        else if (!bIdle)
        {
            bIdle = true;
            FMemory::Memzero(Ola);
            FMemory::Memzero(Note);
        }
    }
    float L = float(Ola[OlaPos]), R = L;
    Ola[OlaPos] = 0;
    OlaPos = (OlaPos + 1) & (Size - 1);
    for (int32 I = 0; I < 3; ++I) { L = Left[I].Step(L); R = Right[I].Step(R); }
    return {L * float(Gain), -R * float(Gain)};
}
}
