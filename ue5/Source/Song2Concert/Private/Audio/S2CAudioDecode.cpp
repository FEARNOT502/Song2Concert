#include "S2CAudioDecode.h"

#include "Internationalization/Regex.h"
#include "Misc/Paths.h"
#include <cmath>

THIRD_PARTY_INCLUDES_START
#define DR_FLAC_IMPLEMENTATION
#include "dr_libs/dr_flac.h"
#define DR_WAV_IMPLEMENTATION
#include "dr_libs/dr_wav.h"
THIRD_PARTY_INCLUDES_END

namespace S2CAudio
{
namespace
{
struct FDecoded
{
    TArray<float> Samples;
    int32 Rate = 0;
    int32 Channels = 0;
    FString Title;
    FString Album;
};

bool Matches(const FString& Text, const TCHAR* Pattern)
{
    FRegexMatcher Matcher(FRegexPattern(Pattern), Text);
    return Matcher.FindNext();
}

// src/audio/live.js:25-46. Song title and filename use the narrower rules.
bool DetectLive(const FString& Title, const FString& Name, const FString& Album)
{
    const TCHAR* TitleMarks = TEXT("(?i)[(\\[\\-–—~:|/]\\s*live\\b|\\blive\\s+(?:(?:at|in|from|on)\\b|@)|\\b(?:unplugged|in concert)\\b|ライブ|라이브|실황");
    const TCHAR* AlbumMarks = TEXT("(?i)\\blive\\b|\\b(?:tour|concert)\\b.*\\b(?:in|at|live|encore|final)\\b|\\b(?:in|at|live|encore|final)\\b.*\\b(?:tour|concert)\\b|ライブ|コンサート|라이브|콘서트|실황");
    return Matches(Title, TitleMarks) || Matches(Name, TitleMarks) || Matches(Album, AlbumMarks);
}

void ReadFlacMetadata(void* User, drflac_metadata* Meta)
{
    if (Meta->type != DRFLAC_METADATA_BLOCK_TYPE_VORBIS_COMMENT) return;
    auto& Decoded = *static_cast<FDecoded*>(User);
    drflac_vorbis_comment_iterator Iterator;
    drflac_init_vorbis_comment_iterator(&Iterator, Meta->data.vorbis_comment.commentCount, Meta->data.vorbis_comment.pComments);
    drflac_uint32 Length = 0;
    while (const char* Comment = drflac_next_vorbis_comment(&Iterator, &Length))
    {
        if (Length > 65536) continue;
        const FUTF8ToTCHAR Converted(Comment, int32(Length));
        const FString Value(Converted.Length(), Converted.Get());
        if (Value.StartsWith(TEXT("TITLE="))) Decoded.Title = Value.Mid(6);
        if (Value.StartsWith(TEXT("ALBUM="))) Decoded.Album = Value.Mid(6);
    }
}

template <typename Read>
bool ReadSamples(FDecoded& Decoded, uint64 Frames, uint32 Rate, uint32 Channels,
    uint32 Bits, bool bImpulse, Read&& ReadFrames)
{
    const bool bSupported = bImpulse
        ? Rate == PlaybackRate && Channels == 4 && Frames == 240000 && Bits == 32
        : Rate >= 44100 && Rate <= 192000 && (Channels == 1 || Channels == 2)
            && (Bits == 16 || Bits == 24 || Bits == 32);
    if (!bSupported) return false;

    // Bound all 32-bit TArray indices, including a possible expanded stereo output.
    const uint64 MaxFrames = FMath::Min(uint64(MAX_int32) / Channels,
        uint64(MAX_int32 / 2 - 1) * Rate / PlaybackRate);
    if (Frames > MaxFrames) return false;

    Decoded.Rate = int32(Rate);
    Decoded.Channels = int32(Channels);
    constexpr int32 ChunkFrames = 8192;
    TArray<float> Chunk;
    Chunk.SetNumUninitialized(ChunkFrames * Channels);
    uint64 Total = 0;
    while (Frames == 0 || Total < Frames)
    {
        const uint64 Requested = Frames == 0 ? ChunkFrames : FMath::Min<uint64>(ChunkFrames, Frames - Total);
        const uint64 Read = ReadFrames(Requested, Chunk.GetData());
        if (Read == 0) break;
        Total += Read;
        if (Total > MaxFrames) return false;
        const int32 Count = int32(Read * Channels);
        for (int32 I = 0; I < Count; ++I)
        {
            float& Sample = Chunk[I];
            Sample = FMath::IsFinite(Sample) ? FMath::Clamp(Sample, -8.f, 8.f) : 0.f;
        }
        Decoded.Samples.Append(Chunk.GetData(), Count);
    }
    if (Total == 0 || (Frames != 0 && Total != Frames)) return false;
    return true;
}

bool Decode(const FString& Path, bool bImpulse, FDecoded& Decoded, FString& Error)
{
#if PLATFORM_WINDOWS
    const FString Extension = FPaths::GetExtension(Path).ToLower();
    bool bOk = false;
    if (Extension == TEXT("wav"))
    {
        drwav Wav{};
        if (bImpulse ? drwav_init_file_w(&Wav, *Path, nullptr) : drwav_init_file_with_metadata_w(&Wav, *Path, 0, nullptr))
        {
            const bool bLinear = Wav.translatedFormatTag == DR_WAVE_FORMAT_PCM
                || Wav.translatedFormatTag == DR_WAVE_FORMAT_IEEE_FLOAT;
            if (bLinear)
            {
                bOk = ReadSamples(Decoded, Wav.totalPCMFrameCount, Wav.sampleRate, Wav.channels, Wav.bitsPerSample,
                    bImpulse, [&Wav](uint64 Frames, float* Dest) { return drwav_read_pcm_frames_f32(&Wav, Frames, Dest); });
            }
            // src/audio/metadata.js:244-253. RIFF LIST/INFO track title and album.
            for (uint32 I = 0; bOk && I < Wav.metadataCount; ++I)
            {
                const drwav_metadata& Meta = Wav.pMetadata[I];
                if (Meta.type == drwav_metadata_type_list_info_title || Meta.type == drwav_metadata_type_list_info_album)
                {
                    const auto& Info = Meta.data.infoText;
                    if (!Info.pString || Info.stringLength > 65536) continue;
                    const FUTF8ToTCHAR Converted(Info.pString, int32(Info.stringLength));
                    FString& Value = Meta.type == drwav_metadata_type_list_info_title ? Decoded.Title : Decoded.Album;
                    Value = FString(Converted.Length(), Converted.Get());
                }
            }
            drwav_uninit(&Wav);
        }
    }
    else if (!bImpulse && Extension == TEXT("flac"))
    {
        if (drflac* Flac = drflac_open_file_with_metadata_w(*Path, ReadFlacMetadata, &Decoded, nullptr))
        {
            bOk = ReadSamples(Decoded, Flac->totalPCMFrameCount, Flac->sampleRate, Flac->channels, Flac->bitsPerSample,
                false, [Flac](uint64 Frames, float* Dest) { return drflac_read_pcm_frames_f32(Flac, Frames, Dest); });
            drflac_close(Flac);
        }
    }
    if (bOk) return true;

    Error = bImpulse
        ? FString::Printf(TEXT("Expected a 48 kHz four-channel 5-second Tokyo Dome IR: %s"), *Path)
        : FString::Printf(TEXT("Cannot decode FLAC/WAV (mono or stereo, 16/24/32-bit, 44.1–192 kHz): %s"), *Path);
#else
    Error = TEXT("Local audio decoding is currently available on Windows.");
#endif
    return false;
}
}

// src/audio/engine.js:504-533 and src/songMap.js:62-87. A symmetric, phase-table
// Blackman-windowed sinc evaluates source positions directly with no group delay.
TArray<float> Resample(TArrayView<const float> Samples, int32 Channels, int32 From, int32 To)
{
    TArray<float> Out;
    if (From == To)
    {
        Out.Append(Samples.GetData(), Samples.Num());
        return Out;
    }

    constexpr int32 PhaseCount = 512;
    const double Ratio = double(To) / From;
    const double Cutoff = .90 * FMath::Min(1.0, Ratio);
    const int32 Half = FMath::CeilToInt(24.0 / FMath::Min(1.0, Ratio));
    const int32 Taps = 2 * Half;
    TArray<float> Table;
    Table.SetNumUninitialized(PhaseCount * Taps);
    for (int32 Phase = 0; Phase < PhaseCount; ++Phase)
    {
        double Sum = 0;
        float* Row = Table.GetData() + Phase * Taps;
        for (int32 Tap = 0; Tap < Taps; ++Tap)
        {
            const double Distance = Tap + 1 - Half - double(Phase) / PhaseCount;
            const double X = UE_DOUBLE_PI * Cutoff * Distance;
            const double W = UE_DOUBLE_PI * Distance / Half;
            const double Window = .42 + .5 * std::cos(W) + .08 * std::cos(2 * W);
            Row[Tap] = float(Cutoff * (FMath::Abs(X) < 1.e-12 ? 1.0 : std::sin(X) / X) * Window);
            Sum += Row[Tap];
        }
        for (int32 Tap = 0; Tap < Taps; ++Tap) Row[Tap] /= float(Sum);
    }

    const int32 Frames = Samples.Num() / Channels;
    const int32 OutFrames = FMath::Max(1, FMath::RoundToInt(Frames * Ratio));
    Out.SetNumUninitialized(OutFrames * Channels);
    for (int32 Frame = 0; Frame < OutFrames; ++Frame)
    {
        const int64 Position = (int64(Frame) * From * PhaseCount + To / 2) / To;
        const float* Row = Table.GetData() + (Position % PhaseCount) * Taps;
        const int32 First = int32(Position / PhaseCount) + 1 - Half;
        const int32 Begin = FMath::Max(0, -First);
        const int32 End = FMath::Min(Taps, Frames - First);
        for (int32 Channel = 0; Channel < Channels; ++Channel)
        {
            float Sum = 0;
            for (int32 Tap = Begin; Tap < End; ++Tap)
            {
                Sum += Samples[(First + Tap) * Channels + Channel] * Row[Tap];
            }
            Out[Frame * Channels + Channel] = Sum;
        }
    }
    return Out;
}

bool DecodeTrack(const FString& Path, FTrack& Out, FString& Error)
{
    FDecoded Decoded;
    if (!Decode(Path, false, Decoded, Error)) return false;

    Out.bLive = DetectLive(Decoded.Title, FPaths::GetBaseFilename(Path), Decoded.Album);
    TArray<float> Mono;
    if (Decoded.Channels == 1)
    {
        TArray<float> Playback = Resample(Decoded.Samples, 1, Decoded.Rate, PlaybackRate);
        Out.Stereo.SetNumUninitialized(2 * Playback.Num());
        for (int32 I = 0; I < Playback.Num(); ++I) Out.Stereo[2 * I] = Out.Stereo[2 * I + 1] = Playback[I];
        Mono = MoveTemp(Decoded.Samples);
    }
    else
    {
        Mono.SetNumUninitialized(Decoded.Samples.Num() / 2);
        for (int32 I = 0; I < Mono.Num(); ++I)
        {
            Mono[I] = .5f * (Decoded.Samples[2 * I] + Decoded.Samples[2 * I + 1]);
        }
        Out.Stereo = Decoded.Rate == PlaybackRate
            ? MoveTemp(Decoded.Samples) : Resample(Decoded.Samples, 2, Decoded.Rate, PlaybackRate);
        Decoded.Samples.Empty();
    }
    Out.Mono = Resample(Mono, 1, Decoded.Rate, AnalysisRate);
    return true;
}

bool DecodeImpulse(const FString& Path, TArray<float>& Out, FString& Error)
{
    FDecoded Decoded;
    if (!Decode(Path, true, Decoded, Error)) return false;
    Out = MoveTemp(Decoded.Samples);
    return true;
}
}
