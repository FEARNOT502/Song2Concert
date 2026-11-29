#include "Show/S2CWalk.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

DEFINE_LOG_CATEGORY_STATIC(LogS2CWalk, Log, All);

namespace
{
	// walk.js WALK, in centimetres
	constexpr float Eye = 171.f;       // standing eye height above the floor (the user's 1.71 m; the web 1.6)
	constexpr float Sit = 120.f;       // seated, above the tread the seat stands on
	constexpr float SitAfter = 3.f;    // seconds stood still in the stands before sitting down
	constexpr float Step = 85.f;       // a step: a stand's row, a stair, a kerb
	constexpr float Drop = 150.f;      // the most that is stepped down
	constexpr float Climb = 150.f;     // the most that is climbed onto, and only onto something broad
	constexpr float Radius = 30.f;     // how close to a wall the eye may come
	constexpr float Speed = 320.f;     // walking; Shift runs
	constexpr float Run = 3.f;
	constexpr float LookRate = .0042f; // radians per pixel of drag at a 60 degree (vertical) field of view
}

void S2C::FWalk::Home(const FVector& EyePos, const FVector& Target, float EyeHeight)
{
	const FVector D = (Target - EyePos).GetSafeNormal();
	Yaw = FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X));
	Pitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(D.Z, -1.f, 1.f)));
	Feet = EyePos - FVector(0, 0, Eye);
	EyeH = Eye;
	SeatedEye = EyePos.Z;
	(void)EyeHeight;
	bHome = true;
	bActive = bGrounded = bNoGround = bDrag = bSitting = false;
	Vz = 0.f;
	Still = 0.f;
	CurrentSeat = -2;
}

void S2C::FWalk::BuildIgnores(UWorld* World)
{
	bIgnores = true;
	Ignored.Reset();
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		TArray<UInstancedStaticMeshComponent*> Isms;
		It->GetComponents(Isms);
		// walk.js collisionGeometry leaves out every InstancedMesh (seats, the crowd, rails and gates, small repeats).
		// The UE export made the stage gear one of these too (the FOH console, amps, risers, speaker stacks), and those
		// the listener should not walk through: left out are the show's own layers (S2C.* actors: beams, flashes, light
		// sticks, the director's moving heads), the people (P_*), and the big repeats (seats, rails, gates).
		for (UInstancedStaticMeshComponent* Ism : Isms) if (PassesThrough(*It, Ism)) Ignored.Add(Ism);
	}
}

bool S2C::FWalk::PassesThrough(const AActor* Owner, const UInstancedStaticMeshComponent* Ism)
{
	if (!Ism) return true;
	if (Owner && Owner->Tags.ContainsByPredicate([](const FName& T) { return T.ToString().StartsWith(TEXT("S2C.")); })) return true;
	const UStaticMesh* Mesh = Ism->GetStaticMesh();
	if (Mesh && Mesh->GetName().StartsWith(TEXT("P_"))) return true;
	return Ism->GetInstanceCount() > 64;
}

bool S2C::FWalk::Ground(UWorld* World, float X, float Y, float Top, float& OutZ) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(S2CWalk), true);
	for (const auto& C : Ignored) if (C.IsValid()) Params.AddIgnoredComponent(C.Get());
	FHitResult Hit;
	if (!World->LineTraceSingleByChannel(Hit, FVector(X, Y, Top), FVector(X, Y, Top - 40000.f), ECC_Visibility, Params)) return false;
	OutZ = float(Hit.ImpactPoint.Z);
	return true;
}

// Can the listener stand a (Dx, Dy) step away? Not over nothing, not up a tall thing unless it is broad enough to
// stand on, and not anywhere without headroom.
bool S2C::FWalk::CanStand(UWorld* World, float Dx, float Dy)
{
	if (!Dx && !Dy) return true;
	const float X = Feet.X + Dx, Y = Feet.Y + Dy;
	float G = 0.f;
	if (!Ground(World, X, Y, GroundZ + Climb, G)) { Blocked = TEXT("no ground ahead"); return false; }
	if (G < GroundZ - Drop) { Blocked = FString::Printf(TEXT("a drop of %.0f cm"), GroundZ - G); return false; }
	const float Rise = G - GroundZ;
	if (Rise > Step)
	{
		// broad enough? most of a ring just inside the edge at that height or above (a stand's row, not an amp)
		const float L = FMath::Sqrt(Dx * Dx + Dy * Dy), Cx = X + Dx / L * 30.f, Cy = Y + Dy / L * 30.f;
		int32 On = 0;
		for (int32 I = 0; I < 8; ++I)
		{
			const float A = I * PI / 4;
			float H = 0.f;
			if (Ground(World, Cx + FMath::Cos(A) * 60.f, Cy + FMath::Sin(A) * 60.f, G + 50.f, H) && H >= G - 15.f) ++On;
		}
		if (On < 5) { Blocked = FString::Printf(TEXT("a %.0f cm rise too narrow to stand on (%d/8)"), Rise, On); return false; }
	}
	if (Rise > 2.f)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(S2CWalk), true);
		for (const auto& C : Ignored) if (C.IsValid()) Params.AddIgnoredComponent(C.Get());
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, FVector(X, Y, G + 5.f), FVector(X, Y, G + 5.f + Eye + 10.f), ECC_Visibility, Params))
		{
			Blocked = FString::Printf(TEXT("no headroom (%.0f cm, %s)"), Hit.Distance, Hit.GetComponent() ? *Hit.GetComponent()->GetName() : TEXT("?"));
			return false;
		}
	}
	return true;
}

