#pragma once

#include "S2CDomeDsp.h"

namespace S2CAudio
{
class FCrowdLift
{
public:
    FCrowdLift();
    FStereo Process(float Lift, float Side, float Mid);

private:
    static constexpr int32 Size = 1024;
    static constexpr int32 Bins = Size / 2 + 1;
    static constexpr int32 Hop = Size / 4;
    struct FAllPass
    {
        TArray<float> Delay;
        int32 Pos = 0;
        float Step(float X);
    };

    void Transform(bool bInverse);
    void Frame();

    int32 Reverse[Size]{}, RingPos = 0, OlaPos = 0, HopPos = 0;
    double Cos[Size / 2]{}, Sin[Size / 2]{}, Window[Size]{};
    double Real[Size]{}, Imag[Size]{}, Ola[Size]{};
    double Mag[Bins]{}, Note[Bins]{}, HF[Bins]{};
    float Ring[Size]{};
    FAllPass Left[3], Right[3];
    double EnvS = 0, EnvM = 0, Audience = 0, Gain = 0;
    bool bIdle = true;
};
}
