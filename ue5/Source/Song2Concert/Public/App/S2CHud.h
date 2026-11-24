#pragma once

// The app's chrome over the 3D view, after the web app (TopBar.jsx, BottomTransport.jsx, QueuePanel.jsx,
// Modals.jsx VenuePicker / Add music): the top bar with the file and venue pickers, the venue / playing panels,
// the transport bar, and the two pickers (a music library by scan folders, a venue + dome seat picker).
// Slate, built in code; created by AS2CShowDirector.

#include "CoreMinimal.h"

class AS2CShowDirector;
class SS2CHud;

namespace S2C
{
	enum class EHudPanel : uint8 { None, Library, Venue, Help };

	SONG2CONCERT_API TSharedPtr<SS2CHud> CreateHud(AS2CShowDirector* Director);
	SONG2CONCERT_API void DestroyHud(const TSharedPtr<SS2CHud>& Hud);
	SONG2CONCERT_API void ToggleHudPanel(const TSharedPtr<SS2CHud>& Hud, EHudPanel Panel);
	SONG2CONCERT_API EHudPanel OpenHudPanel(const TSharedPtr<SS2CHud>& Hud);
}
