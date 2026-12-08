#pragma once

// The keyboard's media keys, a headset's button and the Windows media overlay (the web's useMediaSession.js on
// navigator.mediaSession): the app registers with Windows' System Media Transport Controls for its window, so
// play / pause / next / previous work from there and the overlay shows the song, its artist and, as the album,
// the venue it is playing in. Previous goes back to the start of the song (the queue keeps no history).

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "S2CMediaControls.generated.h"

UCLASS()
class US2CMediaControlsSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	enum class EButton : uint8 { Play, Pause, Stop, Next, Previous };

private:
	bool Tick(float Dt);
	void Press(EButton Button);
	void Seek(double Seconds);

	FTSTicker::FDelegateHandle TickHandle;
	struct FImpl;
	TSharedPtr<FImpl> Impl;   // the WinRT objects (Windows only)
};
