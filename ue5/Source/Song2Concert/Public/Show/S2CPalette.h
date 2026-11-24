#pragma once

// The palette a lighting designer would pull off the sleeve (web src/three/core.js extractPalette, ledColor,
// cuspL, maxChroma, KELVIN): the sleeve's colours grouped by k-means in OKLab, scored by area and by how plainly
// each is a colour (skin scored down), then turned into what an LED fixture makes at that hue.

#include "CoreMinimal.h"

namespace S2C
{
	struct FSleeve;

	struct FPalette
	{
		FLinearColor A, B, C, D;      // linear, as THREE.Color holds them
		FString Kind;                 // "duo", "mono", "neutral" (no colour on the sleeve), "app"
	};

	/** The app's own palette (core.js appPalette): #FF9745, #C86BFF, #7FB8FF, #FFD08A. */
	SONG2CONCERT_API FPalette AppPalette();
	SONG2CONCERT_API FPalette ExtractPalette(const FSleeve& Sleeve);
	/** Tanner Helland's colour-temperature fit (core.js KELVIN), linear. */
	SONG2CONCERT_API FLinearColor Kelvin(float K);
}
