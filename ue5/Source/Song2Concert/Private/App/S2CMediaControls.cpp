#include "S2CMediaControls.h"

#include "App/S2CLibrary.h"
#include "App/S2CVenues.h"
#include "Async/Async.h"
#include "Audio/S2CAudioSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "Widgets/SWindow.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include "Windows/AllowWindowsPlatformAtomics.h"
THIRD_PARTY_INCLUDES_START
#include <roapi.h>
#include <wrl/client.h>
#include <wrl/event.h>
#include <wrl/wrappers/corewrappers.h>
#include <windows.media.h>
#include <SystemMediaTransportControlsInterop.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformAtomics.h"
#include "Windows/HideWindowsPlatformTypes.h"

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;
namespace Media = ABI::Windows::Media;
namespace Foundation = ABI::Windows::Foundation;
#endif

struct US2CMediaControlsSubsystem::FImpl
{
#if PLATFORM_WINDOWS
	ComPtr<Media::ISystemMediaTransportControls> Controls;
	ComPtr<Media::ISystemMediaTransportControls2> Controls2;
	EventRegistrationToken ButtonToken{}, SeekToken{};
#endif
	bool bTried = false;
	// what Windows was last told (useMediaSession: told only when it would otherwise be wrong)
	FString Path;
	FString Album;
	int32 Status = -1;
	bool bNext = false, bEnabled = false;
	double Duration = -1, Position = 0, At = 0;
	bool bPlaying = false;

	~FImpl()
	{
#if PLATFORM_WINDOWS
		if (Controls)
		{
			Controls->remove_ButtonPressed(ButtonToken);
			if (Controls2) Controls2->remove_PlaybackPositionChangeRequested(SeekToken);
			Controls->put_IsEnabled(false);
		}
#endif
	}
};

void US2CMediaControlsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Impl = MakeShared<FImpl>();
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &US2CMediaControlsSubsystem::Tick), .25f);
}

void US2CMediaControlsSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	Impl.Reset();
	Super::Deinitialize();
}

void US2CMediaControlsSubsystem::Press(EButton Button)
{
	US2CLibrarySubsystem* Library = GetGameInstance()->GetSubsystem<US2CLibrarySubsystem>();
	US2CAudioSubsystem* Audio = GetGameInstance()->GetSubsystem<US2CAudioSubsystem>();
	if (!Library || !Audio) return;
	const bool bPlaying = Audio->GetPlaybackState().bPlaying;
	UE_LOG(LogTemp, Log, TEXT("S2CMedia: button %d"), int32(Button));
	switch (Button)
	{
	case EButton::Play: if (!bPlaying) Library->PlayPause(); break;   // with nothing loaded, the queue's first song
	case EButton::Pause:
	case EButton::Stop: if (bPlaying) Library->PlayPause(); break;
	case EButton::Next: if (Library->GetQueue().Num() > 1) Library->Next(); break;
	case EButton::Previous: if (Audio->HasSong()) Library->Restart(); break;
	}
}

void US2CMediaControlsSubsystem::Seek(double Seconds)
{
	if (US2CAudioSubsystem* Audio = GetGameInstance()->GetSubsystem<US2CAudioSubsystem>(); Audio && Audio->HasSong())
	{
		Audio->Seek(FMath::Max(0.0, Seconds));
	}
}

