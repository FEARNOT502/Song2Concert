#include "Show/S2CShowDirector.h"
#include "Algo/Find.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Song2Concert.h"

using namespace S2C::WebRig;

namespace
{
struct FBankLayout
{
	EFixture Kind;
	const TCHAR* Prefix;
	const TCHAR* Lens;
	const TCHAR* FirstHead;
	int32 LensStride, TrussCount, TrussGroup;
	double PivotMeters;
};

const FBankLayout Layouts[] = {
	{EFixture::Beam, TEXT("beam"), TEXT("I_Mesh_138"), TEXT("I_beam_head_1"), 1, 16, 1, .461},
	{EFixture::Spot, TEXT("spot"), TEXT("I_Mesh_139"), TEXT("I_spot_head_1"), 1, 18, 2, .461},
	{EFixture::Wash, TEXT("wash"), TEXT("I_Mesh_140"), TEXT("I_wash_head_1"), 7, 14, 0, .473},
	{EFixture::Par, TEXT("par"), TEXT("I_Mesh_141"), TEXT("I_par_head_1"), 1, 12, 3, .245},
	{EFixture::Stand, TEXT("stand4f"), TEXT("I_Mesh_137"), TEXT("I_Mesh_136"), 1, 0, 0, .34},
};

int32 FloorGroup(EFixture Kind, bool bTip)
{
	// The first occurrences in concert-equipment.json's DG1 lights (398-427).
	static constexpr int32 Tip[] = {0, 2, 1, 3}, Main[] = {7, 5, 4, 6};
	return (bTip ? Tip : Main)[int32(Kind)];
}
}

UInstancedStaticMeshComponent* AS2CShowDirector::FindFixtureBank(const TMap<FName, UInstancedStaticMeshComponent*>& Meshes, const TCHAR* Name,
	const TArray<FVector>& Near, int32 Stride, double MaxCm, bool bSearch, TSet<const UInstancedStaticMeshComponent*>& Taken)
{
	const int32 Want = Near.Num() * Stride;
	// how far the farthest fixture is from the bank's nearest instance (negative: not this bank)
	const auto Fit = [&](const UInstancedStaticMeshComponent* Ism) -> double
	{
		if (!Ism || Want == 0 || Taken.Contains(Ism) || Ism->GetInstanceCount() != Want) return -1;
		TArray<FVector> At;
		At.Reserve(Want);
		for (int32 I = 0; I < Want; ++I) { FTransform T; Ism->GetInstanceTransform(I, T, true); At.Add(T.GetLocation()); }
		double Worst = 0;
		for (const FVector& P : Near)
		{
			double Best = TNumericLimits<double>::Max();
			for (const FVector& Q : At) Best = FMath::Min(Best, FVector::DistSquared(P, Q));
			Worst = FMath::Max(Worst, Best);
		}
		Worst = FMath::Sqrt(Worst);
		return Worst <= MaxCm ? Worst : -1;
	};
	UInstancedStaticMeshComponent* Found = nullptr;
	if (UInstancedStaticMeshComponent* Named = Name ? Meshes.FindRef(FName(Name)) : nullptr; Named && Fit(Named) >= 0) Found = Named;
	if (!Found && bSearch)
	{
		double BestFit = TNumericLimits<double>::Max();
		for (const auto& [Key, Ism] : Meshes)
		{
			const double F = Fit(Ism);
			if (F >= 0 && F < BestFit) { BestFit = F; Found = Ism; }
		}
	}
	if (Found) Taken.Add(Found);
	return Found;
}