// the part of Move that does not run into a wall, sliding along it
FVector S2C::FWalk::Slide(UWorld* World, FVector Move) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(S2CWalk), true);
	for (const auto& C : Ignored) if (C.IsValid()) Params.AddIgnoredComponent(C.Get());
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		const float L = FVector2D(Move.X, Move.Y).Size();
		if (L < 1e-4f) return Move;
		const FVector Dir(Move.X / L, Move.Y / L, 0);
		FHitResult Best;
		bool bHit = false;
		for (const float H : { Climb + 5.f, FMath::Max(Climb + 20.f, EyeH) })
		{
			FHitResult Hit;
			const FVector From = Feet + FVector(0, 0, H);
			if (World->LineTraceSingleByChannel(Hit, From, From + Dir * (L + Radius), ECC_Visibility, Params) && (!bHit || Hit.Distance < Best.Distance))
			{
				Best = Hit;
				bHit = true;
			}
		}
		if (!bHit) return Move;
		FVector N = Best.ImpactNormal;
		N.Z = 0;
		if (N.SizeSquared() < 1e-6f) return FVector::ZeroVector;
		N.Normalize();
		if (N.X * Move.X + N.Y * Move.Y > 0) N = -N;
		const float Into = -(N.X * Move.X + N.Y * Move.Y);
		if (Into <= 0) return Move;
		const float Allowed = FMath::Max(0.f, Best.Distance - Radius) * (Into / L);
		Move += N * (Into - FMath::Min(Into, Allowed));
	}
	return Move;
}

