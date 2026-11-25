#pragma once

// The FOH lighting desk's right-hand monitor, the fan-light map (web foh-feeds.js fanMap, foh-screens.js): the
// crowd's own light sticks seen from straight above, the stage at the top of the picture, with the stage's outline,
// redrawn ten times a second while the camera is near enough to the desk to read it.
//
// The sticks' colours come from their material (the show's MPC), so the map is a render of them: a scene capture
// that sees only the stick actor, from far overhead through a narrow lens (the stick material sizes each light in
// screen pixels with the perspective projection, as the web's map sizes them with uMapPx). The picture goes to the
// desk monitor's "Fan_map_display" face through the LED screen material.

#include "CoreMinimal.h"

class AActor;
class UMaterialInstanceDynamic;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;

namespace S2C
{
	class SONG2CONCERT_API FFanMap
	{
	public:
		/** Finds the sticks and the monitor in Owner's world and sets up the capture; false if either is missing. */
		bool Init(AActor* Owner);
		/** Redraws when due and the camera is near the desk. */
		void Update(double Time, const FVector& Camera);
		bool IsReady() const { return Capture.IsValid(); }

	private:
		void Present();

		TWeakObjectPtr<USceneCaptureComponent2D> Capture;
		TWeakObjectPtr<UTextureRenderTarget2D> Target, Shot;   // the monitor's picture, the capture it is made from
		TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> Faces;
		TArray<TArray<FVector>> Decks;   // the stage's outline, UE centimetres
		FVector Screen = FVector::ZeroVector;
		FVector Eye = FVector::ZeroVector, Right = FVector::ZeroVector, Up = FVector::ZeroVector;
		float TanHalf = 0.f, Aspect = 4.f / 3.f;
		double Last = -1.0;
		int32 Captures = 0;
	};
}