void AS2CShowDirector::BindFixtureParts(FBeamSet& Set, const TMap<FName, UInstancedStaticMeshComponent*>& Meshes)
{
	const FBankLayout* Layout = Algo::FindByPredicate(Layouts, [&](const FBankLayout& Item) { return Set.Kind == Item.Prefix; });
	if (!Layout) return;
	TSet<const UInstancedStaticMeshComponent*>& Taken = BankTaken;   // a bank serves one fixture kind (FindRig resets it)
	const TArray<FVector> Emitters = Set.Origin;
	// the dome's names, checked against where the fixtures are; the lens and the first head searched for elsewhere
	const auto Find = [&](const TCHAR* Name, int32 Stride = 1, double MaxCm = 250, bool bSearch = false)
	{ return FindFixtureBank(Meshes, Name, Emitters, Stride, MaxCm, bSearch, Taken); };
	const int32 N = Set.Origin.Num();
	const bool bStand = Layout->Kind == EFixture::Stand;
	UInstancedStaticMeshComponent* const HeadBank = Find(Layout->FirstHead, 1, 250, !bStand);
	UInstancedStaticMeshComponent* const LensBank = Find(Layout->Lens, Layout->LensStride, 80, !bStand);
	if (HeadBank) Taken.Remove(HeadBank);   // AddPart takes them below, in its own order
	if (LensBank) Taken.Remove(LensBank);
	const bool bHasExport = HeadBank && HeadBank->GetInstanceCount() == N && LensBank
		&& LensBank->GetInstanceCount() == N * Layout->LensStride;

	Set.Fixtures.SetNum(N);
	int32 FloorCounts[2]{};
	const FVector Stage(0, StageZ * 100, 250);
	for (int32 I = 0; I < N; ++I)
	{
		FPose& P = Set.Fixtures[I];
		FFixture& S = P.Fixture;
		S.Kind = Layout->Kind;
		S.Stage = Stage;
		P.RestLens = Set.Origin[I];
		S.HomeAim = Set.Dir[I];
		// on the deck or the floor, aiming up (a low truss, as a club's at 2.8 m, aims down)
		S.bFloor = !bStand && P.RestLens.Z < 450 && Set.Dir[I].Z > -.2;
		P.HeadPivot = P.RestLens;
		S.Mount = P.RestLens;
		if (bHasExport)
		{
			FTransform RestHead, RestLens;
			HeadBank->GetInstanceTransform(I, RestHead, true);
			LensBank->GetInstanceTransform(I * Layout->LensStride, RestLens, true);
			P.HeadPivot = RestHead.GetLocation();
			P.RestLens = RestLens.GetLocation();
			if (bStand)
			{
				// Generic rig.js circles have +22.2 cm baked into the lens mesh.
				S.HomeAim = RestHead.GetRotation().GetUpVector();
				P.RestLens += S.HomeAim * .222 * 100 * RestLens.GetScale3D().Z;
			}
			else
			{
				S.HomeAim = (P.RestLens - P.HeadPivot).GetSafeNormal();
			}
			const double Pivot = Layout->PivotMeters * 100 * RestLens.GetScale3D().Z;
			S.Mount = P.HeadPivot + FVector(0, 0, S.bFloor || bStand ? -Pivot : Pivot);
		}
		Set.Dir[I] = S.HomeAim;
		Set.Origin[I] = P.RestLens;
		S.bTip = S.bFloor && (S.Mount - Stage).Size2D() > 2100.0;
		S.Index = I;
		S.Count = N;
		if (bStand)
		{
			S.BeamGain = .9f;
			continue;
		}
		if (S.bFloor)
		{
			S.Index = FloorCounts[int32(S.bTip)]++;
			S.Group = FloorGroup(S.Kind, S.bTip);
			S.House = Stage;
			S.Span = 30;
			S.BeamGain = S.Kind == EFixture::Beam ? .42f : S.Kind == EFixture::Spot ? .26f : .11f;
			continue;
		}

		// concert-production.js:415-438,469-499. Four truss banks and two delay headers.
		const bool bDelay = S.Kind == EFixture::Beam && I >= Layout->TrussCount;
		const double Yaw = bDelay ? (S.Mount.X < 0 ? -.1 : .1) : 0;
		S.House = Stage + FVector(FMath::Sin(Yaw) * 6160, FMath::Cos(Yaw) * 6160, 1150.5 - Stage.Z);
		S.Count = bDelay ? 4 : Layout->TrussCount;
		S.Index = bDelay ? (I - Layout->TrussCount) % 4 : I;
		S.Group = bDelay ? (S.Mount.X < 0 ? 4 : 5) : Layout->TrussGroup;
		S.bStrobe = S.Kind == EFixture::Beam || S.Kind == EFixture::Spot;
		S.Lift = bDelay ? .76f : S.Kind == EFixture::Par ? .72f : 1.f;
		S.BeamGain = bDelay ? .45f : S.Kind == EFixture::Par ? .12f : .58f;
	}
	for (FPose& P : Set.Fixtures)
	{
		if (P.Fixture.bFloor) P.Fixture.Count = FloorCounts[int32(P.Fixture.bTip)];
	}

	if (!bHasExport)
	{
		UE_LOG(LogSong2Concert, Warning, TEXT("Beam parts %s: exported component counts do not match %d emitters"), *Set.Kind.ToString(), N);
		return;
	}

	// Static map HISM banks remain authored in the map. In play, replace just
	// the moving subparts by small movable ISM banks, without rebuilding HISM trees.
	const auto AddPart = [&](UInstancedStaticMeshComponent* Source, EFixturePart Type, int32 Stride)
	{
		if (!Source || Source->GetInstanceCount() != N * Stride) return;
		Taken.Add(Source);
		auto* Moving = NewObject<UInstancedStaticMeshComponent>(this);
		AddInstanceComponent(Moving);
		Moving->SetMobility(EComponentMobility::Movable);
		Moving->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Moving->SetCanEverAffectNavigation(false);
		Moving->SetCastShadow(false);
		Moving->SetStaticMesh(Source->GetStaticMesh());

		for (int32 M = 0; M < Source->GetNumMaterials(); ++M) Moving->SetMaterial(M, Source->GetMaterial(M));
		if (Type == EFixturePart::Lens && FixtureLensMaterial)
		{
			Moving->SetNumCustomDataFloats(4);
			Moving->SetMaterial(0, FixtureLensMaterial);
		}

		FPartBank& PartBank = Set.Parts.AddDefaulted_GetRef();
		PartBank.Ism = Moving;
		PartBank.Type = Type;
		PartBank.LensesPerHead = Stride;
		PartBank.Rest.SetNum(N * Stride);
		for (int32 I = 0; I < PartBank.Rest.Num(); ++I)
		{
			Source->GetInstanceTransform(I, PartBank.Rest[I], true);
		}
		PartBank.Posed = PartBank.Rest;
		Moving->AddInstances(PartBank.Rest, false, true, false);
		Moving->RegisterComponent();
		Source->SetVisibility(false);
	};

	if (bStand)
	{
		AddPart(Find(TEXT("I_Mesh_135")), EFixturePart::Yoke, 1);
		AddPart(HeadBank, EFixturePart::Head, 1);
	}
	else
	{
		// Truss PARs rotate their mounting bank in the web rig; floor PAR
		// directions are restored to the plot's fixed aim by StepMover.
		for (int32 I = 1; I <= 8; ++I)
		{
			AddPart(Find(*FString::Printf(TEXT("I_%s_%s_%d"), Layout->Prefix,
				Layout->Kind == EFixture::Par ? TEXT("base") : TEXT("yoke"), I)), EFixturePart::Yoke, 1);
			AddPart(I == 1 ? HeadBank : Find(*FString::Printf(TEXT("I_%s_head_%d"), Layout->Prefix, I)), EFixturePart::Head, 1);
		}
	}
	AddPart(LensBank, EFixturePart::Lens, Layout->LensStride);
	UE_LOG(LogSong2Concert, Display, TEXT("Beam parts %s: %d emitters, %d movable banks"), *Set.Kind.ToString(), N, Set.Parts.Num());
}

