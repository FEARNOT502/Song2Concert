#include "App/S2CUiStyle.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/CompositeFont.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"

namespace
{
	struct FFonts
	{
		TSharedPtr<FCompositeFont> Tight, Mono, Serif;

		FFonts()
		{
			const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("NonAssets/Fonts"));
			const FString Win = FPlatformMisc::GetEnvironmentVariable(TEXT("WINDIR")) / TEXT("Fonts");
			const FString Last = FPaths::ConvertRelativePathToFull(FPaths::EngineContentDir() / TEXT("Slate/Fonts/DroidSansFallback.ttf"));
			auto Pick = [](std::initializer_list<FString> Paths) { for (const FString& P : Paths) if (FPaths::FileExists(P)) return P; return FString(); };
			const FString Korean = Pick({ Win / TEXT("malgun.ttf"), Last });
			const FString KoreanBold = Pick({ Win / TEXT("malgunbd.ttf"), Korean });
			const FString KoreanLight = Pick({ Win / TEXT("malgunsl.ttf"), Korean });
			const FString Symbol = Pick({ Win / TEXT("seguisym.ttf"), Last });

			// Chrome on Windows (DirectWrite) does not snap the outlines across; FreeType's light hinting is the nearest.
			// -S2CFontHinting=default|light|none for comparisons.
			FString HintArg = TEXT("light");
			FParse::Value(FCommandLine::Get(), TEXT("S2CFontHinting="), HintArg);
			const EFontHinting Hint = HintArg == TEXT("none") ? EFontHinting::None : HintArg == TEXT("default") ? EFontHinting::Default : EFontHinting::AutoLight;
			auto Make = [&](std::initializer_list<TPair<const TCHAR*, const TCHAR*>> Faces)
			{
				TSharedPtr<FCompositeFont> F = MakeShared<FCompositeFont>();
				for (const auto& [Name, File] : Faces)
				{
					F->DefaultTypeface.AppendFont(Name, Dir / File, Hint, EFontLoadingPolicy::LazyLoad);
				}
				// Hangul, kana and CJK: Chrome's fallback on Windows (Malgun Gothic)
				FCompositeSubFont Cjk;
				for (const FInt32Range& R : { FInt32Range(0x1100, 0x1200), FInt32Range(0x2E80, 0xA000), FInt32Range(0xAC00, 0xD7B0), FInt32Range(0xF900, 0xFB00), FInt32Range(0xFF00, 0xFFF0) })
				{
					Cjk.CharacterRanges.Add(R);
				}
				for (const auto& [Name, File] : Faces)
				{
					const FString N(Name);
					Cjk.Typeface.AppendFont(Name, N.Contains(TEXT("Bold")) ? KoreanBold : N.Contains(TEXT("Light")) ? KoreanLight : Korean, Hint, EFontLoadingPolicy::LazyLoad);
				}
				F->SubTypefaces.Add(Cjk);
				// what the faces lack (the transport's ⏮ ⏭ ⏸, ✕ ...): Segoe UI Symbol, as Chrome picks it
				for (const auto& [Name, File] : Faces) F->FallbackTypeface.Typeface.AppendFont(Name, Symbol, Hint, EFontLoadingPolicy::LazyLoad);
				return F;
			};
			Tight = Make({ { TEXT("Regular"), TEXT("InterTight-400.ttf") }, { TEXT("ExtraLight"), TEXT("InterTight-200.ttf") }, { TEXT("Light"), TEXT("InterTight-300.ttf") },
				{ TEXT("Medium"), TEXT("InterTight-500.ttf") }, { TEXT("SemiBold"), TEXT("InterTight-600.ttf") }, { TEXT("Bold"), TEXT("InterTight-700.ttf") },
				{ TEXT("ExtraLightItalic"), TEXT("InterTight-200Italic.ttf") }, { TEXT("LightItalic"), TEXT("InterTight-300Italic.ttf") } });
			Mono = Make({ { TEXT("Regular"), TEXT("JetBrainsMono-400.ttf") }, { TEXT("Light"), TEXT("JetBrainsMono-300.ttf") }, { TEXT("Medium"), TEXT("JetBrainsMono-500.ttf") },
				{ TEXT("SemiBold"), TEXT("JetBrainsMono-500.ttf") }, { TEXT("Bold"), TEXT("JetBrainsMono-500.ttf") } });
			Serif = Make({ { TEXT("Regular"), TEXT("InstrumentSerif-400.ttf") }, { TEXT("Italic"), TEXT("InstrumentSerif-400Italic.ttf") } });
		}
	};

	const FFonts& Fonts() { static FFonts F; return F; }

	FName WeightName(int32 W, bool bItalic)
	{
		const TCHAR* N = W <= 250 ? TEXT("ExtraLight") : W <= 350 ? TEXT("Light") : W <= 450 ? TEXT("Regular") : W <= 550 ? TEXT("Medium") : W <= 650 ? TEXT("SemiBold") : TEXT("Bold");
		return bItalic ? FName(FString(N) + TEXT("Italic")) : FName(N);
	}
}

