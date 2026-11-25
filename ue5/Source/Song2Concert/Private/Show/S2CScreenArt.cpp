#include "Show/S2CScreenArt.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "ImageUtils.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Misc/FileHelper.h"
#include "Modules/ModuleManager.h"
#include "Rendering/SlateRenderer.h"
#include "TextureResource.h"

namespace
{
	float Smooth(float A, float B, float X) { return FMath::SmoothStep(A, B, X); }

	// The wall is composed the way a 2D canvas is, on sRGB values: the textures are read and the target written
	// without conversion, so alpha blends in gamma space like the browser's (the LED material decodes it).
	FLinearColor Raw(FColor C, float Alpha = 1.f) { FLinearColor L = C.ReinterpretAsLinear(); L.A = Alpha; return L; }

	// A transient texture from sRGB pixels (BGRA8), one mip, read as stored.
	UTexture2D* MakeTexture(const TArray<FColor>& Pixels, int32 W, int32 H, bool bSrgb = false)
	{
		UTexture2D* T = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
		if (!T) return nullptr;
		T->SRGB = bSrgb;
		T->Filter = TF_Bilinear;
		T->AddressX = T->AddressY = TA_Clamp;
		void* Data = T->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Data, Pixels.GetData(), Pixels.Num() * sizeof(FColor));
		T->GetPlatformData()->Mips[0].BulkData.Unlock();
		T->UpdateResource();
		return T;
	}

	TArray<FColor> Resize(const S2C::FSleeve& S, int32 N)
	{
		TArray<FColor> Out;
		if (N == S.Size) return S.Pixels;
		FImageUtils::ImageResize(S.Size, S.Size, S.Pixels, N, N, Out, false, false);
		return Out;
	}

	// canvas filter saturate(1.3): CSS's matrix, on sRGB values
	FColor Saturate(FColor C, float K)
	{
		const float R = C.R / 255.f, G = C.G / 255.f, B = C.B / 255.f;
		const float r = (.213f + .787f * K) * R + (.715f - .715f * K) * G + (.072f - .072f * K) * B;
		const float g = (.213f - .213f * K) * R + (.715f + .285f * K) * G + (.072f - .072f * K) * B;
		const float b = (.213f - .213f * K) * R + (.715f - .715f * K) * G + (.072f + .928f * K) * B;
		auto Q = [](float V) { return uint8(FMath::Clamp(FMath::RoundToInt(V * 255.f), 0, 255)); };
		return FColor(Q(r), Q(g), Q(b), 255);
	}

	struct FText2
	{
		FSlateFontInfo Font;
		TSharedPtr<FSlateFontMeasure> Measure;
		float Tracking = 0.f;   // px between letters (canvas letterSpacing); the canvas text item ignores Slate's own
		float Width(const FString& S) const
		{
			if (S.IsEmpty()) return 0.f;
			return float(Measure->Measure(S, Font).X) + Tracking * S.Len();
		}
		// distance from the top of a drawn line to its alphabetic baseline
		float Ascent() const { return float(Measure->GetMaxCharacterHeight(Font) + Measure->GetBaseline(Font)); }
	};

	bool IsCjk(TCHAR C)
	{
		return (C >= 0x2e80 && C <= 0x9fff) || (C >= 0xf900 && C <= 0xfaff) || (C >= 0xff00 && C <= 0xffef);
	}

	// core.js wrapText: at spaces (Korean too, word by word) and between any two CJK characters; a word
	// wider than a line broken where it has to be; what does not fit cut, the last line ending in …
	TArray<FString> Wrap(const FText2& T, const FString& Text, float MaxW, int32 MaxLines)
	{
		TArray<FString> Tokens;
		const FString S = Text.TrimStartAndEnd();
		for (int32 i = 0; i < S.Len();)
		{
			const TCHAR C = S[i];
			int32 j = i + 1;
			if (FChar::IsWhitespace(C)) while (j < S.Len() && FChar::IsWhitespace(S[j])) ++j;
			else if (!IsCjk(C)) while (j < S.Len() && !FChar::IsWhitespace(S[j]) && !IsCjk(S[j])) ++j;
			Tokens.Add(S.Mid(i, j - i));
			i = j;
		}
		TArray<FString> Lines;
		FString Line;
		auto Fits = [&](const FString& X) { return T.Width(X) <= MaxW; };
		auto Push = [&]() { const FString L = Line.TrimStartAndEnd(); if (!L.IsEmpty()) Lines.Add(L); Line.Reset(); };
		for (const FString& Tok : Tokens)
		{
			if (FChar::IsWhitespace(Tok[0])) { if (!Line.IsEmpty()) Line += TEXT(" "); continue; }
			if (Fits(Line + Tok)) { Line += Tok; continue; }
			Push();
			if (Fits(Tok)) { Line = Tok; continue; }
			for (TCHAR Ch : Tok) { if (!Line.IsEmpty() && !Fits(Line + Ch)) Push(); Line.AppendChar(Ch); }
		}
		Push();
		if (Lines.Num() <= MaxLines) return Lines;
		Lines.SetNum(MaxLines);
		FString Last = Lines.Last();
		while (!Last.IsEmpty() && !Fits(Last.TrimEnd() + TEXT("…"))) Last.LeftChopInline(1);
		Lines.Last() = Last.TrimEnd() + TEXT("…");
		return Lines;
	}
}