void AS2CShowDirector::DriveFixtureParts(FBeamSet& Set)
{
	for (FPartBank& PartBank : Set.Parts)
	{
		const bool bPan = PartBank.Type == EFixturePart::Yoke;
		for (int32 I = 0; I < PartBank.Rest.Num(); ++I)
		{
			const FPose& P = Set.Fixtures[I / PartBank.LensesPerHead];
			const FTransform& Rest = PartBank.Rest[I];
			const FQuat& Rotation = bPan ? P.PanDelta : P.HeadDelta;
			const FVector& RestPivot = bPan ? P.Fixture.Mount : P.HeadPivot;
			const FVector& Pivot = bPan ? P.Fixture.Mount : P.PosedHead;
			PartBank.Posed[I] = FTransform(Rotation * Rest.GetRotation(),
				Pivot + Rotation.RotateVector(Rest.GetLocation() - RestPivot), Rest.GetScale3D());
			if (PartBank.Type == EFixturePart::Lens && FixtureLensMaterial)
			{
				const FLinearColor C = P.Mover.Colour;
				const float Data[] = {C.R, C.G, C.B, P.Mover.Level};
				PartBank.Ism->SetCustomData(I, MakeArrayView(Data), false);
			}
		}
		PartBank.Ism->BatchUpdateInstancesTransforms(0, PartBank.Posed, true, false, true);
		PartBank.Ism->MarkRenderInstancesDirty();
	}
}