void S2C::FWalk::Update(float Dt, UWorld* World, APlayerController* PC, AActor* Camera, bool bInput)
{
	if (!bHome || !World || !PC || !Camera) return;
	Dt = FMath::Min(Dt, .1f);
	bool bLooked = false;

	// a drag that starts on the scene (a click on the HUD never reaches the player controller)
	const bool bButton = PC->IsInputKeyDown(EKeys::LeftMouseButton);
	float MX = 0, MY = 0;
	const bool bMouse = PC->GetMousePosition(MX, MY);
	if (!bInput || !bButton) bDrag = false;
	else if (bMouse && PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		const double Now = FPlatformTime::Seconds();
		// two presses on the scene within 0.35 s and a few pixels: walk.js dblclick
		if (ClickTime > 0 && Now - ClickTime < .35 && FVector2D::Distance(ClickAt, FVector2D(MX, MY)) < 8.f && OnHome)
		{
			ClickTime = -1.0;
			bDrag = false;
			OnHome();
			return;
		}
		ClickTime = Now;
		ClickAt = FVector2D(MX, MY);
		bDrag = true;
		DragFrom = FVector2D(MX, MY);
	}
	else if (bDrag && bMouse)
	{
		const FVector2D D = FVector2D(MX, MY) - DragFrom;
		DragFrom = FVector2D(MX, MY);
		if (!D.IsNearlyZero())
		{
			// the web scales by its vertical field of view; UE cameras hold the horizontal one
			float HFov = 90.f;
			if (const ACameraActor* Cam = Cast<ACameraActor>(Camera)) if (Cam->GetCameraComponent()) HFov = Cam->GetCameraComponent()->FieldOfView;
			const float VFov = FMath::RadiansToDegrees(2.f * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(HFov) / 2.f) * 9.f / 16.f));
			const float K = FMath::RadiansToDegrees(LookRate * VFov / 60.f);
			Yaw += D.X * K;
			Pitch = FMath::Clamp(Pitch - D.Y * K, -89.f, 89.f);
			bLooked = true;
		}
	}

	const float Fwd = bInput ? (PC->IsInputKeyDown(EKeys::W) ? 1.f : 0.f) - (PC->IsInputKeyDown(EKeys::S) ? 1.f : 0.f) : 0.f;
	const float Side = bInput ? (PC->IsInputKeyDown(EKeys::D) ? 1.f : 0.f) - (PC->IsInputKeyDown(EKeys::A) ? 1.f : 0.f) : 0.f;
	const bool bMoving = Fwd || Side;
	if (bMoving)
	{
		if (!bIgnores) BuildIgnores(World);
		const float R = FMath::DegreesToRadians(Yaw);
		FVector Move = FVector(FMath::Cos(R), FMath::Sin(R), 0) * Fwd + FVector(-FMath::Sin(R), FMath::Cos(R), 0) * Side;
		const bool bRun = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);
		Move = Move.GetSafeNormal() * Speed * (bRun ? Run : 1.f) * Dt;
		if (!bGrounded)
		{
			const float EyeZ = SeatedEye ? *SeatedEye : Feet.Z + EyeH;
			float G = 0.f;
			if (Ground(World, Feet.X, Feet.Y, EyeZ + 20.f, G)) { EyeH = EyeZ - G; Feet.Z = G; }
			else
			{
				bNoGround = true;
				Feet.Z = EyeZ - EyeH;
				UE_LOG(LogS2CWalk, Warning, TEXT("S2CWalk: no ground under (%.0f, %.0f); walking at eye height without collision"), Feet.X, Feet.Y);
			}
			GroundZ = Feet.Z;
			bGrounded = true;
			UE_LOG(LogS2CWalk, Log, TEXT("S2CWalk: standing at %s, ground %s, %d crowd components left out"), *Feet.ToString(), bNoGround ? TEXT("none") : TEXT("found"), Ignored.Num());
		}
		if (!bNoGround)
		{
			Move = Slide(World, Move);
			// take the move if it can be stood at; failing that, whichever half of it can
			if (!CanStand(World, Move.X, Move.Y))
			{
				if (CanStand(World, Move.X, 0)) Move.Y = 0;
				else if (CanStand(World, 0, Move.Y)) Move.X = 0;
				else
				{
					Move = FVector::ZeroVector;
					const double Now = FPlatformTime::Seconds();
					if (Now - LastBlockLog > 1.0)
					{
						LastBlockLog = Now;
						UE_LOG(LogS2CWalk, Log, TEXT("S2CWalk: blocked at %s (ground %.0f): %s"), *Feet.ToCompactString(), GroundZ, *Blocked);
					}
				}
			}
		}
		Feet.X += Move.X;
		Feet.Y += Move.Y;
		SeatedEye.Reset();
		bActive = true;
		Still = 0.f;
		bSitting = false;
	}
	if (bGrounded && !bNoGround)
	{
		float G = 0.f;
		if (Ground(World, Feet.X, Feet.Y, GroundZ + Climb, G))
		{
			GroundZ = G;
			// up or down a step: eased, never a fall or a hop (the user: no jumping at all)
			Feet.Z += (G - Feet.Z) * FMath::Min(1.f, Dt * 12.f);
			Vz = 0;
		}
	}
	// Stood still among the seats of a stand for a few seconds, sit down; on the next step stand up again.
	// The floor and the concourses are stood on whatever the wait (no seat there).
	if (bGrounded && SeatNear)
	{
		const int32 Near = SeatNear(FVector(Feet.X, Feet.Y, bNoGround ? Feet.Z : GroundZ));
		if (Vz != 0.f) Still = 0.f;
		else if (!bMoving) Still += Dt;
		const bool bSatDown = !bSitting && !bMoving && Still >= SitAfter && Near >= 0;
		if (bSatDown) bSitting = true;
		if ((Near != CurrentSeat && (bSitting || bMoving)) || bSatDown)
		{
			CurrentSeat = Near;
			if (OnSeatChange) OnSeatChange(Near, bSitting);
		}
	}
	if (!SeatedEye) EyeH += ((bSitting ? Sit : Eye) - EyeH) * FMath::Min(1.f, Dt * (bSitting ? 2.f : 3.f));
	if (bSitting && !SeatedEye) bActive = true;
	if (bActive || bLooked)
	{
		bActive = true;
		const float Z = SeatedEye ? *SeatedEye : Feet.Z + EyeH;
		Camera->SetActorLocationAndRotation(FVector(Feet.X, Feet.Y, Z), FRotator(Pitch, Yaw, 0));
	}
}
