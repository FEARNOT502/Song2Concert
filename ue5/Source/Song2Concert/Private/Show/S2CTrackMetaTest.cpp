#include "Show/S2CTrackMeta.h"

#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	void Be32(TArray<uint8>& B, uint32 V) { B.Add(V >> 24); B.Add(V >> 16); B.Add(V >> 8); B.Add(V); }
	void Le32(TArray<uint8>& B, uint32 V) { B.Add(V); B.Add(V >> 8); B.Add(V >> 16); B.Add(V >> 24); }
	void Str(TArray<uint8>& B, const ANSICHAR* S) { while (*S) B.Add(uint8(*S++)); }
	void Utf8(TArray<uint8>& B, const FString& S) { const FTCHARToUTF8 U(*S); B.Append(reinterpret_cast<const uint8*>(U.Get()), U.Length()); }
	const uint8 Png[] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10, 1, 2, 3, 4 };

	FString Write(const FString& Name, const TArray<uint8>& Bytes)
	{
		const FString Path = FPaths::Combine(FPaths::AutomationTransientDir(), Name);
		FFileHelper::SaveArrayToFile(Bytes, *Path);
		return Path;
	}

	// A minimal 16-bit stereo WAV header with no samples, then the given chunks.
	TArray<uint8> Wav(const TArray<uint8>& Chunks)
	{
		TArray<uint8> B;
		Str(B, "RIFF"); Le32(B, 0); Str(B, "WAVE");
		Str(B, "fmt "); Le32(B, 16); B.Append({ 1, 0, 2, 0 }); Le32(B, 44100); Le32(B, 44100 * 4); B.Append({ 4, 0, 16, 0 });
		Str(B, "data"); Le32(B, 0);
		B.Append(Chunks);
		const uint32 Size = B.Num() - 8;
		B[4] = Size; B[5] = Size >> 8; B[6] = Size >> 16; B[7] = Size >> 24;
		return B;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FS2CTrackMetaTest, "Song2Concert.Show.TrackMeta",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FS2CTrackMetaTest::RunTest(const FString&)
{
	// FLAC: STREAMINFO, VORBIS_COMMENT (UTF-8 Korean title, ALBUMARTIST only), PICTURE (front cover)
	{
		TArray<uint8> B;
		Str(B, "fLaC");
		B.Add(0); B.Append({ 0, 0, 34 }); B.AddZeroed(34);
		TArray<uint8> V;
		Le32(V, 3); Str(V, "ref");
		const FString C1 = TEXT("TITLE=밤하늘의 퍼레이드"), C2 = TEXT("ALBUMARTIST=송투콘서트"), C3 = TEXT("ALBUM=Live");
		Le32(V, 3);
		for (const FString& C : { C1, C2, C3 }) { TArray<uint8> U; Utf8(U, C); Le32(V, U.Num()); V.Append(U); }
		B.Add(4); B.Append({ uint8(V.Num() >> 16), uint8(V.Num() >> 8), uint8(V.Num()) }); B.Append(V);
		TArray<uint8> P;
		Be32(P, 3); Be32(P, 9); Str(P, "image/png"); Be32(P, 0); P.AddZeroed(16); Be32(P, sizeof(Png)); P.Append(Png, sizeof(Png));
		B.Add(0x80 | 6); B.Append({ uint8(P.Num() >> 16), uint8(P.Num() >> 8), uint8(P.Num()) }); B.Append(P);
		FS2CTrackMeta M;
		TestTrue(TEXT("flac read"), S2C::ReadTrackMeta(Write(TEXT("meta.flac"), B), M));
		TestEqual(TEXT("flac title"), M.Title, FString(TEXT("밤하늘의 퍼레이드")));
		TestEqual(TEXT("flac artist from ALBUMARTIST"), M.Artist, FString(TEXT("송투콘서트")));
		TestEqual(TEXT("flac album"), M.Album, FString(TEXT("Live")));
		TestEqual(TEXT("flac picture"), M.Picture.Num(), int32(sizeof(Png)));
	}
	// WAV: LIST/INFO only; the display title falls back to the file name when there is no INAM
	{
		TArray<uint8> L;
		Str(L, "INFO"); Str(L, "IART"); Le32(L, 5); Str(L, "Band"); L.Add(0); L.Add(0);
		TArray<uint8> C;
		Str(C, "LIST"); Le32(C, L.Num()); C.Append(L);
		FS2CTrackMeta M;
		const FString Path = Write(TEXT("no-title.wav"), Wav(C));
		TestTrue(TEXT("wav read"), S2C::ReadTrackMeta(Path, M));
		TestEqual(TEXT("wav artist"), M.Artist, FString(TEXT("Band")));
		TestEqual(TEXT("wav display title"), S2C::DisplayTitle(Path, M), FString(TEXT("no-title")));
	}
	// WAV: an "id3 " chunk, ID3v2.3, UTF-16 title with BOM, an icon then the front cover (the cover wins)
	{
		auto Frame = [](TArray<uint8>& F, const ANSICHAR* Id, const TArray<uint8>& Body) { Str(F, Id); Be32(F, Body.Num()); F.Add(0); F.Add(0); F.Append(Body); };
		TArray<uint8> Title = { 1, 0xff, 0xfe };
		for (TCHAR Ch : FString(TEXT("도쿄 돔"))) { Title.Add(uint8(Ch)); Title.Add(uint8(Ch >> 8)); }
		Title.Add(0); Title.Add(0);
		TArray<uint8> Icon = { 0 }; Str(Icon, "image/png"); Icon.Add(0); Icon.Add(1); Icon.Add(0); Icon.Append({ 9, 9 });
		TArray<uint8> Front = { 0 }; Str(Front, "image/png"); Front.Add(0); Front.Add(3); Front.Add(0); Front.Append(Png, sizeof(Png));
		TArray<uint8> F;
		Frame(F, "TIT2", Title); Frame(F, "APIC", Icon); Frame(F, "APIC", Front);
		TArray<uint8> Tag;
		Str(Tag, "ID3"); Tag.Append({ 3, 0, 0 });
		const uint32 N = F.Num();
		Tag.Append({ uint8((N >> 21) & 0x7f), uint8((N >> 14) & 0x7f), uint8((N >> 7) & 0x7f), uint8(N & 0x7f) });
		Tag.Append(F);
		TArray<uint8> C;
		Str(C, "id3 "); Le32(C, Tag.Num()); C.Append(Tag); if (Tag.Num() & 1) C.Add(0);
		FS2CTrackMeta M;
		TestTrue(TEXT("id3 read"), S2C::ReadTrackMeta(Write(TEXT("id3.wav"), Wav(C)), M));
		TestEqual(TEXT("id3 title"), M.Title, FString(TEXT("도쿄 돔")));
		TestEqual(TEXT("id3 front cover"), M.PictureType, 3);
		TestEqual(TEXT("id3 picture"), M.Picture.Num(), int32(sizeof(Png)));
	}
	return true;
}

#endif