FLinearColor S2CUi::Srgb(uint32 Rgb, float Alpha)
{
	FLinearColor C = FLinearColor::FromSRGBColor(FColor((Rgb >> 16) & 255, (Rgb >> 8) & 255, Rgb & 255));
	C.A = Alpha;
	return C;
}

FLinearColor S2CUi::White(float Alpha) { return FLinearColor(1, 1, 1, Alpha); }

FSlateFontInfo S2CUi::Font(EFace Face, float Px, int32 Weight, float Tracking, bool bItalic)
{
	const FFonts& F = Fonts();
	const TSharedPtr<FCompositeFont>& C = Face == EFace::Tight ? F.Tight : Face == EFace::Mono ? F.Mono : F.Serif;
	// Chrome's DirectWrite text reads heavier than FreeType's at small sizes; -S2CTextWeightBoost=<n> lifts the
	// small monospace labels by n, 100 by default (the face's advance does not change with its weight).
	static const int32 Boost = [] { int32 B = 100; FParse::Value(FCommandLine::Get(), TEXT("S2CTextWeightBoost="), B); return B; }();
	if (Face == EFace::Mono && Px <= 13.5f) Weight = FMath::Min(Weight + Boost, 500);
	// Slate sizes are points at 96 dpi
	FSlateFontInfo Info(C, Px * .75f, Face == EFace::Serif ? FName(bItalic ? TEXT("Italic") : TEXT("Regular")) : WeightName(Weight, bItalic));
	// Slate adds trunc(LetterSpacing * points / 1000) whole pixels after each glyph and rounds every advance to a
	// pixel; CSS adds the fractional tracking to a fractional advance. Pick the whole pixel that keeps the pitch
	// nearest the browser's: for the monospace, the advance's own rounding is folded in.
	const float Pt = Info.Size;
	float Target = Tracking * Px;
	if (Face == EFace::Mono) Target += .6f * Px - FMath::RoundToFloat(.6f * Px);
	const int32 N = FMath::RoundToInt(Target);
	Info.LetterSpacing = N == 0 ? 0 : N > 0 ? FMath::CeilToInt((N + .02f) * 1000.f / Pt) : FMath::FloorToInt((N - .02f) * 1000.f / Pt);
	return Info;
}

const FSlateBrush* S2CUi::Fill(const FLinearColor& C)
{
	static TMap<uint32, TUniquePtr<FSlateColorBrush>> Cache;
	TUniquePtr<FSlateColorBrush>& B = Cache.FindOrAdd(C.ToFColor(false).DWColor());
	if (!B) B = MakeUnique<FSlateColorBrush>(C);
	return B.Get();
}

const FSlateBrush* S2CUi::Box(const FLinearColor& Line, const FLinearColor& Inside, float Radius, float Width)
{
	static TMap<FString, TUniquePtr<FSlateRoundedBoxBrush>> Cache;
	const FString Key = FString::Printf(TEXT("%08x/%08x/%.1f/%.1f"), Line.ToFColor(false).DWColor(), Inside.ToFColor(false).DWColor(), Radius, Width);
	TUniquePtr<FSlateRoundedBoxBrush>& B = Cache.FindOrAdd(Key);
	if (!B) B = MakeUnique<FSlateRoundedBoxBrush>(Inside, Radius, Line, Width);
	return B.Get();
}

const FButtonStyle& S2CUi::Flat(float Hover, float Radius)
{
	static TMap<int32, FButtonStyle> Cache;
	const int32 Key = FMath::RoundToInt(Hover * 1000) * 100 + FMath::RoundToInt(Radius);
	if (FButtonStyle* S = Cache.Find(Key)) return *S;
	FButtonStyle B;
	B.SetNormal(FSlateNoResource());
	if (Radius > 0)
	{
		B.SetHovered(FSlateRoundedBoxBrush(White(Hover), Radius));
		B.SetPressed(FSlateRoundedBoxBrush(White(Hover * 2), Radius));
	}
	else
	{
		B.SetHovered(FSlateColorBrush(White(Hover)));
		B.SetPressed(FSlateColorBrush(White(Hover * 2)));
	}
	B.SetDisabled(FSlateNoResource());
	B.SetNormalPadding(FMargin(0));
	B.SetPressedPadding(FMargin(0));
	return Cache.Add(Key, B);
}