float S2C::FSleeve::Expo() const
{
	const float Key = .2126f * Average.R + .7152f * Average.G + .0722f * Average.B;
	return 1.f - .45f * Smooth(.2f, .75f, Key);
}

bool S2C::DecodeSleeve(const TArray<uint8>& Encoded, FSleeve& Out, int32 MaxSize)
{
	Out = {};
	if (Encoded.Num() < 8) return false;
	IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const EImageFormat Format = Module.DetectImageFormat(Encoded.GetData(), Encoded.Num());
	if (Format == EImageFormat::Invalid) return false;
	TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(Format);
	TArray64<uint8> Raw;
	if (!Wrapper || !Wrapper->SetCompressed(Encoded.GetData(), Encoded.Num()) || !Wrapper->GetRaw(ERGBFormat::BGRA, 8, Raw)) return false;
	const int32 W = Wrapper->GetWidth(), H = Wrapper->GetHeight(), S = FMath::Min(W, H);
	if (S <= 0) return false;
	// centre square (art.js loadSleeve), then at most MaxSize across
	TArray<FColor> Square;
	Square.SetNumUninitialized(S * S);
	const FColor* Src = reinterpret_cast<const FColor*>(Raw.GetData());
	const int32 X0 = (W - S) / 2, Y0 = (H - S) / 2;
	for (int32 y = 0; y < S; ++y) FMemory::Memcpy(&Square[y * S], &Src[(Y0 + y) * W + X0], S * sizeof(FColor));
	const int32 N = FMath::Min(S, MaxSize);
	if (N != S) FImageUtils::ImageResize(S, S, Square, N, N, Out.Pixels, false, false);
	else Out.Pixels = MoveTemp(Square);
	Out.Size = N;
	double R = 0, G = 0, B = 0;
	for (FColor& C : Out.Pixels) { C.A = 255; R += C.R; G += C.G; B += C.B; }
	const double K = 1.0 / (255.0 * Out.Pixels.Num());
	Out.Average = FLinearColor::FromSRGBColor(FColor(uint8(R * K * 255 + .5), uint8(G * K * 255 + .5), uint8(B * K * 255 + .5)));
	return true;
}

bool S2C::LoadSleeveFile(const FString& Path, FSleeve& Out, int32 MaxSize)
{
	TArray<uint8> Bytes;
	return FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent) && DecodeSleeve(Bytes, Out, MaxSize);
}

UTextureRenderTarget2D* S2C::MakeScreenTarget(UObject* Outer, float Aspect, int32 Width)
{
	UTextureRenderTarget2D* RT = NewObject<UTextureRenderTarget2D>(Outer);
	RT->RenderTargetFormat = RTF_RGBA8;
	RT->bForceLinearGamma = true;     // holds sRGB values, decoded by M_S2C_LedScreen
	RT->ClearColor = FLinearColor::Black;
	RT->bAutoGenerateMips = true;
	RT->Filter = TF_Trilinear;
	RT->MipsSamplerFilter = TF_Trilinear;
	RT->LODGroup = TEXTUREGROUP_World;
	RT->LODBias = 0;
	RT->AddressX = RT->AddressY = TA_Clamp;
	RT->InitAutoFormat(Width, FMath::Max(1, FMath::RoundToInt(Width / Aspect)));
	RT->UpdateResourceImmediate(true);
	return RT;
}

