#pragma once

// Walking, as the web's walk.js: W A S D across the room at eye height (Shift runs) with the feet on whatever is
// underfoot and the walls in the way; a drag on the scene looks round (all the way round, up and down to straight
// up and down). Starts from the seat's eye and stands up on the first step. Ground and walls are found with line
// traces into the level's own collision; instanced crowds and seats are left out, as the web leaves them out.
// Where the level gives no ground under the eye, it walks at the eye's height without collision.

#include "CoreMinimal.h"

class AActor;
class APlayerController;
class UPrimitiveComponent;
class UWorld;
class UInstancedStaticMeshComponent;

namespace S2C
{
	class SONG2CONCERT_API FWalk
	{
	public:
		/** What the walk passes through: the show's layers (S2C.* actors), the people (P_*), the big repeats (seats,
		 *  rails, gates: walk.js leaves every InstancedMesh out); the stage gear (consoles, amps, risers) it does not. */
		static bool PassesThrough(const AActor* Owner, const UInstancedStaticMeshComponent* Ism);
		/** A new place to stand: Eye in UE centimetres, looking at Target; EyeHeight is the eye above the feet there. */
		void Home(const FVector& Eye, const FVector& Target, float EyeHeight);
		/** One frame: drag to look, keys to walk; moves Camera once the listener has looked or walked. */
		void Update(float Dt, UWorld* World, APlayerController* PC, AActor* Camera, bool bInput);

		/** walk.js seatNear: the seat (an index of the caller's) whose place is within 0.9 m of the feet at about
		 *  the height of the ground they stand on, else -1. */
		TFunction<int32(const FVector& Feet)> SeatNear;
		/** walk.js onSeatChange: the seat underfoot changed while walking or on sitting down (-1: none). */
		TFunction<void(int32 Seat, bool bSitting)> OnSeatChange;
		/** walk.js dblclick → reset(): back to the place the listener came in by. */
		TFunction<void()> OnHome;
		bool IsSitting() const { return bSitting; }

	private:
		bool Ground(UWorld* World, float X, float Y, float Top, float& OutZ) const;
		bool CanStand(UWorld* World, float Dx, float Dy);
		FVector Slide(UWorld* World, FVector Move) const;
		void BuildIgnores(UWorld* World);

		FVector Feet = FVector::ZeroVector;
		float EyeH = 160.f, Yaw = 0.f, Pitch = 0.f, GroundZ = 0.f, Vz = 0.f;
		TOptional<float> SeatedEye;    // the seat's own eye height, kept until the first step
		bool bHome = false, bActive = false, bGrounded = false, bNoGround = false, bDrag = false, bIgnores = false;
		bool bSitting = false;
		float Still = 0.f;          // seconds stood still (walk.js stillSince)
		int32 CurrentSeat = -2;     // -2: not yet asked
		FVector2D DragFrom = FVector2D::ZeroVector, ClickAt = FVector2D::ZeroVector;
		double ClickTime = -1.0, LastBlockLog = -1.0;
		FString Blocked;   // why the last move was refused (the log, for places the walk cannot pass)
		TArray<TWeakObjectPtr<UPrimitiveComponent>> Ignored;
	};
}
