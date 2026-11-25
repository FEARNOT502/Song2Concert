#pragma once

// The FOH desks' other three monitors, drawn live as the web's foh-screens.js draws them:
//   audio, left   (the GLB's "Audio channel display")  the show: the venue, the song (sleeve, title, waveform with
//                 the playhead, time) and what is cued next
//   audio, right  ("Audio routing display")            the room: a real-time analyser over the room's figures
//   light, left   ("Cue stack monitor")                the cue stack, the current and next cue, mode and beat
// (the fan-light map, light right, is S2CFanMap). Each is a canvas on the monitor's own face, redrawn a few times a
// second and only while the camera is within 28 m of the desk.

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"

class AActor;
class UTexture2D;
class UTextureRenderTarget2D;

namespace S2C
{
	struct FVenueInfo;
	struct FSleeve;

	/** What the director knows this frame (stage.js venue.desks.update). */
	struct FFohState
	{
		bool bPlaying = false;
		FString Title, Artist, NextSong;
		const TArray<float>* Peaks = nullptr;     // the song map's waveform outline (1024 bins, 0..1)
		double Position = 0.0, Duration = 0.0;    // song seconds as heard
		int32 Part = -1, NextPart = -1;           // S2C::WebRig::EPart, -1 none
		bool bManual = false;
		double ToNext = -1.0, Beat = 0.0, HitT = 1e9;
		const FVenueInfo* Venue = nullptr;
		const TArray<float>* Pcm = nullptr;       // the decoded song, mono (the analyser reads it at the playhead)
		int32 PcmRate = 0;
	};

	class SONG2CONCERT_API FFohScreens
	{
	public:
		bool Init(AActor* Owner);
		/** The sleeve the walls show (none before a file is loaded). */
		void SetCover(const FSleeve* Sleeve);
		void Update(double Time, const FVector& Camera, const FFohState& State);

	private:
		struct FScreen
		{
			TWeakObjectPtr<UTextureRenderTarget2D> Target;
			FVector Centre = FVector::ZeroVector;
			double Last = -1.0;
			bool IsValid() const { return Target.IsValid(); }
		};
		bool Due(FScreen& S, double Time, double Hz);
		void DrawShow(const FFohState& S);
		void DrawRoom(const FFohState& S);
		void DrawLight(const FFohState& S);
		void ReadRta(const FFohState& S, double Time);

		TWeakObjectPtr<AActor> Owner;
		FScreen Show, Room, Light;
		TStrongObjectPtr<UTexture2D> Cover;
		static constexpr int32 Bands = 30;
		float Level[Bands] = {}, Peak[Bands] = {};
		TArray<float> Smoothed;   // the analyser's bins (WebAudio smoothingTimeConstant)
		double LastRta = 0.0;
		bool bDumped = false;
	};
}
