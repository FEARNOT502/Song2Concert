#pragma once

#include "CoreMinimal.h"

namespace S2CAudio
{
constexpr int32 PlaybackRate = 48000;
constexpr int32 AnalysisRate = 22050;

struct FTrack
{
    TArray<float> Stereo;
    TArray<float> Mono;
    bool bLive = false;

    int64 NumFrames() const { return Stereo.Num() / 2; }
    double Duration() const { return double(NumFrames()) / PlaybackRate; }
};

bool DecodeTrack(const FString& Path, FTrack& Out, FString& Error);
bool DecodeImpulse(const FString& Path, TArray<float>& Out, FString& Error);
TArray<float> Resample(TArrayView<const float> Samples, int32 Channels, int32 From, int32 To);
}
