#pragma once

// What the stage's LED walls show (web src/three/core.js screenContent, art.js): the sleeve on a blurred field
// made from itself, vignetted, framed, with the NOW PLAYING / title / artist block beside it (a wide wall) or
// under it. Drawn once per track into a render target per wall; the LED look itself is the wall's material.

#include "CoreMinimal.h"

class UFont;
class UObject;
class UTextureRenderTarget2D;

namespace S2C
{
	/** A square sleeve in sRGB, centre-cropped from the picture (art.js loadSleeve). */
	struct FSleeve
	{
		TArray<FColor> Pixels;
		int32 Size = 0;
		FLinearColor Average = FLinearColor::Black;   // sRGB 0..1, the whole sleeve (stage.js regionColor)
		bool IsValid() const { return Size > 0 && Pixels.Num() == Size * Size; }
		/** stage.js applyArt: a bright sleeve is run lower on the walls. */
		float Expo() const;
	};

	struct FScreenText
	{
		FString Label, Title, Artist;
		FLinearColor Accent = FLinearColor(1.f, .72f, .58f);   // linear; the web's labelColor()
	};

	struct FScreenFonts
	{
		const UFont* Sans = nullptr;   // title (web: Inter Tight 300)
		const UFont* Mono = nullptr;   // label, artist (web: JetBrains Mono)
	};

	SONG2CONCERT_API bool DecodeSleeve(const TArray<uint8>& Encoded, FSleeve& Out, int32 MaxSize = 1024);
	SONG2CONCERT_API bool LoadSleeveFile(const FString& Path, FSleeve& Out, int32 MaxSize = 1024);

	SONG2CONCERT_API UTextureRenderTarget2D* MakeScreenTarget(UObject* Outer, float Aspect, int32 Width = 2048);
	/** Draws the wall's content (screenContent) into Target. False when it could not draw (no Slate, no target). */
	SONG2CONCERT_API bool DrawScreen(UObject* WorldContext, UTextureRenderTarget2D* Target, const FSleeve& Sleeve,
		const FScreenText& Text, const FScreenFonts& Fonts);
}
