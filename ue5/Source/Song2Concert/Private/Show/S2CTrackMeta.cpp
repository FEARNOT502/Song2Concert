#include "Show/S2CTrackMeta.h"

#include "HAL/PlatformFileManager.h"
#include "Misc/Base64.h"
#include "Misc/Paths.h"

namespace
{
	constexpr int64 HeaderBytes = 4 * 1024 * 1024;
	constexpr int64 MaxTagBytes = 64 * 1024 * 1024;

	struct FReader
	{
		TUniquePtr<IFileHandle> File;
		int64 Size = 0;
		TArray<uint8> Read(int64 Offset, int64 Length) const
		{
			TArray<uint8> Out;
			Length = FMath::Clamp<int64>(FMath::Min(Length, Size - Offset), 0, MaxTagBytes);
			if (Length <= 0 || !File->Seek(Offset)) return Out;
			Out.SetNumUninitialized(Length);
			if (!File->Read(Out.GetData(), Length)) Out.Reset();
			return Out;
		}
	};

	using FBytes = TArrayView<const uint8>;
	uint32 Be32(FBytes B, int64 O) { return O + 4 <= B.Num() ? (uint32(B[O]) << 24) | (uint32(B[O + 1]) << 16) | (uint32(B[O + 2]) << 8) | B[O + 3] : 0; }
	uint32 Le32(FBytes B, int64 O) { return O + 4 <= B.Num() ? uint32(B[O]) | (uint32(B[O + 1]) << 8) | (uint32(B[O + 2]) << 16) | (uint32(B[O + 3]) << 24) : 0; }
	uint32 SyncSafe(FBytes B, int64 O) { return O + 4 <= B.Num() ? ((B[O] & 0x7f) << 21) | ((B[O + 1] & 0x7f) << 14) | ((B[O + 2] & 0x7f) << 7) | (B[O + 3] & 0x7f) : 0; }
	FString Ascii(FBytes B, int64 O, int64 N)
	{
		FString S;
		for (int64 i = 0; i < N && O + i < B.Num(); ++i) S.AppendChar(TCHAR(B[O + i]));
		return S;
	}
	FBytes Sub(FBytes B, int64 O, int64 N = -1)
	{
		O = FMath::Clamp<int64>(O, 0, B.Num());
		N = N < 0 ? B.Num() - O : FMath::Clamp<int64>(N, 0, B.Num() - O);
		return FBytes(B.GetData() + O, N);
	}

	enum class EEnc : uint8 { Latin1, Utf16, Utf16Be, Utf8 };

	// Text in an ID3/Vorbis encoding, cut at the first NUL and trimmed (metadata.js text()).
	FString Text(FBytes B, EEnc Enc)
	{
		FString S;
		if (Enc == EEnc::Utf8)
		{
			int64 N = 0;
			while (N < B.Num() && B[N]) ++N;
			const FUTF8ToTCHAR Conv(reinterpret_cast<const ANSICHAR*>(B.GetData()), int32(N));
			S = FString(Conv.Length(), Conv.Get());
		}
		else if (Enc == EEnc::Latin1)
		{
			for (uint8 C : B) { if (!C) break; S.AppendChar(TCHAR(C)); }
		}
		else
		{
			bool bBe = Enc == EEnc::Utf16Be;
			int64 O = 0;
			if (B.Num() >= 2 && B[0] == 0xfe && B[1] == 0xff) { bBe = true; O = 2; }
			else if (B.Num() >= 2 && B[0] == 0xff && B[1] == 0xfe) { bBe = false; O = 2; }
			TArray<UTF16CHAR> U;
			for (; O + 1 < B.Num(); O += 2)
			{
				const UTF16CHAR C = bBe ? UTF16CHAR((B[O] << 8) | B[O + 1]) : UTF16CHAR(B[O] | (B[O + 1] << 8));
				if (!C) break;
				U.Add(C);
			}
			const auto Conv = StringCast<TCHAR>(U.GetData(), U.Num());
			S = FString(Conv.Length(), Conv.Get());
		}
		return S.TrimStartAndEnd();
	}

