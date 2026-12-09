#include "App/S2CUiWidgets.h"

#include "App/S2CUiStyle.h"
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "App/S2CVenues.h"
#include "Misc/AutomationTest.h"
#endif
#include "Dom/JsonObject.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Styling/CoreStyle.h"

using namespace S2CUi;

namespace
{
	FColor ToColor(const FLinearColor& C) { return C.ToFColor(true); }

	void Lines(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, const TArray<FVector2f>& Pts, const FLinearColor& C, float Thick)
	{
		FSlateDrawElement::MakeLines(Out, Layer, G.ToPaintGeometry(), Pts, ESlateDrawEffect::None, C, true, Thick);
	}

	// a straight stroke with SVG's round caps: half the stroke width further at each end
	TArray<FVector2f> Capped(FVector2f A, FVector2f B, float Width)
	{
		const FVector2f D = (B - A).GetSafeNormal() * (Width / 2);
		return { A - D, B + D };
	}

	TArray<FVector2f> Quad(FVector2f A, FVector2f Ctrl, FVector2f B, float S, int32 N = 14)
	{
		TArray<FVector2f> P;
		for (int32 i = 0; i <= N; ++i)
		{
			const float T = float(i) / N;
			P.Add(((1 - T) * (1 - T) * A + 2 * (1 - T) * T * Ctrl + T * T * B) * S);
		}
		return P;
	}

	void Disc(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, FVector2f Centre, float R, const FLinearColor& Fill, const FLinearColor& Line = FLinearColor::Transparent, float LineW = 0)
	{
		// MakeBox does not apply a brush's own tint (SBorder multiplies it in itself): the fill goes in as the tint
		FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(FVector2f(2 * R, 2 * R), FSlateLayoutTransform(Centre - FVector2f(R, R))),
			Box(LineW > 0 ? Line : FLinearColor::White, FLinearColor::White, R, FMath::Max(LineW, .01f)), ESlateDrawEffect::None, Fill);
	}

	// ear clipping of a simple polygon
	TArray<int32> Triangulate(const TArray<FVector2f>& P)
	{
		TArray<int32> Tris, Idx;
		const int32 N = P.Num();
		if (N < 3) return Tris;
		double Area = 0;
		for (int32 i = 0; i < N; ++i) { const FVector2f& A = P[i]; const FVector2f& B = P[(i + 1) % N]; Area += A.X * B.Y - B.X * A.Y; }
		for (int32 i = 0; i < N; ++i) Idx.Add(Area > 0 ? i : N - 1 - i);
		auto Cross = [](const FVector2f& A, const FVector2f& B, const FVector2f& C) { return (B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X); };
		int32 Guard = 0;
		while (Idx.Num() > 3 && Guard++ < 4 * N)
		{
			bool bCut = false;
			for (int32 i = 0; i < Idx.Num(); ++i)
			{
				const int32 Ia = Idx[(i + Idx.Num() - 1) % Idx.Num()], Ib = Idx[i], Ic = Idx[(i + 1) % Idx.Num()];
				const FVector2f &A = P[Ia], &B = P[Ib], &C = P[Ic];
				if (Cross(A, B, C) <= 1e-6f) continue;
				bool bInside = false;
				for (int32 j : Idx)
				{
					if (j == Ia || j == Ib || j == Ic) continue;
					if (Cross(A, B, P[j]) >= 0 && Cross(B, C, P[j]) >= 0 && Cross(C, A, P[j]) >= 0) { bInside = true; break; }
				}
				if (bInside) continue;
				Tris.Append({ Ia, Ib, Ic });
				Idx.RemoveAt(i);
				bCut = true;
				break;
			}
			if (!bCut) break;
		}
		if (Idx.Num() == 3) Tris.Append({ Idx[0], Idx[1], Idx[2] });
		else for (int32 i = 1; i + 1 < Idx.Num(); ++i) Tris.Append({ Idx[0], Idx[i], Idx[i + 1] });   // a degenerate rest: fan it
		return Tris;
	}

	bool Inside(const TArray<FVector2f>& P, const FVector2f& Q)
	{
		bool bIn = false;
		for (int32 i = 0, j = P.Num() - 1; i < P.Num(); j = i++)
		{
			if (((P[i].Y > Q.Y) != (P[j].Y > Q.Y)) && (Q.X < (P[j].X - P[i].X) * (Q.Y - P[i].Y) / (P[j].Y - P[i].Y) + P[i].X)) bIn = !bIn;
		}
		return bIn;
	}

	TArray<FVector2f> Ring(const TArray<TSharedPtr<FJsonValue>>& A, float Dz = 0)
	{
		TArray<FVector2f> P;
		for (const TSharedPtr<FJsonValue>& V : A) { const TArray<TSharedPtr<FJsonValue>>& Xz = V->AsArray(); P.Add(FVector2f(float(Xz[0]->AsNumber()), float(Xz[1]->AsNumber()) - Dz)); }
		return P;
	}

	const FSlateResourceHandle& WhiteHandle()
	{
		static FSlateResourceHandle H = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*FCoreStyle::Get().GetBrush("GenericWhiteBox"));
		return H;
	}

	void FillPoly(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, const TArray<FVector2D>& Local, const TArray<int32>& Tris, const FLinearColor& C)
	{
		if (Tris.IsEmpty()) return;
		TArray<FSlateVertex> V;
		const FColor Col = ToColor(C);
		const FSlateRenderTransform& T = G.GetAccumulatedRenderTransform();
		for (const FVector2D& P : Local) V.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(T, FVector2f(P), FVector2f(0, 0), Col));
		TArray<SlateIndex> I;
		for (int32 X : Tris) I.Add(SlateIndex(X));
		FSlateDrawElement::MakeCustomVerts(Out, Layer, WhiteHandle(), V, I, nullptr, 0, 0);
	}
}

