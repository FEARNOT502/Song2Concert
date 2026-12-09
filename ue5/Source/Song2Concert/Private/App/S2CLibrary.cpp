#include "App/S2CLibrary.h"

#include "Async/Async.h"
#include "Audio/S2CAudioSubsystem.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Show/S2CTrackMeta.h"
#include "Song2Concert.h"
#include "Widgets/SWindow.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <shobjidl.h>
#include <wrl/client.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace
{
	// The folders and the queue. A package keeps them in the user's folder (%LOCALAPPDATA%\Song2ConcertUE), not its own
	// Saved: each package is a new folder (the library came back empty in the next one) and an installed one may not be
	// writable. The editor and its test runs keep the project's Saved, apart from the user's library.
	FString OldStorePath() { return FPaths::ProjectSavedDir() / TEXT("S2CLibrary.json"); }
	FString StorePath()
	{
#if WITH_EDITOR
		return OldStorePath();
#else
		return FString(FPlatformProcess::UserSettingsDir()) / TEXT("Song2ConcertUE") / TEXT("S2CLibrary.json");
#endif
	}

	FS2CLibraryTrack Describe(const FString& Path)
	{
		FS2CTrackMeta Meta;
		S2C::ReadTrackMeta(Path, Meta);
		FS2CLibraryTrack T;
		T.Path = Path;
		T.Title = S2C::DisplayTitle(Path, Meta);
		T.TrackArtist = Meta.Artist;
		T.Artist = !Meta.AlbumArtist.IsEmpty() ? Meta.AlbumArtist : !Meta.Artist.IsEmpty() ? Meta.Artist : FString(US2CLibrarySubsystem::UnknownArtist);
		T.Album = !Meta.Album.IsEmpty() ? Meta.Album : FString(US2CLibrarySubsystem::UnknownAlbum);
		T.Disc = Meta.Disc;
		T.Track = Meta.Track;
		return T;
	}

	bool Before(const FS2CLibraryTrack& A, const FS2CLibraryTrack& B)
	{
		// the unknowns after the named ones
		const bool UA = A.Artist == US2CLibrarySubsystem::UnknownArtist, UB = B.Artist == US2CLibrarySubsystem::UnknownArtist;
		if (UA != UB) return UB;
		if (const int32 C = A.Artist.Compare(B.Artist, ESearchCase::IgnoreCase)) return C < 0;
		if (const int32 C = A.Album.Compare(B.Album, ESearchCase::IgnoreCase)) return C < 0;
		if (A.Disc != B.Disc) return A.Disc < B.Disc;
		if (A.Track != B.Track) return (A.Track > 0 ? A.Track : MAX_int32) < (B.Track > 0 ? B.Track : MAX_int32);
		if (const int32 C = A.Title.Compare(B.Title, ESearchCase::IgnoreCase)) return C < 0;
		return A.Path < B.Path;
	}

	TSharedRef<FJsonObject> ToJson(const FS2CLibraryTrack& T)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("path"), T.Path);
		O->SetStringField(TEXT("title"), T.Title);
		O->SetStringField(TEXT("artist"), T.Artist);
		O->SetStringField(TEXT("trackArtist"), T.TrackArtist);
		O->SetStringField(TEXT("album"), T.Album);
		O->SetNumberField(TEXT("disc"), T.Disc);
		O->SetNumberField(TEXT("track"), T.Track);
		return O;
	}

	FS2CLibraryTrack FromJson(const FJsonObject& O)
	{
		FS2CLibraryTrack T;
		T.Path = O.GetStringField(TEXT("path"));
		T.Title = O.GetStringField(TEXT("title"));
		T.Artist = O.GetStringField(TEXT("artist"));
		T.TrackArtist = O.GetStringField(TEXT("trackArtist"));
		T.Album = O.GetStringField(TEXT("album"));
		T.Disc = int32(O.GetNumberField(TEXT("disc")));
		T.Track = int32(O.GetNumberField(TEXT("track")));
		return T;
	}
}

void US2CLibrarySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Load();
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &US2CLibrarySubsystem::Tick), .1f);
	Rescan();
}

void US2CLibrarySubsystem::Deinitialize()
{
	++ScanSerial;
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	Save();
	Super::Deinitialize();
}

US2CAudioSubsystem* US2CLibrarySubsystem::Audio() const
{
	return GetGameInstance() ? GetGameInstance()->GetSubsystem<US2CAudioSubsystem>() : nullptr;
}