	TArray<uint8> Unsync(FBytes B)
	{
		TArray<uint8> Out;
		Out.Reserve(B.Num());
		for (int64 i = 0; i < B.Num(); ++i) { Out.Add(B[i]); if (B[i] == 0xff && i + 1 < B.Num() && B[i + 1] == 0) ++i; }
		return Out;
	}

	// the front cover wins; otherwise the first picture there is
	void Pick(FS2CTrackMeta& Out, FBytes Bytes, int32 Type)
	{
		if (Bytes.Num() == 0) return;
		if (Out.Picture.Num() == 0 || (Type == 3 && Out.PictureType != 3))
		{
			Out.Picture = TArray<uint8>(Bytes.GetData(), Bytes.Num());
			Out.PictureType = Type;
		}
	}
	void SetIfEmpty(FString& Field, const FString& Value) { if (Field.IsEmpty()) Field = Value; }
	// "3" or "3/12"
	void SetNumber(int32& Field, const FString& Value) { if (Field <= 0) Field = FMath::Max(0, FCString::Atoi(*Value)); }

	void ParseId3(FBytes Tag, FS2CTrackMeta& Out)
	{
		if (Tag.Num() < 10) return;
		const int32 Ver = Tag[3], Flags = Tag[5];
		TArray<uint8> Body(Sub(Tag, 10, SyncSafe(Tag, 6)).GetData(), Sub(Tag, 10, SyncSafe(Tag, 6)).Num());
		if (Ver < 4 && (Flags & 0x80)) Body = Unsync(Body);
		const FBytes T(Body);
		int64 P = 0;
		if (Flags & 0x40) P = Ver == 3 ? 4 + Be32(T, 0) : SyncSafe(T, 0);
		const int32 IdLen = Ver == 2 ? 3 : 4, Hdr = Ver == 2 ? 6 : 10;
		const EEnc Encs[] = { EEnc::Latin1, EEnc::Utf16, EEnc::Utf16Be, EEnc::Utf8 };
		while (P + Hdr <= T.Num())
		{
			const FString Id = Ascii(T, P, IdLen);
			bool bValid = true;
			for (TCHAR C : Id) bValid &= FChar::IsUpper(C) || FChar::IsDigit(C);
			if (!bValid) break;                                                    // padding
			const int64 Len = Ver == 2 ? (T[P + 3] << 16) | (T[P + 4] << 8) | T[P + 5] : Ver == 4 ? SyncSafe(T, P + 4) : Be32(T, P + 4);
			const int32 F2 = Ver == 2 ? 0 : T[P + 9];
			FBytes D = Sub(T, P + Hdr, Len);
			TArray<uint8> Resynced;
			P += Hdr + Len;
			if (Ver == 3 && (F2 & 0xc0)) continue;                                // compressed or encrypted
			if (Ver == 4)
			{
				if (F2 & 0x0c) continue;
				if (F2 & 0x01) D = Sub(D, 4);                                       // data length indicator
				if (F2 & 0x02) { Resynced = Unsync(D); D = FBytes(Resynced); }
			}
			if (D.Num() == 0) continue;
			const EEnc E = D[0] < 4 ? Encs[D[0]] : EEnc::Latin1;
			if (Id == TEXT("TIT2") || Id == TEXT("TT2")) SetIfEmpty(Out.Title, Text(Sub(D, 1), E));
			else if (Id == TEXT("TPE1") || Id == TEXT("TP1")) SetIfEmpty(Out.Artist, Text(Sub(D, 1), E));
			else if (Id == TEXT("TPE2") || Id == TEXT("TP2"))
			{
				SetIfEmpty(Out.AlbumArtist, Text(Sub(D, 1), E));
				if (Out.Artist.IsEmpty()) Out.Artist = Out.AlbumArtist;
			}
			else if (Id == TEXT("TALB") || Id == TEXT("TAL")) SetIfEmpty(Out.Album, Text(Sub(D, 1), E));
			else if (Id == TEXT("TRCK") || Id == TEXT("TRK")) SetNumber(Out.Track, Text(Sub(D, 1), E));
			else if (Id == TEXT("TPOS") || Id == TEXT("TPA")) SetNumber(Out.Disc, Text(Sub(D, 1), E));
			else if (Id == TEXT("APIC") || Id == TEXT("PIC"))
			{
				int64 Q;
				if (Id == TEXT("PIC")) Q = 4;
				else { Q = 1; while (Q < D.Num() && D[Q]) ++Q; ++Q; }               // MIME type
				if (Q >= D.Num()) continue;
				const int32 Type = D[Q++];
				// the description ends at one NUL (latin1 / UTF-8) or at two (UTF-16)
				if (D[0] == 1 || D[0] == 2) { while (Q + 1 < D.Num() && (D[Q] || D[Q + 1])) Q += 2; Q += 2; }
				else { while (Q < D.Num() && D[Q]) ++Q; ++Q; }
				Pick(Out, Sub(D, Q), Type);
			}
		}
	}

