#pragma once

#include "CoreMinimal.h"

namespace S2CAudio
{
/**
 * Write interleaved stereo float PCM to a FLAC file (App.jsx handleExport + flac.js: the venue's render as a file).
 * Pull fills up to Frames frames (2 floats each) and returns how many it gave; it is called until TotalFrames.
 * Bits is 16 or 24. The file is written through the platform file layer (any path the OS takes, Korean included).
 * Progress gets 0..1. Runs on any thread; returns false with Error set when the file or the encoder fails.
 */
bool EncodeFlac(const FString& Path, int32 SampleRate, int32 Bits, int64 TotalFrames,
    TFunctionRef<int32(float* Out, int32 Frames)> Pull, TFunctionRef<void(float)> Progress, FString& Error);
}
