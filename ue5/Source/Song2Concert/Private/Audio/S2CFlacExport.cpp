#include "S2CFlacExport.h"

#include "HAL/PlatformFileManager.h"
#include "Misc/Paths.h"

THIRD_PARTY_INCLUDES_START
#include "include/stream_encoder.h"
THIRD_PARTY_INCLUDES_END

namespace S2CAudio
{
namespace
{
    // libFLAC's stream callbacks over a platform file handle (FLAC__stream_encoder_init_file opens with fopen,
    // which takes the path in the ANSI code page)
    FLAC__StreamEncoderWriteStatus WriteTo(const FLAC__StreamEncoder*, const FLAC__byte Buffer[], size_t Bytes, uint32_t, uint32_t, void* User)
    {
        return static_cast<IFileHandle*>(User)->Write(Buffer, int64(Bytes)) ? FLAC__STREAM_ENCODER_WRITE_STATUS_OK : FLAC__STREAM_ENCODER_WRITE_STATUS_FATAL_ERROR;
    }
    FLAC__StreamEncoderSeekStatus SeekTo(const FLAC__StreamEncoder*, FLAC__uint64 Offset, void* User)
    {
        return static_cast<IFileHandle*>(User)->Seek(int64(Offset)) ? FLAC__STREAM_ENCODER_SEEK_STATUS_OK : FLAC__STREAM_ENCODER_SEEK_STATUS_ERROR;
    }
    FLAC__StreamEncoderTellStatus TellOf(const FLAC__StreamEncoder*, FLAC__uint64* Offset, void* User)
    {
        *Offset = FLAC__uint64(static_cast<IFileHandle*>(User)->Tell());
        return FLAC__STREAM_ENCODER_TELL_STATUS_OK;
    }
}

bool EncodeFlac(const FString& Path, int32 SampleRate, int32 Bits, int64 TotalFrames,
    TFunctionRef<int32(float* Out, int32 Frames)> Pull, TFunctionRef<void(float)> Progress, FString& Error)
{
    Bits = Bits == 16 ? 16 : 24;
    IPlatformFile& Files = FPlatformFileManager::Get().GetPlatformFile();
    Files.CreateDirectoryTree(*FPaths::GetPath(Path));
    TUniquePtr<IFileHandle> File(Files.OpenWrite(*Path));
    if (!File) { Error = FString::Printf(TEXT("Cannot write %s"), *Path); return false; }

    FLAC__StreamEncoder* Encoder = FLAC__stream_encoder_new();
    if (!Encoder) { Error = TEXT("The FLAC encoder could not start."); return false; }
    FLAC__stream_encoder_set_channels(Encoder, 2);
    FLAC__stream_encoder_set_bits_per_sample(Encoder, uint32_t(Bits));
    FLAC__stream_encoder_set_sample_rate(Encoder, uint32_t(SampleRate));
    FLAC__stream_encoder_set_compression_level(Encoder, 5);
    FLAC__stream_encoder_set_total_samples_estimate(Encoder, FLAC__uint64(TotalFrames));
    if (FLAC__stream_encoder_init_stream(Encoder, WriteTo, SeekTo, TellOf, nullptr, File.Get()) != FLAC__STREAM_ENCODER_INIT_STATUS_OK)
    {
        FLAC__stream_encoder_delete(Encoder);
        Error = TEXT("The FLAC encoder could not start.");
        return false;
    }

    // flac.js: in chunks, one buffer reused (a whole song interleaved at once is hundreds of MB)
    constexpr int32 Chunk = 1 << 14;
    TArray<float> Pcm;
    Pcm.SetNumUninitialized(Chunk * 2);
    TArray<FLAC__int32> Ints;
    Ints.SetNumUninitialized(Chunk * 2);
    const float Scale = float((1 << (Bits - 1)) - 1);
    bool bOk = true;
    for (int64 Done = 0; Done < TotalFrames && bOk;)
    {
        const int32 Want = int32(FMath::Min<int64>(Chunk, TotalFrames - Done));
        const int32 Got = FMath::Clamp(Pull(Pcm.GetData(), Want), 0, Want);
        if (Got == 0) break;
        for (int32 I = 0; I < Got * 2; ++I) Ints[I] = FLAC__int32(FMath::RoundToInt(FMath::Clamp(Pcm[I], -1.f, 1.f) * Scale));
        bOk = FLAC__stream_encoder_process_interleaved(Encoder, Ints.GetData(), uint32_t(Got)) != 0;
        Done += Got;
        Progress(float(double(Done) / double(FMath::Max<int64>(TotalFrames, 1))));
    }
    if (!bOk) Error = FString::Printf(TEXT("FLAC encoding failed (%s)."), ANSI_TO_TCHAR(FLAC__StreamEncoderStateString[FLAC__stream_encoder_get_state(Encoder)]));
    bOk = FLAC__stream_encoder_finish(Encoder) != 0 && bOk;
    FLAC__stream_encoder_delete(Encoder);
    File.Reset();
    if (!bOk)
    {
        if (Error.IsEmpty()) Error = TEXT("FLAC encoding failed.");
        Files.DeleteFile(*Path);
    }
    return bOk;
}
}