	void ParseFlacPicture(FBytes B, FS2CTrackMeta& Out)
	{
		int64 O = 0;
		const int32 Type = Be32(B, O); O += 4;
		O += 4 + Be32(B, O);                                                       // MIME type
		O += 4 + Be32(B, O) + 16;                                                  // description, size, depth, colours
		const uint32 Len = Be32(B, O); O += 4;
		Pick(Out, Sub(B, O, Len), Type);
	}

	void ParseVorbis(FBytes B, int64 O, FS2CTrackMeta& Out)
	{
		O += 4 + Le32(B, O);                                                       // vendor string
		const uint32 N = Le32(B, O); O += 4;
		for (uint32 i = 0; i < N && O + 4 <= B.Num(); ++i)
		{
			const uint32 Len = Le32(B, O); O += 4;
			const FString S = Text(Sub(B, O, Len), EEnc::Utf8);
			O += Len;
			FString K, V;
			if (!S.Split(TEXT("="), &K, &V)) continue;
			K = K.ToUpper(); V.TrimStartAndEndInline();
			if (K == TEXT("TITLE")) SetIfEmpty(Out.Title, V);
			else if (K == TEXT("ARTIST")) SetIfEmpty(Out.Artist, V);
			else if (K == TEXT("ALBUMARTIST") || K == TEXT("ALBUM ARTIST"))
			{
				SetIfEmpty(Out.AlbumArtist, V);
				if (Out.Artist.IsEmpty()) Out.Artist = V;
			}
			else if (K == TEXT("ALBUM")) SetIfEmpty(Out.Album, V);
			else if (K == TEXT("TRACKNUMBER")) SetNumber(Out.Track, V);
			else if (K == TEXT("DISCNUMBER")) SetNumber(Out.Disc, V);
			else if (K == TEXT("METADATA_BLOCK_PICTURE") || K == TEXT("COVERART"))
			{
				TArray<uint8> Raw;
				if (!FBase64::Decode(V.Replace(TEXT(" "), TEXT("")), Raw)) continue;
				if (K == TEXT("COVERART")) Pick(Out, Raw, 3); else ParseFlacPicture(Raw, Out);
			}
		}
	}

	void ParseFlac(const FReader& R, int64 Off, FS2CTrackMeta& Out)
	{
		Off += 4;
		for (bool bLast = false; !bLast && Off + 4 <= R.Size;)
		{
			const TArray<uint8> H = R.Read(Off, 4);
			if (H.Num() < 4) return;
			bLast = (H[0] & 0x80) != 0;
			const int32 Type = H[0] & 0x7f;
			const int64 Len = (H[1] << 16) | (H[2] << 8) | H[3];
			Off += 4;
			if ((Type == 4 || Type == 6) && Len <= MaxTagBytes)
			{
				const TArray<uint8> Body = R.Read(Off, Len);
				if (Type == 4) ParseVorbis(Body, 0, Out); else ParseFlacPicture(Body, Out);
			}
			Off += Len;
		}
	}