bool S2C::DrawScreen(UObject* WorldContext, UTextureRenderTarget2D* Target, const FSleeve& Sleeve, const FScreenText& Text, const FScreenFonts& Fonts)
{
	if (!Target || !Sleeve.IsValid() || !Fonts.Sans || !Fonts.Mono || !FSlateApplication::IsInitialized()) return false;
	FSlateRenderer* Renderer = FSlateApplication::Get().GetRenderer();
	if (!Renderer) return false;
	const TSharedRef<FSlateFontMeasure> Measure = Renderer->GetFontMeasureService();

	const float W = float(Target->SizeX), H = float(Target->SizeY), Aspect = W / H;
	const float Key = .2126f * Sleeve.Average.R + .7152f * Sleeve.Average.G + .0722f * Sleeve.Average.B;

	// layout (core.js screenContent)
	const bool bWide = Aspect >= 2.4f, bTall = Aspect < .95f;
	const float S = bWide ? H * .78f : bTall ? FMath::Min(W * .8f, H * .58f) : FMath::Min(H * .52f, W * .5f);
	const float FsLabel = S * (bWide ? .07f : .062f), FsTitle = S * (bWide ? .18f : bTall ? .15f : .19f), FsArtist = S * (bWide ? .088f : bTall ? .075f : .085f);
	const float MaxW = bWide ? W - (W / 2 + H * .22f) - S * .08f : W * .86f;
	// Slate sizes are points at 96 dpi; the canvas sizes are pixels (em)
	auto Font = [&](const UFont* F, float Px, FName Face, int32 Spacing)
	{
		FText2 T{ FSlateFontInfo(F, Px * .75f, Face), Measure };
		T.Tracking = Px * Spacing / 1000.f;
		return T;
	};
	bool bAsciiArtist = true;
	for (TCHAR C : Text.Artist) bAsciiArtist &= C <= 0x7e;
	const FText2 TitleFont = Font(Fonts.Sans, FsTitle, TEXT("Light"), 0);
	const FText2 LabelFont = Font(Fonts.Mono, FsLabel, NAME_None, 300);
	// the mono face has no Hangul or kana: such a name is set in the sans with the same tracking
	const FText2 ArtistFont = bAsciiArtist ? Font(Fonts.Mono, FsArtist, NAME_None, 120) : Font(Fonts.Sans, FsArtist, TEXT("Regular"), 120);
	const TArray<FString> Title = Wrap(TitleFont, Text.Title, MaxW, 2);
	const TArray<FString> Artist = Text.Artist.IsEmpty() ? TArray<FString>() : Wrap(ArtistFont, Text.Artist, MaxW, 1);
	const float Lh = FsTitle * 1.12f;
	const float TypeH = (Text.Label.IsEmpty() ? 0.f : FsLabel * 1.9f) + Title.Num() * Lh + (Artist.Num() ? FsArtist * 1.9f : 0.f);
	const float X = bWide ? W / 2 - S - H * .22f : (W - S) / 2;
	const float Y = bWide ? (H - S) / 2 : FMath::Max(H * .05f, (H - (S + S * .07f + TypeH)) / 2);

	// textures for this wall
	const int32 Cs = FMath::Clamp(FMath::RoundToInt(S), 16, Sleeve.Size);
	UTexture2D* Cover = MakeTexture(Resize(Sleeve, Cs), Cs, Cs);
	// the blurred bleed: the sleeve brought down to a few texels and drawn large (blur ≈ 3 % of the width)
	constexpr int32 Bs = 20;
	TArray<FColor> Bleed = Resize(Sleeve, Bs);
	for (FColor& C : Bleed) C = Saturate(C, 1.3f);
	UTexture2D* BleedTex = MakeTexture(Bleed, Bs, Bs);
	// the vignette: black, alpha 0.15 inside H*0.2 rising to 0.85 at max(W,H)*0.7
	const int32 Vw = 160, Vh = FMath::Max(8, FMath::RoundToInt(Vw / Aspect));
	TArray<FColor> Vig;
	Vig.SetNumUninitialized(Vw * Vh);
	const float R0 = H * .2f, R1 = FMath::Max(W, H) * .7f;
	for (int32 y = 0; y < Vh; ++y)
		for (int32 x = 0; x < Vw; ++x)
		{
			const float Px = (x + .5f) / Vw * W - W / 2, Py = (y + .5f) / Vh * H - H / 2;
			const float T = FMath::Clamp((FMath::Sqrt(Px * Px + Py * Py) - R0) / (R1 - R0), 0.f, 1.f);
			Vig[y * Vw + x] = FColor(0, 0, 0, uint8(FMath::RoundToInt(255.f * FMath::Lerp(.15f, .85f, T))));
		}
	UTexture2D* VigTex = MakeTexture(Vig, Vw, Vh, false);
	if (!Cover || !BleedTex || !VigTex) return false;

	UKismetRenderingLibrary::ClearRenderTarget2D(WorldContext, Target, FLinearColor::Black);
	UCanvas* Canvas = nullptr;
	FVector2D Size;
	FDrawToRenderTargetContext Ctx;
	UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(WorldContext, Target, Canvas, Size, Ctx);
	if (!Canvas) return false;

	auto Tile = [&](float Tx, float Ty, float Tw, float Th, const FLinearColor& C, UTexture2D* Tex = nullptr)
	{
		FCanvasTileItem Item(FVector2D(Tx, Ty), Tex ? Tex->GetResource() : GWhiteTexture, FVector2D(Tw, Th), C);
		Item.BlendMode = C.A < 1.f || Tex == VigTex ? SE_BLEND_Translucent : SE_BLEND_Opaque;
		Canvas->DrawItem(Item);
	};
	auto Line = [&](const FText2& F, const FString& Str, float Left, float Baseline, const FLinearColor& C, float ShadowPx)
	{
		auto Draw = [&](const FString& Part, float At)
		{
			FCanvasTextItem Item(FVector2D(At, Baseline - F.Ascent()), FText::FromString(Part), F.Font, C);
			Item.EnableShadow(FLinearColor(0, 0, 0, .65f), FVector2D(0, ShadowPx));
			Canvas->DrawItem(Item);
		};
		if (F.Tracking <= 0.f) { Draw(Str, Left); return; }
		// tracked type, letter by letter (the advance of the run so far keeps kerning)
		for (int32 i = 0; i < Str.Len(); ++i)
		{
			Draw(Str.Mid(i, 1), Left + float(F.Measure->Measure(Str.Left(i), F.Font).X) + F.Tracking * i);
		}
	};

	const float Big = FMath::Max(W, H) * 1.25f;
	Tile((W - Big) / 2, (H - Big) / 2, Big, Big, FLinearColor(1, 1, 1, .55f - .35f * Smooth(.15f, .7f, Key)), BleedTex);
	Tile(0, 0, W, H, FLinearColor::White, VigTex);
	Tile(X - S * .02f, Y, S * 1.04f, S * 1.04f, FLinearColor(0, 0, 0, .6f));       // the frame's drop
	Tile(X, Y, S, S, FLinearColor::White, Cover);
	const float Lw = FMath::Max(1.f, S * .004f);
	const FLinearColor Edge(1, 1, 1, .18f);
	Tile(X, Y, S, Lw, Edge); Tile(X, Y + S - Lw, S, Lw, Edge); Tile(X, Y + Lw, Lw, S - 2 * Lw, Edge); Tile(X + S - Lw, Y + Lw, Lw, S - 2 * Lw, Edge);

	// type: label, title lines, artist; centred under the sleeve, or left-aligned right of it on a wide wall
	const float Tx = bWide ? W / 2 + H * .22f : W / 2;
	auto Left = [&](const FText2& F, const FString& Str) { return bWide ? Tx : Tx - F.Width(Str) / 2; };
	const float Shadow = FMath::RoundToFloat(S * .004f);
	float Ty = bWide ? (H - TypeH) / 2 : Y + S + S * .07f;
	if (!Text.Label.IsEmpty())
	{
		Line(LabelFont, Text.Label, Left(LabelFont, Text.Label), Ty + FsLabel, Raw(Text.Accent.ToFColor(true)), Shadow);
		Ty += FsLabel * 1.9f;
	}
	const FLinearColor Ink = Raw(FColor(0xf7, 0xf3, 0xec));
	for (const FString& L : Title) { Line(TitleFont, L, Left(TitleFont, L), Ty + FsTitle * .92f, Ink, Shadow); Ty += Lh; }
	if (Artist.Num())
	{
		Line(ArtistFont, Artist[0], Left(ArtistFont, Artist[0]), Ty + FsArtist * 1.35f, Raw(FColor(242, 237, 228), .82f), Shadow);
	}
	UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(WorldContext, Ctx);
	// The canvas path resolves only mip 0. The walls are seen from 50–150 m, so they sample the small mips:
	// update the resource without clearing, which runs the target's mip generation (bAutoGenerateMips).
	Target->UpdateResourceImmediate(false);
	return true;
}