bool US2CLibrarySubsystem::AddFolderWithDialog()
{
#if PLATFORM_WINDOWS
	const UGameViewportClient* Viewport = GetGameInstance()->GetGameViewportClient();
	const TSharedPtr<SWindow> Window = Viewport ? Viewport->GetWindow() : nullptr;
	const TSharedPtr<FGenericWindow> Native = Window ? Window->GetNativeWindow() : nullptr;
	const HWND Owner = Native ? static_cast<HWND>(Native->GetOSWindowHandle()) : nullptr;
	const HRESULT Init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
	FString Picked;
	{
		Microsoft::WRL::ComPtr<IFileOpenDialog> Dialog;
		HRESULT R = CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(Dialog.GetAddressOf()));
		if (SUCCEEDED(R)) R = Dialog->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
		if (SUCCEEDED(R)) R = Dialog->SetTitle(L"Add a music folder");
		if (SUCCEEDED(R)) R = Dialog->Show(Owner);
		Microsoft::WRL::ComPtr<IShellItem> Item;
		if (SUCCEEDED(R)) R = Dialog->GetResult(Item.GetAddressOf());
		PWSTR Path = nullptr;
		if (SUCCEEDED(R)) R = Item->GetDisplayName(SIGDN_FILESYSPATH, &Path);
		if (SUCCEEDED(R) && Path) Picked = Path;
		CoTaskMemFree(Path);
	}
	if (SUCCEEDED(Init)) CoUninitialize();
	if (Picked.IsEmpty()) return false;
	AddFolder(Picked);
	return true;
#else
	return false;
#endif
}

void US2CLibrarySubsystem::AddFolder(const FString& Folder)
{
	FString F = FPaths::ConvertRelativePathToFull(Folder);
	FPaths::NormalizeDirectoryName(F);
	if (F.IsEmpty() || Folders.ContainsByPredicate([&F](const FString& X) { return X.Equals(F, ESearchCase::IgnoreCase); })) return;
	Folders.Add(F);
	Save();
	Rescan();
}

void US2CLibrarySubsystem::RemoveFolder(int32 Index)
{
	if (!Folders.IsValidIndex(Index)) return;
	Folders.RemoveAt(Index);
	Save();
	Rescan();
}

void US2CLibrarySubsystem::Rescan()
{
	const int32 Serial = ++ScanSerial;
	bScanning = true;
	OnLibraryChanged.Broadcast();
	TWeakObjectPtr<US2CLibrarySubsystem> Weak(this);
	Async(EAsyncExecution::ThreadPool, [Weak, Serial, Roots = Folders]()
	{
		const double T0 = FPlatformTime::Seconds();
		TArray<FString> Files;
		for (const FString& Root : Roots)
		{
			for (const TCHAR* Pattern : { TEXT("*.flac"), TEXT("*.wav") })
			{
				TArray<FString> Found;
				IFileManager::Get().FindFilesRecursive(Found, *Root, Pattern, true, false);
				Files.Append(Found);
			}
		}
		TArray<FS2CLibraryTrack> Result;
		TSet<FString> Seen;
		for (const FString& F : Files)
		{
			bool bDup = false;
			Seen.Add(F.ToLower(), &bDup);
			if (!bDup) Result.Add(Describe(F));
		}
		Result.Sort(Before);
		const double Took = FPlatformTime::Seconds() - T0;
		AsyncTask(ENamedThreads::GameThread, [Weak, Serial, Result = MoveTemp(Result), Took]() mutable
		{
			US2CLibrarySubsystem* Self = Weak.Get();
			if (!Self || Serial != Self->ScanSerial) return;
			Self->Tracks = MoveTemp(Result);
			Self->bScanning = false;
			UE_LOG(LogSong2Concert, Log, TEXT("Library: %d tracks in %d folders (%.2f s)"), Self->Tracks.Num(), Self->Folders.Num(), Took);
			Self->OnLibraryChanged.Broadcast();
		});
	});
}

void US2CLibrarySubsystem::Enqueue(const TArray<FS2CLibraryTrack>& Items)
{
	if (Items.IsEmpty()) return;
	const bool bWasEmpty = Queue.IsEmpty();
	Queue.Append(Items);
	if (bWasEmpty) PlayFront();
	Save();
	OnQueueChanged.Broadcast();
}

void US2CLibrarySubsystem::PlayNow(const TArray<FS2CLibraryTrack>& Items)
{
	if (Items.IsEmpty()) return;
	if (Queue.Num()) Queue.RemoveAt(0);
	Queue.Insert(Items, 0);
	PlayFront();
	Save();
	OnQueueChanged.Broadcast();
}

void US2CLibrarySubsystem::JumpTo(int32 Index)
{
	if (!Queue.IsValidIndex(Index)) return;
	Queue.RemoveAt(0, Index);
	PlayFront();
	Save();
	OnQueueChanged.Broadcast();
}

void US2CLibrarySubsystem::Move(int32 Index, int32 Delta)
{
	// the track playing stays where it is
	const int32 To = Index + Delta;
	if (Index < 1 || To < 1 || !Queue.IsValidIndex(Index) || !Queue.IsValidIndex(To)) return;
	Queue.Swap(Index, To);
	Save();
	OnQueueChanged.Broadcast();
}

void US2CLibrarySubsystem::MoveTo(int32 From, int32 To)
{
	if (From < 1 || To < 1 || !Queue.IsValidIndex(From) || !Queue.IsValidIndex(To) || From == To) return;
	const FS2CLibraryTrack T = Queue[From];
	Queue.RemoveAt(From);
	Queue.Insert(T, To);
	Save();
	OnQueueChanged.Broadcast();
}