	void ParseRiff(const FReader& R, FS2CTrackMeta& Out)
	{
		for (int64 Off = 12; Off + 8 <= R.Size;)
		{
			const TArray<uint8> H = R.Read(Off, 8);
			if (H.Num() < 8) return;
			const FString Id = Ascii(H, 0, 4);
			const int64 Len = Le32(H, 4), S = Off + 8;
			if ((Id == TEXT("id3 ") || Id == TEXT("ID3 ")) && Len <= MaxTagBytes)
			{
				const TArray<uint8> B = R.Read(S, Len);
				if (Ascii(B, 0, 3) == TEXT("ID3")) ParseId3(B, Out);
			}
			else if (Id == TEXT("LIST") && Len <= MaxTagBytes)
			{
				const TArray<uint8> B = R.Read(S, Len);
				if (Ascii(B, 0, 4) == TEXT("INFO"))
				{
					for (int64 Q = 4; Q + 8 <= B.Num();)
					{
						const FString K = Ascii(B, Q, 4);
						const int64 L = Le32(B, Q + 4);
						const FString V = Text(Sub(B, Q + 8, L), EEnc::Utf8);
						if (K == TEXT("INAM")) SetIfEmpty(Out.Title, V);
						else if (K == TEXT("IART")) SetIfEmpty(Out.Artist, V);
						else if (K == TEXT("IPRD")) SetIfEmpty(Out.Album, V);
						else if (K == TEXT("ITRK") || K == TEXT("IPRT")) SetNumber(Out.Track, V);
						Q += 8 + L + (L & 1);
					}
				}
			}
			Off = S + Len + (Len & 1);                                             // chunks are word-aligned
		}
	}
}

bool S2C::ReadTrackMeta(const FString& Path, FS2CTrackMeta& Out)
{
	Out = {};
	FReader R;
	R.File.Reset(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*Path));
	if (!R.File) return false;
	R.Size = R.File->Size();
	TArray<uint8> Head = R.Read(0, HeaderBytes);
	if (Head.Num() < 12) return false;
	const FString Magic = Ascii(Head, 0, 4);
	if (Magic.StartsWith(TEXT("ID3")))
	{
		const int64 End = 10 + SyncSafe(Head, 6);
		if (End > Head.Num()) Head = R.Read(0, End);
		ParseId3(Head, Out);
		if (Ascii(R.Read(End, 4), 0, 4) == TEXT("fLaC")) ParseFlac(R, End, Out);  // an ID3 tag in front of a FLAC stream
	}
	else if (Magic == TEXT("fLaC")) ParseFlac(R, 0, Out);
	else if (Magic == TEXT("RIFF")) ParseRiff(R, Out);
	if (Out.Title.IsEmpty() && R.Size > 128)
	{
		const TArray<uint8> Tail = R.Read(R.Size - 128, 128);
		if (Ascii(Tail, 0, 3) == TEXT("TAG"))
		{
			SetIfEmpty(Out.Title, Text(Sub(Tail, 3, 30), EEnc::Latin1));
			SetIfEmpty(Out.Artist, Text(Sub(Tail, 33, 30), EEnc::Latin1));
			SetIfEmpty(Out.Album, Text(Sub(Tail, 63, 30), EEnc::Latin1));
		}
	}
	return true;
}

FString S2C::DisplayTitle(const FString& Path, const FS2CTrackMeta& Meta)
{
	return Meta.Title.IsEmpty() ? FPaths::GetBaseFilename(Path) : Meta.Title;
}