bool US2CMediaControlsSubsystem::Tick(float)
{
#if PLATFORM_WINDOWS
	FImpl& S = *Impl;
	if (!S.Controls)
	{
		if (S.bTried) return true;
		// the game window's handle: there once the viewport is up
		const UGameViewportClient* Viewport = GetGameInstance()->GetGameViewportClient();
		const TSharedPtr<SWindow> Window = Viewport ? Viewport->GetWindow() : nullptr;
		const TSharedPtr<FGenericWindow> Native = Window ? Window->GetNativeWindow() : nullptr;
		const HWND Hwnd = Native ? static_cast<HWND>(Native->GetOSWindowHandle()) : nullptr;
		if (!Hwnd) return true;
		S.bTried = true;

		ComPtr<ISystemMediaTransportControlsInterop> Interop;
		HRESULT Hr = RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Media_SystemMediaTransportControls).Get(), IID_PPV_ARGS(&Interop));
		if (SUCCEEDED(Hr)) Hr = Interop->GetForWindow(Hwnd, IID_PPV_ARGS(&S.Controls));
		if (FAILED(Hr) || !S.Controls)
		{
			UE_LOG(LogTemp, Warning, TEXT("S2CMedia: Windows media controls unavailable (0x%08x)"), uint32(Hr));
			S.Controls.Reset();
			return true;
		}
		S.Controls.As(&S.Controls2);
		// the buttons come on a thread of Windows' own: handled on the game thread
		const TWeakObjectPtr<US2CMediaControlsSubsystem> Weak(this);
		S.Controls->add_ButtonPressed(Microsoft::WRL::Callback<Foundation::ITypedEventHandler<Media::SystemMediaTransportControls*, Media::SystemMediaTransportControlsButtonPressedEventArgs*>>(
			[Weak](Media::ISystemMediaTransportControls*, Media::ISystemMediaTransportControlsButtonPressedEventArgs* Args) -> HRESULT
			{
				Media::SystemMediaTransportControlsButton Button;
				if (!Args || FAILED(Args->get_Button(&Button))) return S_OK;
				EButton Which;
				switch (Button)
				{
				case Media::SystemMediaTransportControlsButton_Play: Which = EButton::Play; break;
				case Media::SystemMediaTransportControlsButton_Pause: Which = EButton::Pause; break;
				case Media::SystemMediaTransportControlsButton_Stop: Which = EButton::Stop; break;
				case Media::SystemMediaTransportControlsButton_Next: Which = EButton::Next; break;
				case Media::SystemMediaTransportControlsButton_Previous: Which = EButton::Previous; break;
				default: return S_OK;
				}
				AsyncTask(ENamedThreads::GameThread, [Weak, Which] { if (US2CMediaControlsSubsystem* Self = Weak.Get()) Self->Press(Which); });
				return S_OK;
			}).Get(), &S.ButtonToken);
		if (S.Controls2)
		{
			S.Controls2->add_PlaybackPositionChangeRequested(Microsoft::WRL::Callback<Foundation::ITypedEventHandler<Media::SystemMediaTransportControls*, Media::PlaybackPositionChangeRequestedEventArgs*>>(
				[Weak](Media::ISystemMediaTransportControls*, Media::IPlaybackPositionChangeRequestedEventArgs* Args) -> HRESULT
				{
					Foundation::TimeSpan At;
					if (!Args || FAILED(Args->get_RequestedPlaybackPosition(&At))) return S_OK;
					const double Seconds = double(At.Duration) / 1e7;
					AsyncTask(ENamedThreads::GameThread, [Weak, Seconds] { if (US2CMediaControlsSubsystem* Self = Weak.Get()) Self->Seek(Seconds); });
					return S_OK;
				}).Get(), &S.SeekToken);
		}
		S.Controls->put_IsPlayEnabled(true);
		S.Controls->put_IsPauseEnabled(true);
		S.Controls->put_IsStopEnabled(true);
		S.Controls->put_IsPreviousEnabled(true);
		UE_LOG(LogTemp, Log, TEXT("S2CMedia: Windows media controls on"));
	}

	const US2CLibrarySubsystem* Library = GetGameInstance()->GetSubsystem<US2CLibrarySubsystem>();
	const US2CAudioSubsystem* Audio = GetGameInstance()->GetSubsystem<US2CAudioSubsystem>();
	if (!Library || !Audio) return true;
	const FS2CPlaybackState State = Audio->GetPlaybackState();
	const bool bHas = Audio->HasSong() && State.DurationSeconds > 0;

	const bool bEnabled = bHas || Library->GetQueue().Num() > 0;
	if (bEnabled != S.bEnabled) { S.Controls->put_IsEnabled(bEnabled); S.bEnabled = bEnabled; }
	const bool bNext = Library->GetQueue().Num() > 1;
	if (bNext != S.bNext) { S.Controls->put_IsNextEnabled(bNext); S.bNext = bNext; }
	const int32 Status = !bHas ? Media::MediaPlaybackStatus_Closed : State.bPlaying ? Media::MediaPlaybackStatus_Playing : Media::MediaPlaybackStatus_Paused;
	if (Status != S.Status) { S.Controls->put_PlaybackStatus(Media::MediaPlaybackStatus(Status)); S.Status = Status; }

	// what is playing: the song's tags from the library, the venue as the album (useMediaSession)
	const S2C::FRoom& Room = S2C::FVenueCatalog::Current();
	FString Album = Room.VenueId;
	for (const S2C::FVenueInfo& Info : S2C::FVenueCatalog::Get().Venues)
	{
		if (Info.Id == Room.VenueId) { Album = Info.Name; break; }
	}
	const FString Path = bHas ? State.FilePath : FString();
	if (Path != S.Path || Album != S.Album)
	{
		S.Path = Path;
		S.Album = Album;
		ComPtr<Media::ISystemMediaTransportControlsDisplayUpdater> Updater;
		if (SUCCEEDED(S.Controls->get_DisplayUpdater(&Updater)))
		{
			if (Path.IsEmpty()) Updater->ClearAll();
			else
			{
				FString Title = FPaths::GetBaseFilename(Path), Artist;
				for (const FS2CLibraryTrack& T : Library->GetQueue())
				{
					if (FPaths::IsSamePath(T.Path, Path))
					{
						if (!T.Title.IsEmpty()) Title = T.Title;
						Artist = !T.TrackArtist.IsEmpty() ? T.TrackArtist : T.Artist;
						if (Artist == US2CLibrarySubsystem::UnknownArtist) Artist.Reset();
						break;
					}
				}
				Updater->put_Type(Media::MediaPlaybackType_Music);
				ComPtr<Media::IMusicDisplayProperties> Music;
				if (SUCCEEDED(Updater->get_MusicProperties(&Music)))
				{
					Music->put_Title(HStringReference(*Title, Title.Len()).Get());
					Music->put_Artist(HStringReference(*Artist, Artist.Len()).Get());
					ComPtr<Media::IMusicDisplayProperties2> Music2;
					if (SUCCEEDED(Music.As(&Music2))) Music2->put_AlbumTitle(HStringReference(*Album, Album.Len()).Get());
				}
			}
			Updater->Update();
		}
		S.Duration = -1;   // a new song: its timeline too
	}

	// where in the song: restated on a new song, a play / pause, or a jump (Windows runs its own clock between)
	if (S.Controls2 && bHas)
	{
		const double Now = FPlatformTime::Seconds();
		const double Expected = S.Position + (S.bPlaying ? Now - S.At : 0.0);
		if (S.Duration != State.DurationSeconds || S.bPlaying != State.bPlaying || FMath::Abs(State.SongTimeSeconds - Expected) > 1.0)
		{
			ComPtr<IInspectable> Made;
			ComPtr<Media::ISystemMediaTransportControlsTimelineProperties> Timeline;
			if (SUCCEEDED(RoActivateInstance(HStringReference(RuntimeClass_Windows_Media_SystemMediaTransportControlsTimelineProperties).Get(), &Made))
				&& SUCCEEDED(Made.As(&Timeline)))
			{
				auto Span = [](double Seconds) { Foundation::TimeSpan T; T.Duration = INT64(Seconds * 1e7); return T; };
				const double Pos = FMath::Clamp(State.SongTimeSeconds, 0.0, State.DurationSeconds);
				Timeline->put_StartTime(Span(0));
				Timeline->put_EndTime(Span(State.DurationSeconds));
				Timeline->put_MinSeekTime(Span(0));
				Timeline->put_MaxSeekTime(Span(State.DurationSeconds));
				Timeline->put_Position(Span(Pos));
				S.Controls2->UpdateTimelineProperties(Timeline.Get());
			}
			S.Duration = State.DurationSeconds;
			S.bPlaying = State.bPlaying;
			S.Position = State.SongTimeSeconds;
			S.At = Now;
		}
	}
#endif
	return true;
}
