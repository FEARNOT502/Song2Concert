#pragma once

// The music library and the play queue (the UE app's song picker; the web's Add music + QueuePanel, reworked for
// a desktop library): folders to scan, chosen once and kept; every FLAC / WAV under them, read for its tags and
// sorted artist > album > disc > track > title; a queue whose first row is the track playing (finished tracks
// drop off the front, as in the web's QueuePanel), played through US2CAudioSubsystem, the next one starting when
// a track ends. Folders and queue are kept in Saved/S2CLibrary.json.

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "S2CLibrary.generated.h"

USTRUCT(BlueprintType)
struct FS2CLibraryTrack
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") FString Path;
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") FString Title;
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") FString Artist;       // the album artist when tagged, else the artist
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") FString TrackArtist;
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") FString Album;
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") int32 Disc = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Song2Concert") int32 Track = 0;
};

UCLASS()
class SONG2CONCERT_API US2CLibrarySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static constexpr const TCHAR* UnknownArtist = TEXT("Unknown artist");
	static constexpr const TCHAR* UnknownAlbum = TEXT("Unknown album");

	// --- folders and the library
	const TArray<FString>& GetFolders() const { return Folders; }
	/** Windows folder picker; the folder is added and scanned. False when cancelled. */
	bool AddFolderWithDialog();
	void AddFolder(const FString& Folder);
	void RemoveFolder(int32 Index);
	void Rescan();
	bool IsScanning() const { return bScanning; }
	/** Sorted artist > album > disc > track > title. */
	const TArray<FS2CLibraryTrack>& GetTracks() const { return Tracks; }

	// --- the queue (row 0 is the track playing, or about to)
	const TArray<FS2CLibraryTrack>& GetQueue() const { return Queue; }
	/** Adds tracks at the end; plays the first when nothing is playing. */
	void Enqueue(const TArray<FS2CLibraryTrack>& Items);
	/** Puts the tracks in front, in place of the track playing, and plays the first. */
	void PlayNow(const TArray<FS2CLibraryTrack>& Items);
	/** Plays queue row Index; the rows before it are dropped (QueuePanel: click a waiting title). */
	void JumpTo(int32 Index);
	void Move(int32 Index, int32 Delta);
	/** Moves queue row From to row To (rows after the one playing; QueuePanel's drag). */
	void MoveTo(int32 From, int32 To);
	/** Replaces everything after the track playing (the Add music dialog's "Done" / "Add to queue"). */
	void SetUpcoming(const TArray<FS2CLibraryTrack>& Items);
	void Remove(int32 Index);
	void ClearUpcoming();
	void Next();
	void Restart();
	/** The transport's play button: pause / resume; with nothing loaded yet, the queue's first track. */
	void PlayPause();

	FSimpleMulticastDelegate OnLibraryChanged;
	FSimpleMulticastDelegate OnQueueChanged;

	/** The file last sent to the player, and how many loads have been asked for (the HUD's loading ring). */
	const FString& GetPlayingPath() const { return PlayingPath; }
	int32 GetLoadSerial() const { return LoadSerial; }

private:
	int32 LoadSerial = 0;
	bool Tick(float Dt);
	void PlayFront();
	void Save() const;
	void Load();
	class US2CAudioSubsystem* Audio() const;

	TArray<FString> Folders;
	TArray<FS2CLibraryTrack> Tracks;
	TArray<FS2CLibraryTrack> Queue;
	bool bScanning = false;
	int32 ScanSerial = 0;
	bool bWasPlaying = false;
	FString PlayingPath;
	FTSTicker::FDelegateHandle TickHandle;
};