// ------------------------------------------------------------------------------------------ slider
void SS2CLineSlider::Construct(const FArguments& Args)
{
	Value = Args._Value; Max = FMath::Max(1e-6f, Args._Max); Knob = Args._Knob;
	FillFrom = Args._FillFrom; FillTo = Args._FillTo; KnobColor = Args._KnobColor;
	OnChanged = Args._OnChanged; OnCommit = Args._OnCommit;
}

float SS2CLineSlider::At(const FGeometry& G, const FPointerEvent& E) const
{
	const FVector2D L = G.AbsoluteToLocal(E.GetScreenSpacePosition());
	return FMath::Clamp(float(L.X / FMath::Max(1.0, G.GetLocalSize().X)), 0.f, 1.f) * Max;
}

FReply SS2CLineSlider::OnMouseButtonDown(const FGeometry& G, const FPointerEvent& E)
{
	if (E.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
	bDragging = true;
	Dragged = At(G, E);
	OnChanged.ExecuteIfBound(Dragged);
	return FReply::Handled().CaptureMouse(SharedThis(this));
}

FReply SS2CLineSlider::OnMouseMove(const FGeometry& G, const FPointerEvent& E)
{
	if (!bDragging) return FReply::Unhandled();
	Dragged = At(G, E);
	OnChanged.ExecuteIfBound(Dragged);
	return FReply::Handled();
}

FReply SS2CLineSlider::OnMouseButtonUp(const FGeometry& G, const FPointerEvent& E)
{
	if (!bDragging) return FReply::Unhandled();
	bDragging = false;
	OnCommit.ExecuteIfBound(Dragged);
	return FReply::Handled().ReleaseMouseCapture();
}

int32 SS2CLineSlider::OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const
{
	const FVector2f S = FVector2f(G.GetLocalSize());
	const float Y = FMath::RoundToFloat(S.Y / 2) - .5f;
	const float V = bDragging ? Dragged : Value.Get();
	const float X = FMath::Clamp(V / Max, 0.f, 1.f) * S.X;
	FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(FVector2f(S.X, 1), FSlateLayoutTransform(FVector2f(0, Y))), Fill(FLinearColor::White), ESlateDrawEffect::None, White(.15f));
	if (X > .5f)
	{
		TArray<FSlateGradientStop> Stops = { FSlateGradientStop(FVector2f(0, 0), FillFrom), FSlateGradientStop(FVector2f(X, 0), FillTo) };
		FSlateDrawElement::MakeGradient(Out, Layer + 1, G.ToPaintGeometry(FVector2f(X, 1), FSlateLayoutTransform(FVector2f(0, Y))), Stops, Orient_Vertical);
	}
	const float Radius = Knob / 2;
	FSlateDrawElement::MakeBox(Out, Layer + 2,
		G.ToPaintGeometry(FVector2f(Knob, Knob), FSlateLayoutTransform(FVector2f(X - Radius, Y + .5f - Radius))),
		Box(FLinearColor::White, FLinearColor::White, Radius, .01f), ESlateDrawEffect::None, KnobColor);
	return Layer + 2;
}

