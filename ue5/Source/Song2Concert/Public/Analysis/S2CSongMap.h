#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "S2CSongMap.generated.h"

/** Section entry matching src/three/songmap.js sections[] (songmap.js:768, 806-814). */
USTRUCT(BlueprintType)
struct SONG2CONCERT_API FS2CSongSection
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	float Start = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	float End = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	int32 Bar = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	int32 Bars = 0;

	/** Detailed structural role ("intro", "verse", "pre", "chorus", "post", "interlude", "dance", "bridge", "solo", "break", "outro"). Matches web role. */
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	FString Kind;

	/** Alias for Kind (matches JS section.role property name). */
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	FString Role;

	/** 4-state lighting role mapped via songmap.js:758 LIGHT ("break", "verse", "pre", "chorus"). */
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	FString Light;

	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	int32 Group = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	float Energy = 0.5f;

	/** True only on the last chorus section (songmap.js:814 section.final). */
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	bool bFinal = false;

	/** False on the short/empty fallback section where bar/bars are omitted (songmap.js:768). */
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	bool bHasBarRange = true;
};

/** Full song structure map matching src/three/songmap.js analyzeSong() + src/songMap.js waveformPeaks(). */
USTRUCT(BlueprintType)
struct SONG2CONCERT_API FS2CSongMap
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	int32 Version = 1;

	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	float Duration = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	float Bpm = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	TArray<float> Beats;

	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	TArray<float> Downbeats;

	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	TArray<float> Kicks;

	/** Normalized per-beat loudness 0..1 (songmap.js:829-843). */
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	TArray<float> Energy;

	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	TArray<FS2CSongSection> Sections;

	/** 1024-bin peak waveform outline (src/songMap.js:45-60). */
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert|Analysis")
	TArray<float> Peaks;
};

UCLASS()
class SONG2CONCERT_API US2CSongMapLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Port of src/three/songmap.js analyzeSong(x, sr) + src/songMap.js waveformPeaks(x, 1024). */
	UFUNCTION(BlueprintCallable, Category = "Song2Concert|Analysis")
	static void AnalyzeSong(const TArray<float>& Mono, int32 SampleRate, FS2CSongMap& Out);

	/** Port of src/three/songmap.js:758 LIGHT lookup ("break" / "verse" / "pre" / "chorus"). */
	UFUNCTION(BlueprintPure, Category = "Song2Concert|Analysis")
	static FString GetLightStateForRole(const FString& RoleOrKind);

	/** Returns the full LIGHT role-to-rig-state table from src/three/songmap.js:758. */
	UFUNCTION(BlueprintPure, Category = "Song2Concert|Analysis")
	static TMap<FString, FString> GetLightRoleMapping();

	/** Standalone port of src/songMap.js:45-60 waveformPeaks(pcm, slices = 1024). */
	UFUNCTION(BlueprintCallable, Category = "Song2Concert|Analysis")
	static void ComputeWaveformPeaks(const TArray<float>& Mono, TArray<float>& OutPeaks, int32 NumSlices = 1024);
};
