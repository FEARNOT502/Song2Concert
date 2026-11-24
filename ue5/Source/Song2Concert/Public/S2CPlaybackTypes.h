#pragma once

// Contract between the audio player (Audio/, Codex) and the show (Show/, Claude Code).
// The show only reads this; the audio side fills it. Change it only by agreement.

#include "CoreMinimal.h"
#include "S2CPlaybackTypes.generated.h"

USTRUCT(BlueprintType)
struct SONG2CONCERT_API FS2CPlaybackState
{
	GENERATED_BODY()

	/** Position of the sound now reaching the listener, seconds from the start of the song
	 *  (output latency already subtracted). Advances smoothly between audio blocks. */
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") double SongTimeSeconds = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") double DurationSeconds = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") bool bPlaying = false;

	/** Increments on every seek or new file, so followers can re-sync instead of easing. */
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") int32 SeekEpoch = 0;

	/** Absolute path of the loaded file; empty when nothing is loaded. */
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") FString FilePath;
};