// ------------------------------------------------------------------------------------------ marks
int32 SS2CMark::OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const
{
	const float K = Size / 24.f;
	if (Kind == EKind::Brand)
	{
		const FLinearColor Cr = Cream(), Ac = Accent();
		auto L = [&](float X, float Y0, float Y1, const FLinearColor& C) { Lines(Out, Layer, G, Capped(FVector2f(X, Y0) * K, FVector2f(X, Y1) * K, 1.6f * K), C, 1.6f * K); };
		L(3, 9, 15, Cr); L(5.5f, 7, 17, Cr); L(8, 10, 14, Cr); L(10.5f, 6, 18, Ac);
		Lines(Out, Layer, G, Quad({ 14, 6 }, { 21, 12 }, { 14, 18 }, K), Ac, 1.6f * K);
		Lines(Out, Layer, G, Quad({ 14, 9 }, { 18.5f, 12 }, { 14, 15 }, K), FLinearColor(Cr.R, Cr.G, Cr.B, .85f), 1.4f * K);
		Disc(Out, Layer + 1, G, FVector2f(14, 12) * K, 1.2f * K, Ac);
		return Layer + 1;
	}
	if (Kind == EKind::Spinner)
	{
		// BottomTransport.jsx PlayFace: a ring (border-2 black/20) with its top quarter solid, animate-spin (1 s a turn)
		const FLinearColor C = Color.Get();
		const float R = Size / 2 - 1.f, Turn = float(FMath::Fmod(FPlatformTime::Seconds(), 1.0)) * 2 * PI;
		auto Arc = [&](float A0, float A1, const FLinearColor& Col, int32 Layer0)
		{
			TArray<FVector2f> P;
			for (int32 I = 0; I <= 24; ++I) { const float A = FMath::Lerp(A0, A1, I / 24.f) + Turn; P.Add(FVector2f(Size / 2 + R * FMath::Cos(A), Size / 2 + R * FMath::Sin(A))); }
			Lines(Out, Layer0, G, P, Col, 2.f);
		};
		Arc(0, 2 * PI, FLinearColor(C.R, C.G, C.B, C.A * .2f), Layer);
		Arc(-.75f * PI, -.25f * PI, C, Layer + 1);
		return Layer + 1;
	}
	if (Kind == EKind::Chevron)
	{
		// the arrow Chrome draws in a <select> (a 12 px box)
		const float S = Size / 12.f;
		Lines(Out, Layer, G, { FVector2f(1.5f, 4.f) * S, FVector2f(6.f, 8.5f) * S, FVector2f(10.5f, 4.f) * S }, Color.Get(), 1.6f * S);
		return Layer;
	}
	if (Kind == EKind::Close)
	{
		// an X on the centre of a 24-unit box: the mark fills the same box as the button's ring, so the two share one
		// origin and snap alike (a 12 px mark centred in the 24 px ring sat a pixel high; the ✕ glyph, on the font's
		// baseline, further off)
		const float S = Size / 24.f;
		const FLinearColor C = Color.Get();
		// the ring is a box brush, which Slate snaps to whole pixels; the lines are not: on a box at a half pixel (an
		// odd-height row centring it) the X sat half a pixel off the ring's centre. Move it by the ring's snap.
		const FVector2f Abs = FVector2f(G.GetAbsolutePosition());
		const FVector2f Snapped(FMath::RoundToFloat(Abs.X), FMath::RoundToFloat(Abs.Y));
		const FVector2f M = FVector2f(G.GetLocalSize()) * .5f + (Snapped - Abs) / FMath::Max(G.Scale, KINDA_SMALL_NUMBER);
		// Slate draws a stroke's first point whole but stops its last a pixel short, so two strokes drawn top to bottom
		// left the X's lower arms a pixel shorter (it read upside down; the user, 2026-12-09). Draw the four arms each
		// from its tip, running a pixel past the centre into the opposite arm, so every tip is a whole first point.
		const float R = 3.5f * S, Over = 1.f / FMath::Max(G.Scale, KINDA_SMALL_NUMBER);
		for (const FVector2f D : { FVector2f(-1, -1), FVector2f(1, -1), FVector2f(-1, 1), FVector2f(1, 1) })
			Lines(Out, Layer, G, { M + D * R, M - D * (Over * UE_INV_SQRT_2) }, C, 1.4f * S);
		return Layer;
	}
	if (Kind == EKind::Help)
	{
		// M3.9 4.1 a2.1 2.1 0 1 1 3.2 1.8 c-.7.4 -1.1.8 -1.1 1.6 v.3, and a dot at (6, 10)
		const float S = Size / 12.f;
		const FLinearColor C = Color.Get();
		TArray<FVector2f> P;
		const FVector2f O(6.f, 4.105f);
		const float A0 = PI, A1 = 2 * PI + FMath::Atan2(5.9f - O.Y, 7.1f - O.X);
		for (int32 i = 0; i <= 24; ++i) { const float A = FMath::Lerp(A0, A1, i / 24.f); P.Add((O + 2.1f * FVector2f(FMath::Cos(A), FMath::Sin(A))) * S); }
		const FVector2f B0(7.1f, 5.9f), B1(6.4f, 6.3f), B2(6.f, 6.7f), B3(6.f, 7.5f);
		for (int32 i = 1; i <= 8; ++i)
		{
			const float T = i / 8.f, U = 1 - T;
			P.Add((U * U * U * B0 + 3 * U * U * T * B1 + 3 * U * T * T * B2 + T * T * T * B3) * S);
		}
		P.Add(FVector2f(6.f, 7.8f) * S);
		Lines(Out, Layer, G, P, C, 1.4f * S);
		Disc(Out, Layer + 1, G, FVector2f(6.f, 10.f) * S, .85f * S, C);
		return Layer + 1;
	}
	const bool bOn = On.Get();
	const FLinearColor C = Color.Get();
	if (bOn) Disc(Out, Layer, G, FVector2f(12, 12) * K, 4 * K, FLinearColor(C.R, C.G, C.B, C.A * .25f));
	TArray<FVector2f> Ring;
	for (int32 i = 0; i <= 28; ++i) { const float A = i * 2 * PI / 28; Ring.Add(FVector2f(12 + 4 * FMath::Cos(A), 12 + 4 * FMath::Sin(A)) * K); }
	Lines(Out, Layer + 1, G, Ring, C, 1.6f * K);
	const FLinearColor Ray(C.R, C.G, C.B, C.A * (bOn ? 1.f : .25f));
	const float R[][4] = { { 12, 2.5f, 12, 5 }, { 12, 19, 12, 21.5f }, { 2.5f, 12, 5, 12 }, { 19, 12, 21.5f, 12 },
		{ 5.6f, 5.6f, 7.4f, 7.4f }, { 16.6f, 16.6f, 18.4f, 18.4f }, { 18.4f, 5.6f, 16.6f, 7.4f }, { 7.4f, 16.6f, 5.6f, 18.4f } };
	for (const auto& Q : R) Lines(Out, Layer + 1, G, Capped(FVector2f(Q[0], Q[1]) * K, FVector2f(Q[2], Q[3]) * K, 1.6f * K), Ray, 1.6f * K);
	return Layer + 1;
}

