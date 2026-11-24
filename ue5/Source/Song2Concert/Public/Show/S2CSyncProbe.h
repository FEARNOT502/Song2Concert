#pragma once

// Light/sound sync measurement (-S2CSyncProbe=<dir>): records what Windows actually sends to the default output
// (WASAPI loopback, each packet stamped with its QPC time) and, every frame, the song time the show's lights
// used, on the same clock. ue5/scripts/sync_probe.py cross-correlates the recording against the source file to
// find the song position that was audible at each moment and compares it with the lights' song time.
// Windows only; a no-op elsewhere.

#include "CoreMinimal.h"

namespace S2C
{
	class SONG2CONCERT_API FSyncProbe
	{
	public:
		static TUniquePtr<FSyncProbe> Start(const FString& Directory);
		virtual ~FSyncProbe() = default;
		/** Game thread, once per frame: the song time the lights are drawn from, and the display lead in it. */
		virtual void Frame(double LightSongSeconds, double LeadSeconds, bool bPlaying) = 0;
		/** Stops recording and writes loopback.f32, loopback.json and frames.csv. */
		virtual void Finish() = 0;
	};
}