const FTableRowStyle& S2CUi::Row()
{
	static FTableRowStyle S = []
	{
		FTableRowStyle R = FCoreStyle::Get().GetWidgetStyle<FTableRowStyle>("TableView.Row");
		const FSlateNoResource None;
		const FSlateColorBrush Hover(White(.05f));
		R.SetEvenRowBackgroundBrush(None).SetOddRowBackgroundBrush(None)
			.SetEvenRowBackgroundHoveredBrush(Hover).SetOddRowBackgroundHoveredBrush(Hover)
			.SetActiveBrush(None).SetActiveHoveredBrush(Hover).SetInactiveBrush(None).SetInactiveHoveredBrush(Hover)
			.SetSelectorFocusedBrush(None).SetActiveHighlightedBrush(None).SetInactiveHighlightedBrush(None)
			.SetTextColor(FSlateColor(N300())).SetSelectedTextColor(FSlateColor(FLinearColor::White))
			.SetDropIndicator_Above(FSlateColorBrush(Accent())).SetDropIndicator_Onto(FSlateColorBrush(Srgb(0xFF9745, .25f))).SetDropIndicator_Below(FSlateColorBrush(Accent()));
		return R;
	}();
	return S;
}

const FScrollBarStyle& S2CUi::ScrollBar()
{
	static FScrollBarStyle S = []
	{
		FScrollBarStyle B = FCoreStyle::Get().GetWidgetStyle<FScrollBarStyle>("ScrollBar");
		const FSlateNoResource None;
		B.SetVerticalBackgroundImage(None).SetHorizontalBackgroundImage(None)
			.SetNormalThumbImage(FSlateColorBrush(White(.12f))).SetHoveredThumbImage(FSlateColorBrush(White(.25f))).SetDraggedThumbImage(FSlateColorBrush(White(.3f)))
			.SetVerticalTopSlotImage(None).SetVerticalBottomSlotImage(None).SetHorizontalTopSlotImage(None).SetHorizontalBottomSlotImage(None);
		B.SetThickness(4.f);
		return B;
	}();
	return S;
}

const FEditableTextBoxStyle& S2CUi::Input()
{
	static FEditableTextBoxStyle S = []
	{
		FEditableTextBoxStyle E = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
		const FSlateRoundedBoxBrush Normal(Panel(), 0.f, White(.15f), 1.f), Focus(Panel(), 0.f, Accent(), 1.f);
		E.SetBackgroundImageNormal(Normal).SetBackgroundImageHovered(Normal).SetBackgroundImageFocused(Focus).SetBackgroundImageReadOnly(Normal);
		E.SetForegroundColor(FSlateColor(FLinearColor::White)).SetFocusedForegroundColor(FSlateColor(FLinearColor::White));
		E.SetPadding(FMargin(10, 7));
		E.SetFont(Tight(13));
		return E;
	}();
	return S;
}

const FComboBoxStyle& S2CUi::Select()
{
	static FComboBoxStyle S = []
	{
		FComboBoxStyle C = FCoreStyle::Get().GetWidgetStyle<FComboBoxStyle>("ComboBox");
		FComboButtonStyle B = C.ComboButtonStyle;
		FButtonStyle Btn;
		const FSlateRoundedBoxBrush Normal(Panel(), 0.f, White(.2f), 1.f), Hover(Panel(), 0.f, White(.4f), 1.f);
		Btn.SetNormal(Normal).SetHovered(Hover).SetPressed(Hover).SetDisabled(Normal).SetNormalPadding(FMargin(8, 6)).SetPressedPadding(FMargin(8, 6));
		B.SetButtonStyle(Btn);
		B.SetDownArrowImage(FSlateNoResource());
		B.SetMenuBorderBrush(FSlateRoundedBoxBrush(Panel(), 0.f, White(.2f), 1.f));
		B.SetMenuBorderPadding(FMargin(0));
		C.SetComboButtonStyle(B);
		C.SetContentPadding(FMargin(0));
		C.SetMenuRowPadding(FMargin(8, 4));
		return C;
	}();
	return S;
}