// ------------------------------------------------------------------------------------------ venue map
struct SS2CVenueMap::FMapData
{
	TArray<FVector2f> Outer, Field, Masts;
	TArray<TArray<FVector2f>> Decks, Steps;
	TArray<FBlock> Blocks;
	TMap<FString, FTheaterFloor> TheaterFloors;
	TArray<FString> Floors;
	TMap<FString, int32> LevelByBlock;
	FVector2f Min = FVector2f(1e9f), Max = FVector2f(-1e9f);
	float Dz = 0;
};

TSharedPtr<const SS2CVenueMap::FMapData> SS2CVenueMap::LoadMap(const FString& MapKey)
{
	if (MapKey.IsEmpty()) return nullptr;
	static TMap<FString, TSharedPtr<const FMapData>> Cache;
	if (const auto* Existing = Cache.Find(MapKey)) return *Existing;
	FString Text;
	TSharedPtr<FJsonObject> O;
	if (!FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("NonAssets/Venues") / (MapKey + TEXT("-block-map.json"))))
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), O) || !O) return nullptr;

	const auto M = MakeShared<FMapData>();
	M->Dz = float(O->GetNumberField(TEXT("dz")));
	M->Outer = Ring(O->GetArrayField(TEXT("outer")));
	M->Field = Ring(O->GetArrayField(TEXT("field")));
	M->Masts = Ring(O->GetArrayField(TEXT("masts")), M->Dz);
	for (const auto& D : O->GetArrayField(TEXT("decks"))) M->Decks.Add(Ring(D->AsArray(), M->Dz));
	for (const auto& D : O->GetArrayField(TEXT("steps"))) M->Steps.Add(Ring(D->AsArray(), M->Dz));
	const auto Expand = [&](const TArray<FVector2f>& Points)
	{
		for (const FVector2f& Point : Points) { M->Min = FVector2f::Min(M->Min, Point); M->Max = FVector2f::Max(M->Max, Point); }
	};
	Expand(M->Outer);
	Expand(M->Field);
	for (const auto& Deck : M->Decks) Expand(Deck);
	const auto FloorLabel = [&](const FString& Level) -> FString
	{
		if (MapKey.StartsWith(TEXT("dome"))) return Level == TEXT("C") ? TEXT("BALCONY") : Level == TEXT("D") || Level == TEXT("E") ? TEXT("2F") : TEXT("1F");
		if (MapKey.StartsWith(TEXT("arena"))) return Level == TEXT("300") || Level == TEXT("300S") ? TEXT("300 LV · SUITES") : Level + TEXT(" LV");
		if (MapKey.StartsWith(TEXT("stadium"))) return Level == TEXT("L3") || Level == TEXT("L4") ? TEXT("BOXES") : TEXT("LEVEL ") + Level.RightChop(1);
		return Level;
	};
	for (const auto& V : O->GetArrayField(TEXT("blocks")))
	{
		const auto Bo = V->AsObject();
		FBlock Block;
		Block.Name = Bo->GetStringField(TEXT("n"));
		Block.Level = Bo->GetStringField(TEXT("lv"));
		const auto& C = Bo->GetArrayField(TEXT("c"));
		Block.Centre = FVector2f(float(C[0]->AsNumber()), float(C[1]->AsNumber()));
		for (const auto& P : Bo->GetArrayField(TEXT("p")))
		{
			FPoly Poly;
			Poly.Pts = Ring(P->AsArray());
			Poly.Tris = Triangulate(Poly.Pts);
			Expand(Poly.Pts);
			Block.Polys.Add(MoveTemp(Poly));
		}
		M->LevelByBlock.Add(Block.Name, M->Floors.AddUnique(FloorLabel(Block.Level)));
		M->Blocks.Add(MoveTemp(Block));
	}
	if (M->Blocks.IsEmpty()) return nullptr;
	const TSharedPtr<FJsonObject>* TheaterPlans = nullptr;
	if (O->TryGetObjectField(TEXT("floors"), TheaterPlans))
	{
		for (const FString& Name : M->Floors)
		{
			const TSharedPtr<FJsonObject>* Plan = nullptr;
			if (!(*TheaterPlans)->TryGetObjectField(Name, Plan)) continue;
			const auto& View = (*Plan)->GetArrayField(TEXT("viewBox"));
			if (View.Num() != 4) continue;
			FTheaterFloor Theater;
			Theater.Name = Name;
			Theater.Min = FVector2f(float(View[0]->AsNumber()), float(View[1]->AsNumber()));
			Theater.Max = Theater.Min + FVector2f(float(View[2]->AsNumber()), float(View[3]->AsNumber()));
			Theater.Outline.Pts = Ring((*Plan)->GetArrayField(TEXT("outline")));
			Theater.Outline.Tris = Triangulate(Theater.Outline.Pts);
			Theater.Stage.Pts = Ring((*Plan)->GetArrayField(TEXT("stage")));
			Theater.Stage.Tris = Triangulate(Theater.Stage.Pts);
			for (const auto& Tile : (*Plan)->GetArrayField(TEXT("tiles")))
			{
				const auto Seat = Tile->AsObject();
				Theater.Seats.Add({FVector2f(float(Seat->GetNumberField(TEXT("x"))), float(Seat->GetNumberField(TEXT("z")))),
					Seat->GetStringField(TEXT("row")), int32(Seat->GetNumberField(TEXT("num")))});
			}
			M->TheaterFloors.Add(Name, MoveTemp(Theater));
		}
	}

	M->Min -= FVector2f(3, 3);
	M->Max += FVector2f(3, 3);
	Cache.Add(MapKey, M);
	return M;
}