void US2CLibrarySubsystem::SetUpcoming(const TArray<FS2CLibraryTrack>& Items)
{
	const bool bWasEmpty = Queue.IsEmpty();
	if (Queue.Num() > 1) Queue.SetNum(1);
	if (bWasEmpty) Queue = Items; else Queue.Append(Items);
	if (bWasEmpty && Queue.Num()) PlayFront();
	Save();
	OnQueueChanged.Broadcast();
}

void US2CLibrarySubsystem::Remove(int32 Index)
{
	if (!Queue.IsValidIndex(Index)) return;
	if (Index == 0) { Next(); return; }
	Queue.RemoveAt(Index);
	Save();
	OnQueueChanged.Broadcast();
}

void US2CLibrarySubsystem::ClearUpcoming()
{
	if (Queue.Num() > 1) Queue.SetNum(1);
	Save();
	OnQueueChanged.Broadcast();
}

void US2CLibrarySubsystem::Next()
{
	if (Queue.Num()) Queue.RemoveAt(0);
	if (Queue.Num()) PlayFront();
	else if (US2CAudioSubsystem* A = Audio()) { A->Pause(); PlayingPath.Reset(); }
	Save();
	OnQueueChanged.Broadcast();
}

void US2CLibrarySubsystem::Restart()
{
	if (US2CAudioSubsystem* A = Audio())
	{
		A->Seek(0.0);
		A->Play();
	}
}

void US2CLibrarySubsystem::PlayPause()
{
	US2CAudioSubsystem* A = Audio();
	if (!A) return;
	const FS2CPlaybackState S = A->GetPlaybackState();
	if (S.DurationSeconds <= 0 || S.FilePath.IsEmpty())
	{
		PlayFront();
		return;
	}
	if (S.bPlaying) A->Pause(); else A->Play();
}

void US2CLibrarySubsystem::PlayFront()
{
	US2CAudioSubsystem* A = Audio();
	if (!A || Queue.IsEmpty()) return;
	PlayingPath = Queue[0].Path;
	++LoadSerial;
	bWasPlaying = false;
	A->LoadAndPlay(PlayingPath);
}

bool US2CLibrarySubsystem::Tick(float)
{
	// a track that ran to its end: the next one (App.jsx drops finished tracks off the front)
	if (US2CAudioSubsystem* A = Audio())
	{
		const FS2CPlaybackState S = A->GetPlaybackState();
		const bool bEnded = bWasPlaying && !S.bPlaying && S.DurationSeconds > 0 && S.SongTimeSeconds >= S.DurationSeconds - .25;
		// the next song in the queue, readied while this one plays (no decode wait when it ends)
		if (S.bPlaying && S.SongTimeSeconds > 3.0 && Queue.Num() > 1 && Queue[0].Path.Equals(PlayingPath, ESearchCase::IgnoreCase))
			A->Preload(Queue[1].Path);
		bWasPlaying = S.bPlaying;
		if (bEnded && Queue.Num() && Queue[0].Path.Equals(PlayingPath, ESearchCase::IgnoreCase))
		{
			UE_LOG(LogSong2Concert, Log, TEXT("Library: %s ended, %d left"), *Queue[0].Title, Queue.Num() - 1);
			Next();
		}
	}
	return true;
}

void US2CLibrarySubsystem::Save() const
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> F, Q;
	for (const FString& S : Folders) F.Add(MakeShared<FJsonValueString>(S));
	for (const FS2CLibraryTrack& T : Queue) Q.Add(MakeShared<FJsonValueObject>(ToJson(T)));
	Root->SetArrayField(TEXT("folders"), F);
	Root->SetArrayField(TEXT("queue"), Q);
	FString Out;
	FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Out));
	if (!FFileHelper::SaveStringToFile(Out, *StorePath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		UE_LOG(LogSong2Concert, Warning, TEXT("Library: could not save %s"), *StorePath());
}

void US2CLibrarySubsystem::Load()
{
	FString In;
	TSharedPtr<FJsonObject> Root;
	// a package before the move kept them in its own Saved
	if (!FFileHelper::LoadFileToString(In, *StorePath()) && !FFileHelper::LoadFileToString(In, *OldStorePath())) return;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(In), Root) || !Root) return;
	const TArray<TSharedPtr<FJsonValue>>* F = nullptr;
	if (Root->TryGetArrayField(TEXT("folders"), F)) for (const TSharedPtr<FJsonValue>& V : *F) Folders.Add(V->AsString());
	const TArray<TSharedPtr<FJsonValue>>* Q = nullptr;
	if (Root->TryGetArrayField(TEXT("queue"), Q))
	{
		for (const TSharedPtr<FJsonValue>& V : *Q)
		{
			if (const TSharedPtr<FJsonObject> O = V->AsObject(); O && FPaths::FileExists(O->GetStringField(TEXT("path")))) Queue.Add(FromJson(*O));
		}
	}
	UE_LOG(LogSong2Concert, Log, TEXT("Library: %d folders, %d queued, from %s"), Folders.Num(), Queue.Num(), *StorePath());
}
