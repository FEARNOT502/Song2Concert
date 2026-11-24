#pragma once

// The web app's look in Slate: its fonts (Inter Tight, JetBrains Mono, Instrument Serif, from Content/NonAssets/Fonts,
// with the same fallbacks Chrome uses on Windows: Malgun Gothic for Korean, Segoe UI Symbol for the transport's
// glyphs), Tailwind's neutral greys, the accent, and sizes in CSS pixels (a 1920 x 1080 window is 1:1).

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"

namespace S2CUi
{
	FLinearColor Srgb(uint32 Rgb, float Alpha = 1.f);
	FLinearColor White(float Alpha);

	// Tailwind
	inline const FLinearColor& Accent() { static const FLinearColor C = Srgb(0xFF9745); return C; }
	inline const FLinearColor& N200() { static const FLinearColor C = Srgb(0xE5E5E5); return C; }
	inline const FLinearColor& N300() { static const FLinearColor C = Srgb(0xD4D4D4); return C; }
	inline const FLinearColor& N400() { static const FLinearColor C = Srgb(0xA3A3A3); return C; }
	inline const FLinearColor& N500() { static const FLinearColor C = Srgb(0x737373); return C; }
	inline const FLinearColor& N600() { static const FLinearColor C = Srgb(0x525252); return C; }
	inline const FLinearColor& N700() { static const FLinearColor C = Srgb(0x404040); return C; }
	inline const FLinearColor& Cream() { static const FLinearColor C = Srgb(0xF3ECDC); return C; }
	inline const FLinearColor& Panel() { static const FLinearColor C = Srgb(0x0A0A0A); return C; }

	enum class EFace : uint8 { Tight, Mono, Serif };
	/** Px: CSS pixels; Tracking: letter spacing in em (Tailwind tracking-[0.2em] = .2); Weight: 200..700. */
	FSlateFontInfo Font(EFace Face, float Px, int32 Weight = 400, float Tracking = 0.f, bool bItalic = false);
	inline FSlateFontInfo Mono(float Px, float Tracking = 0.f, int32 Weight = 400) { return Font(EFace::Mono, Px, Weight, Tracking); }
	inline FSlateFontInfo Tight(float Px, int32 Weight = 400, float Tracking = 0.f) { return Font(EFace::Tight, Px, Weight, Tracking); }

	const FSlateBrush* Fill(const FLinearColor& C);
	/** A box with a 1 px border (Line), its inside (Inside), corner radius in px. */
	const FSlateBrush* Box(const FLinearColor& Line, const FLinearColor& Inside = FLinearColor::Transparent, float Radius = 0.f, float Width = 1.f);
	/** hover:bg-white/{Hover}, rounded by Radius px */
	const FButtonStyle& Flat(float Hover = .05f, float Radius = 0.f);
	/** The pixels Slate adds after each glyph for this font; CSS adds them after the last one as well. */
	inline float Trailing(const FSlateFontInfo& F) { return F.LetterSpacing ? float(int32(F.LetterSpacing * F.Size / 1000.f)) : 0.f; }
	const FTableRowStyle& Row();
	const FScrollBarStyle& ScrollBar();
	const FEditableTextBoxStyle& Input();
	const FComboBoxStyle& Select();
}