void SS2CVenueMap::SetMapKey(const FString& MapKey)
{
	if (Key == MapKey) return;
	Key = MapKey;
	Map = LoadMap(Key);
	Hover.Reset();
	ResetZoom();
	Invalidate(EInvalidateWidgetReason::Paint);
}

bool SS2CVenueMap::HasMap() const { return Map.IsValid(); }

const TArray<FString>& SS2CVenueMap::Floors() const
{
	static const TArray<FString> Empty;
	return Map ? Map->Floors : Empty;
}

int32 SS2CVenueMap::FloorOf(const FString& Block) const
{
	const int32* Index = Map ? Map->LevelByBlock.Find(Block) : nullptr;
	return Index ? *Index : INDEX_NONE;
}

void SS2CVenueMap::Construct(const FArguments& Args)
{
	Selected = Args._Selected; Seat = Args._Seat; Floor = Args._Floor; OnPick = Args._OnPick;
	IsBlockSelectable = Args._IsBlockSelectable;
	OnPickSeat = Args._OnPickSeat;
	SetClipping(EWidgetClipping::ClipToBounds);
}

const SS2CVenueMap::FTheaterFloor* SS2CVenueMap::TheaterFloor() const
{
	const int32 Index = Floor.Get();
	return Map && Map->Floors.IsValidIndex(Index) ? Map->TheaterFloors.Find(Map->Floors[Index]) : nullptr;
}

const SS2CVenueMap::FSeatTile* SS2CVenueMap::HitSeat(const FTheaterFloor& Plan, const FVector2D& Local, const FVector2D& Size) const
{
	if (Size.X <= 16 || Size.Y <= 16) return nullptr;
	const FVector2D Point = ToData(Local, Size);
	const FSeatTile* Found = nullptr;
	double Best = FMath::Square(.32);
	for (const FSeatTile& Tile : Plan.Seats)
	{
		const double Distance = FVector2D::DistSquared(Point, FVector2D(Tile.Position));
		if (Distance < Best) { Best = Distance; Found = &Tile; }
	}
	return Found;
}

FVector2D SS2CVenueMap::ToLocal(const FVector2f& D, const FVector2D& Size) const
{
	const FMapData& M = *Map;
	const FTheaterFloor* Theater = TheaterFloor();
	const FVector2f Min = Theater ? Theater->Min : M.Min;
	const FVector2f Span = (Theater ? Theater->Max : M.Max) - Min;
	const double S = FMath::Min((Size.X - 16) / Span.X, (Size.Y - 16) / Span.Y);
	const FVector2D Off((Size.X - Span.X * S) / 2, (Size.Y - Span.Y * S) / 2);
	const FVector2D Base = Off + FVector2D(D.X - Min.X, D.Y - Min.Y) * S;
	return Pan + Base * K;
}

