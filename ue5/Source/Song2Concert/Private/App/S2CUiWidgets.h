#pragma once

// Small widgets the web app draws itself: BottomTransport's 1 px slider, the brand mark and the effects lamp
// (TopBar.jsx SVGs), and DomeBlockMap.jsx's seating plan.

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"

DECLARE_DELEGATE_OneParam(FS2COnFloat, float);
DECLARE_DELEGATE_OneParam(FS2COnBlock, const FString&);

/** BottomTransport.jsx Slider: a 1 px line (white/15), its fill, a round knob; drag anywhere on it. */
class SS2CLineSlider : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SS2CLineSlider) : _Max(1.f), _Knob(10.f), _FillFrom(FLinearColor::White), _FillTo(FLinearColor::White), _KnobColor(FLinearColor::White) {}
		SLATE_ATTRIBUTE(float, Value)
		SLATE_ARGUMENT(float, Max)
		SLATE_ARGUMENT(float, Knob)
		SLATE_ARGUMENT(FLinearColor, FillFrom)
		SLATE_ARGUMENT(FLinearColor, FillTo)
		SLATE_ARGUMENT(FLinearColor, KnobColor)
		SLATE_EVENT(FS2COnFloat, OnChanged)
		SLATE_EVENT(FS2COnFloat, OnCommit)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&, int32, const FWidgetStyle&, bool) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(60, 24); }
	virtual FReply OnMouseButtonDown(const FGeometry& G, const FPointerEvent& E) override;
	virtual FReply OnMouseMove(const FGeometry& G, const FPointerEvent& E) override;
	virtual FReply OnMouseButtonUp(const FGeometry& G, const FPointerEvent& E) override;
	virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override { return FCursorReply::Cursor(EMouseCursor::Hand); }

private:
	float At(const FGeometry& G, const FPointerEvent& E) const;
	TAttribute<float> Value;
	float Max = 1.f, Knob = 10.f, Dragged = 0.f;
	bool bDragging = false;
	FLinearColor FillFrom, FillTo, KnobColor;
	FS2COnFloat OnChanged, OnCommit;
};

/** TopBar.jsx's BrandMark ("wave to hall arc") and EffectsMark (a lamp, its rays out when off), and SoundInfo.jsx's
 *  drawn question mark (Help, a 12 px view box). */
class SS2CMark : public SLeafWidget
{
public:
	enum class EKind : uint8 { Brand, Effects, Help, Chevron, Spinner };
	SLATE_BEGIN_ARGS(SS2CMark) : _Kind(EKind::Brand), _Size(22.f), _On(true), _Color(FLinearColor::White) {}
		SLATE_ARGUMENT(EKind, Kind)
		SLATE_ARGUMENT(float, Size)
		SLATE_ATTRIBUTE(bool, On)
		SLATE_ATTRIBUTE(FLinearColor, Color)
	SLATE_END_ARGS()
	void Construct(const FArguments& Args) { Kind = Args._Kind; Size = Args._Size; On = Args._On; Color = Args._Color; }
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&, int32, const FWidgetStyle&, bool) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(Size, Size); }

private:
	EKind Kind = EKind::Brand;
	float Size = 22.f;
	TAttribute<bool> On;
	TAttribute<FLinearColor> Color;
};

/** DomeBlockMap.jsx: one floor of the Tokyo Dome's blocks in plan (the outfield at the top), the stage, the chosen
 *  block in the accent with its seat marked; a click picks a block; the wheel / a double click zoom, a drag pans. */
class SS2CDomeMap : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SS2CDomeMap) {}
		SLATE_ATTRIBUTE(FString, Selected)
		SLATE_ATTRIBUTE(FVector2D, Seat)      // app metres (x, z); NaN = none
		SLATE_ATTRIBUTE(int32, Floor)         // 0 1F, 1 balcony, 2 2F
		SLATE_EVENT(FS2COnBlock, OnPick)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&, int32, const FWidgetStyle&, bool) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(345, 460); }
	virtual FReply OnMouseButtonDown(const FGeometry& G, const FPointerEvent& E) override;
	virtual FReply OnMouseMove(const FGeometry& G, const FPointerEvent& E) override;
	virtual FReply OnMouseButtonUp(const FGeometry& G, const FPointerEvent& E) override;
	virtual FReply OnMouseWheel(const FGeometry& G, const FPointerEvent& E) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& G, const FPointerEvent& E) override;
	virtual void OnMouseLeave(const FPointerEvent& E) override { Hover.Reset(); }
	virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override;

	void Zoom(float Factor, FVector2D About);
	void ZoomCentre(float Factor) { Zoom(Factor, LastSize / 2); }
	void ResetZoom() { K = 1.f; Pan = FVector2D::ZeroVector; }
	float GetZoom() const { return K; }
	FString GetHover() const { return Hover; }
	/** The floor a block stands on (FLOORS in DomeBlockMap.jsx), -1 when unknown. */
	static int32 FloorOf(const FString& Block);

private:
	struct FPoly { TArray<FVector2f> Pts; TArray<int32> Tris; };
	struct FBlock { FString Name, Level; FVector2f Centre; TArray<FPoly> Polys; };
	static const TArray<FBlock>& Blocks();
	FVector2D ToLocal(const FVector2f& Data, const FVector2D& Size) const;
	FVector2D ToData(const FVector2D& Local, const FVector2D& Size) const;
	FString HitBlock(const FVector2D& Local, const FVector2D& Size) const;

	TAttribute<FString> Selected;
	TAttribute<FVector2D> Seat;
	TAttribute<int32> Floor;
	FS2COnBlock OnPick;
	FString Hover;
	float K = 1.f;
	FVector2D Pan = FVector2D::ZeroVector, DragFrom = FVector2D::ZeroVector, PanFrom = FVector2D::ZeroVector, LastSize = FVector2D(345, 460);
	bool bDown = false, bMoved = false;
};
