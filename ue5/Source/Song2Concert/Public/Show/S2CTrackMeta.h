#pragma once

// A track's own tags, the way the web app reads them (src/audio/metadata.js), for the two formats the UE
// player decodes: FLAC (VORBIS_COMMENT and PICTURE blocks, an ID3v2 tag in front) and WAV (an "id3 " chunk,
// LIST/INFO), plus an ID3v1 tag at the end. Only the header and the tag chunks are read, never the audio.

#include "CoreMinimal.h"

struct FS2CTrackMeta
{
	FString Title, Artist, Album, AlbumArtist;
	int32 Track = 0, Disc = 0;   // 0 = not tagged
	TArray<uint8> Picture;      // encoded image (PNG/JPEG) as stored; the front cover when there are several
	int32 PictureType = -1;
};

namespace S2C
{
	SONG2CONCERT_API bool ReadTrackMeta(const FString& Path, FS2CTrackMeta& Out);
	/** What the web shows as the track's name: the TITLE tag, else the file name without its extension. */
	SONG2CONCERT_API FString DisplayTitle(const FString& Path, const FS2CTrackMeta& Meta);
}