FVector2D SS2CVenueMap::ToData(const FVector2D& L, const FVector2D& Size) const
{
	const FMapData& M = *Map;
	const FTheaterFloor* Theater = TheaterFloor();
	const FVector2f Min = Theater ? Theater->Min : M.Min;
	const FVector2f Span = (Theater ? Theater->Max : M.Max) - Min;
	const double S = FMath::Min((Size.X - 16) / Span.X, (Size.Y - 16) / Span.Y);
	const FVector2D Off((Size.X - Span.X * S) / 2, (Size.Y - Span.Y * S) / 2);
	const FVector2D Base = (L - Pan) / K;
	return (Base - Off) / S + FVector2D(Min.X, Min.Y);
}

FString SS2CVenueMap::HitBlock(const FVector2D& L, const FVector2D& Size) const
{
	if (!Map || Size.X <= 16 || Size.Y <= 16) return FString();
	const FVector2D D = ToData(L, Size);
	const int32 F = Floor.Get();
	for (const FBlock& B : Map->Blocks)
	{
		if (FloorOf(B.Name) != F || (IsBlockSelectable.IsBound() && !IsBlockSelectable.Execute(B.Name))) continue;
		for (const FPoly& P : B.Polys) if (Inside(P.Pts, FVector2f(D))) return B.Name;
	}
	return FString();
}

void SS2CVenueMap::Zoom(float Factor, FVector2D About)
{
	const float NewK = FMath::Clamp(K * Factor, 1.f, 6.f);
	Pan = About - (About - Pan) * (NewK / K);
	K = NewK;
	if (K <= 1.f) { Pan = FVector2D::ZeroVector; return; }
	Pan.X = FMath::Clamp(Pan.X, LastSize.X - LastSize.X * K, 0.0);
	Pan.Y = FMath::Clamp(Pan.Y, LastSize.Y - LastSize.Y * K, 0.0);
}

FReply SS2CVenueMap::OnMouseButtonDown(const FGeometry& G, const FPointerEvent& E)
{
	if (E.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
	bDown = true; bMoved = false;
	DragFrom = G.AbsoluteToLocal(E.GetScreenSpacePosition());
	PanFrom = Pan;
	return FReply::Handled().CaptureMouse(SharedThis(this));
}

FReply SS2CVenueMap::OnMouseMove(const FGeometry& G, const FPointerEvent& E)
{
	const FVector2D L = G.AbsoluteToLocal(E.GetScreenSpacePosition());
	LastSize = G.GetLocalSize();
	if (bDown && K > 1.f && (bMoved || FVector2D::Distance(L, DragFrom) >= 4))
	{
		bMoved = true;
		Pan = PanFrom + (L - DragFrom);
		Pan.X = FMath::Clamp(Pan.X, LastSize.X - LastSize.X * K, 0.0);
		Pan.Y = FMath::Clamp(Pan.Y, LastSize.Y - LastSize.Y * K, 0.0);
		return FReply::Handled();
	}
		if (const FTheaterFloor* Theater = TheaterFloor())
	{
		const FSeatTile* Tile = HitSeat(*Theater, L, LastSize);
		Hover = Tile ? FString::Printf(TEXT("%s · %s · %d"), *Theater->Name, *Tile->Row, Tile->Num) : FString();
	}
	else Hover = HitBlock(L, LastSize);
	return FReply::Unhandled();
}

FReply SS2CVenueMap::OnMouseButtonUp(const FGeometry& G, const FPointerEvent& E)
{
	if (!bDown) return FReply::Unhandled();
	bDown = false;
	if (!bMoved)
	{
		const FVector2D L = G.AbsoluteToLocal(E.GetScreenSpacePosition());
		if (const FTheaterFloor* Theater = TheaterFloor())
		{
			if (const FSeatTile* Tile = HitSeat(*Theater, L, G.GetLocalSize()))
				OnPickSeat.ExecuteIfBound(Theater->Name, Tile->Row, Tile->Num);
		}
		else
		{
			const FString B = HitBlock(L, G.GetLocalSize());
			if (!B.IsEmpty()) OnPick.ExecuteIfBound(B);
		}
	}
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SS2CVenueMap::OnMouseWheel(const FGeometry& G, const FPointerEvent& E)
{
	LastSize = G.GetLocalSize();
	Zoom(FMath::Exp(E.GetWheelDelta() * .18f), G.AbsoluteToLocal(E.GetScreenSpacePosition()));
	return FReply::Handled();
}

FReply SS2CVenueMap::OnMouseButtonDoubleClick(const FGeometry& G, const FPointerEvent& E)
{
	LastSize = G.GetLocalSize();
	if (K > 1.f) ResetZoom(); else Zoom(2.5f, G.AbsoluteToLocal(E.GetScreenSpacePosition()));
	return FReply::Handled();
}

FCursorReply SS2CVenueMap::OnCursorQuery(const FGeometry&, const FPointerEvent&) const
{
	return FCursorReply::Cursor(!Hover.IsEmpty() ? EMouseCursor::Hand : K > 1.f ? EMouseCursor::GrabHand : EMouseCursor::Default);
}

int32 SS2CVenueMap::OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const
{
	const FVector2D Size = G.GetLocalSize();
	if (!Map || Size.X <= 16 || Size.Y <= 16) return Layer;
	const FMapData& M = *Map;
	const_cast<SS2CVenueMap*>(this)->LastSize = Size;
	const FTheaterFloor* Theater = TheaterFloor();
	const FVector2f Span = Theater ? Theater->Max - Theater->Min : M.Max - M.Min;
	const double S = FMath::Min((Size.X - 16) / Span.X, (Size.Y - 16) / Span.Y) * K;   // px per metre
	auto Local = [&](const TArray<FVector2f>& P) { TArray<FVector2D> L; for (const FVector2f& Q : P) L.Add(ToLocal(Q, Size)); return L; };
	auto Outline = [&](const TArray<FVector2D>& L, const FLinearColor& C, double W, int32 Lay)
	{
		TArray<FVector2f> Pts;
		for (const FVector2D& P : L) Pts.Add(FVector2f(P));
		if (!Pts.IsEmpty())
        {
            const FVector2f First = Pts[0];
            Pts.Add(First);
        }
		Lines(Out, Lay, G, Pts, C, float(FMath::Max(.5, W * S)));
	};
	auto FillRing = [&](const TArray<FVector2f>& P, const FLinearColor& C, int32 Lay) { FillPoly(Out, Lay, G, Local(P), Triangulate(P), C); };

	if (Theater)
	{
		FillPoly(Out, Layer, G, Local(Theater->Outline.Pts), Theater->Outline.Tris, Srgb(0x17171C));
		Outline(Local(Theater->Outline.Pts), Srgb(0x5C5C66), .1, Layer + 1);
		FillPoly(Out, Layer + 1, G, Local(Theater->Stage.Pts), Theater->Stage.Tris, Srgb(0xFF9745, .85f));
		const FVector2D SelectedSeat = Seat.Get();
		for (const FSeatTile& Tile : Theater->Seats)
		{
			const bool bSelected = Theater->Name == Selected.Get() && !SelectedSeat.ContainsNaN()
				&& FVector2D::DistSquared(SelectedSeat, FVector2D(Tile.Position)) < FMath::Square(.03);
			const FLinearColor Color = bSelected ? Srgb(0xFF9745) : Srgb(0x55555E);
			Disc(Out, Layer + 2, G, FVector2f(ToLocal(Tile.Position, Size)), float(.19 * S), Color, Color, 0.f);
		}
		return Layer + 2;
	}

	FillRing(M.Outer, Srgb(0x111114), Layer);
	Outline(Local(M.Outer), Srgb(0x3A3A40), .5, Layer + 1);
	FillRing(M.Field, Srgb(0x16201A), Layer + 1);
	Outline(Local(M.Field), Srgb(0x2C3D31), .5, Layer + 2);
	for (const TArray<FVector2f>& D : M.Decks) FillRing(D, Srgb(0xFF9745, .85f), Layer + 2);
	for (const TArray<FVector2f>& D : M.Steps) FillRing(D, Srgb(0xFF9745, .5f), Layer + 2);

	const FString Sel = Selected.Get();
	const int32 F = Floor.Get();
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	TSet<FString> Named;
	for (const FBlock& B : Map->Blocks)
	{
		if (FloorOf(B.Name) != F) continue;
		const bool bOn = B.Name == Sel, bHov = B.Name == Hover;
		const bool bSellable = !IsBlockSelectable.IsBound() || IsBlockSelectable.Execute(B.Name);
		for (const FPoly& P : B.Polys)
		{
			const TArray<FVector2D> L = Local(P.Pts);
			FillPoly(Out, Layer + 3, G, L, P.Tris, bOn ? Srgb(0xFF9745, .9f) : bHov ? Srgb(0x4A4A52) : Srgb(bSellable ? 0x26262B : 0x17171A));
			Outline(L, bOn ? Srgb(0xFFD2B0) : Srgb(0x5C5C66), bOn ? .6 : .35, Layer + 4);
		}
	}
	for (const FBlock& B : Map->Blocks)
	{
		if (FloorOf(B.Name) != F || Named.Contains(B.Name)) continue;
		Named.Add(B.Name);
		const bool bOn = B.Name == Sel;
		const float Metres = B.Level == TEXT("C") ? 1.5f : B.Level == TEXT("G") ? 1.7f : 2.6f;
		const FSlateFontInfo Font = Mono(float(Metres * S), 0.f, bOn ? 700 : 400);
		if (Font.Size < 2.5f) continue;
		const FVector2D Text = Measure->Measure(B.Name, Font);
		const FVector2D C = ToLocal(B.Centre, Size) - Text / 2;
		FSlateDrawElement::MakeText(Out, Layer + 5, G.ToPaintGeometry(FVector2f(Text), FSlateLayoutTransform(FVector2f(C))), B.Name, Font, ESlateDrawEffect::None, bOn ? FLinearColor::Black : Srgb(0xB9B9C2));
	}
	for (const FVector2f& Mast : M.Masts)
		Disc(Out, Layer + 5, G, FVector2f(ToLocal(Mast, Size)), float(.9 * S), Srgb(0x0B0B0D), Srgb(0xFF9745), float(.35 * S));

	const FVector2D St = Seat.Get();
	if (!St.ContainsNaN() && FloorOf(Sel) == F)
	{
		const FVector2D C = ToLocal(FVector2f(float(St.X), float(St.Y) - M.Dz), Size);
		Disc(Out, Layer + 6, G, FVector2f(C), float(1.1 * S), FLinearColor::White, FLinearColor::Black, float(.4 * S));
	}
	return Layer + 6;
}

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FS2CVenueMapInputTest, "Song2Concert.Venue.MapInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FS2CVenueMapInputTest::RunTest(const FString&)
{
	const FVector2D Size(345, 460);
	const FGeometry Geometry = FGeometry::MakeRoot(Size, FSlateLayoutTransform());
	int32 Floor = 0, Number = 0;
	FString Picked, Row;
	const S2C::FVenueCatalog* Catalog = nullptr;
	const TSharedRef<SS2CVenueMap> Widget = SNew(SS2CVenueMap)
		.Floor_Lambda([&] { return Floor; })
		.IsBlockSelectable_Lambda([&](const FString& Block) { return Catalog && Catalog->Rows.Contains(Block); })
		.OnPick_Lambda([&](const FString& Block) { Picked = Block; })
		.OnPickSeat_Lambda([&](const FString& Block, const FString& Label, int32 Seat)
		{
			Picked = Block;
			Row = Label;
			Number = Seat;
		});

	const auto Click = [&](FVector2f Data)
	{
		const FVector2D Pixel = Widget->ToLocal(Data, Size);
		const FVector2D RoundTrip = Widget->ToData(Pixel, Size);
		TestTrue(TEXT("Selected seat marker and pointer use the same projection"), RoundTrip.Equals(FVector2D(Data), .001));
		const FPointerEvent Event(0, Pixel, Pixel, TSet<FKey>{EKeys::LeftMouseButton}, EKeys::LeftMouseButton, 0, FModifierKeysState());
		Widget->OnMouseButtonDown(Geometry, Event);
		Widget->OnMouseButtonUp(Geometry, Event);
	};

	for (const S2C::FRoom& Room : S2C::FVenueCatalog::Rooms())
	{
		Catalog = &S2C::FVenueCatalog::For(Room);
		Widget->SetMapKey(Room.MapKey);
		TestEqual(Room.Map + TEXT(" map visibility"), Widget->HasMap(), !Room.MapKey.IsEmpty());
		if (!Widget->HasMap()) continue;
		for (Floor = 0; Floor < Widget->Floors().Num(); ++Floor)
		{
			Picked.Reset();
			Row.Reset();
			Number = 0;
			const FString Label = Widget->Floors()[Floor];
			if (const auto* Plan = Widget->TheaterFloor())
			{
				const auto* Tile = Plan->Seats.FindByPredicate([&](const auto& Seat)
				{
					return !(Room.Mode == TEXT("op") && Label == TEXT("1F")) || Seat.Row == TEXT("OP 1");
				});
				if (!TestNotNull(Room.Map + TEXT(" selectable theater seat"), Tile)) continue;
				Click(Tile->Position);
				TestEqual(Room.Map + TEXT(" picked floor"), Picked, Label);
				TestEqual(Room.Map + TEXT(" picked row"), Row, Tile->Row);
				TestEqual(Room.Map + TEXT(" picked seat"), Number, Tile->Num);
			}
			else
			{
				const auto* Block = Widget->Map->Blocks.FindByPredicate([&](const auto& B)
				{
					return Widget->FloorOf(B.Name) == Floor && Catalog->Rows.Contains(B.Name)
						&& Widget->HitBlock(Widget->ToLocal(B.Centre, Size), Size) == B.Name;
				});
				if (!TestNotNull(Room.Map + TEXT(" selectable block on ") + Label, Block)) continue;
				Click(Block->Centre);
				TestEqual(Room.Map + TEXT(" picked block"), Picked, Block->Name);
			}
		}
	}
	return !HasAnyErrors();
}
#endif
