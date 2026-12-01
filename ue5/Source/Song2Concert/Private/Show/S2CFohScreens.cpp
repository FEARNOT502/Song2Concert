#include "Show/S2CFohScreens.h"

#include "App/S2CUiStyle.h"
#include "App/S2CVenues.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "ImageUtils.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Rendering/SlateRenderer.h"
#include "Show/S2CScreenArt.h"
#include "TextureResource.h"

DEFINE_LOG_CATEGORY_STATIC(LogS2CFoh, Log, All);

namespace
{
	constexpr float Near = 2800.f;   // foh-screens.js NEAR: 28 m
	// The canvases are drawn at twice the web's size (a monitor seen from the desk chair shows its texels at 1x),
	// in the web's coordinates, and upside down: the GLB monitor faces' v runs the other way in UE.
	constexpr float CanvasScale = 2.f;

	// foh-screens.js C, as sRGB values (the canvas is composed in sRGB; the LED material decodes it)
	FLinearColor Hex(uint32 Rgb) { return FColor((Rgb >> 16) & 255, (Rgb >> 8) & 255, Rgb & 255).ReinterpretAsLinear(); }
	const FLinearColor Bg = Hex(0x0a0d13), PanelC = Hex(0x111824), LineC = Hex(0x1f2a3a), DimC = Hex(0x5d6b80), TextC = Hex(0xd9e1ec),
		Soft = Hex(0x9aa7ba), AccentC = Hex(0xffb35c), Live = Hex(0xff4a3d), Green = Hex(0x57d6a2), SlotBg = Hex(0x202b3e), Bar = Hex(0x2e3a4d);

	// lightDesk.js DESK in the desk's order (S2C::WebRig::EPart indices), and the HIT (= in the UE app)
	struct FCue { int32 Part; const TCHAR* Label; const TCHAR* Key; };
	const FCue Cues[] = { { 0, TEXT("Intro"), TEXT("1") }, { 1, TEXT("Verse"), TEXT("2") }, { 2, TEXT("Pre"), TEXT("3") }, { 3, TEXT("Chorus"), TEXT("4") },
		{ 4, TEXT("Post"), TEXT("5") }, { 10, TEXT("Interlude"), TEXT("6") }, { 5, TEXT("Break"), TEXT("7") }, { 6, TEXT("Bridge"), TEXT("8") },
		{ 7, TEXT("Dance"), TEXT("9") }, { 8, TEXT("Solo"), TEXT("0") }, { 9, TEXT("Outro"), TEXT("-") }, { -2, TEXT("Hit"), TEXT("=") } };
	FString CueLabel(int32 Part)
	{
		for (const FCue& C : Cues) if (C.Part == Part && Part >= 0) return C.Label;
		return TEXT("—");
	}
	FString Clock(double S)
	{
		if (!FMath::IsFinite(S) || S < 0) return TEXT("--:--");
		const int32 T = FMath::FloorToInt(S);
		return FString::Printf(TEXT("%d:%02d"), T / 60, T % 60);
	}

	// A canvas text item draws only with a UFont behind its font info (FCanvasSimpleTextItem::HasValidText): the web
	// faces (composite fonts) get a transient runtime-cached UFont each, made once.
	FSlateFontInfo Canvasable(const FSlateFontInfo& F)
	{
		static TMap<const FCompositeFont*, TStrongObjectPtr<UFont>> Made;
		const FCompositeFont* Composite = F.GetCompositeFont();
		if (!Composite) return F;
		TStrongObjectPtr<UFont>& U = Made.FindOrAdd(Composite);
		if (!U.IsValid())
		{
			UFont* Font = NewObject<UFont>(GetTransientPackage());
			Font->FontCacheType = EFontCacheType::Runtime;
			Font->GetMutableInternalCompositeFont() = *Composite;
			U.Reset(Font);
		}
		FSlateFontInfo Out(U.Get(), F.Size, F.TypefaceFontName);
		Out.LetterSpacing = F.LetterSpacing;
		return Out;
	}
	FSlateFontInfo Sans(float Px, int32 Weight) { return Canvasable(S2CUi::Font(S2CUi::EFace::Tight, Px, Weight)); }
	FSlateFontInfo MonoF(float Px, int32 Weight) { return Canvasable(S2CUi::Font(S2CUi::EFace::Mono, Px, Weight)); }

	// a 2D canvas's few calls, on a UCanvas
	struct FPaint
	{
		UCanvas* C = nullptr;
		TSharedPtr<FSlateFontMeasure> M;

		void Rect(float X, float Y, float W, float H, const FLinearColor& Col) const
		{
			FCanvasTileItem T(FVector2D(X, Y), GWhiteTexture, FVector2D(W, H), Col);
			T.BlendMode = SE_BLEND_Opaque;
			C->DrawItem(T);
		}
		static TArray<FVector2D> RoundPath(float X, float Y, float W, float H, float R)
		{
			TArray<FVector2D> P;
			R = FMath::Min(R, FMath::Min(W, H) / 2);
			const FVector2D Corners[] = { { X + W - R, Y + R }, { X + W - R, Y + H - R }, { X + R, Y + H - R }, { X + R, Y + R } };
			for (int32 K = 0; K < 4; ++K)
				for (int32 I = 0; I <= 6; ++I)
				{
					const float A = (-90.f + K * 90.f + I * 15.f) * PI / 180.f;
					P.Add(Corners[K] + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R);
				}
			return P;
		}
		void Fan(const TArray<FVector2D>& P, const FVector2D& Centre, const FLinearColor& Col) const
		{
			TArray<FCanvasUVTri> Tris;
			for (int32 I = 0; I < P.Num(); ++I)
			{
				FCanvasUVTri T;
				T.V0_Pos = Centre; T.V1_Pos = P[I]; T.V2_Pos = P[(I + 1) % P.Num()];
				T.V0_Color = T.V1_Color = T.V2_Color = Col;
				Tris.Add(T);
			}
			FCanvasTriangleItem Item(Tris, GWhiteTexture);
			Item.BlendMode = SE_BLEND_Opaque;
			C->DrawItem(Item);
		}
		void Round(float X, float Y, float W, float H, float R, const FLinearColor& Col) const { Fan(RoundPath(X, Y, W, H, R), FVector2D(X + W / 2, Y + H / 2), Col); }
		void RoundStroke(float X, float Y, float W, float H, float R, const FLinearColor& Col, float Width) const
		{
			const TArray<FVector2D> P = RoundPath(X, Y, W, H, R);
			for (int32 I = 0; I < P.Num(); ++I)
			{
				FCanvasLineItem L(P[I], P[(I + 1) % P.Num()]);
				L.LineThickness = Width;
				L.SetColor(Col);
				C->DrawItem(L);
			}
		}
		void Disc(float X, float Y, float R, const FLinearColor& Col) const
		{
			TArray<FVector2D> P;
			for (int32 I = 0; I < 24; ++I) P.Add(FVector2D(X, Y) + FVector2D(FMath::Cos(I * 2 * PI / 24), FMath::Sin(I * 2 * PI / 24)) * R);
			Fan(P, FVector2D(X, Y), Col);
		}
		/** A quad lit bottom-to-top in two gradient stops (the analyser's bars). */
		void Gradient(float X, float Y, float W, float H, const FLinearColor& Bottom, const FLinearColor& Top) const
		{
			TArray<FCanvasUVTri> Tris;
			FCanvasUVTri A, B;
			A.V0_Pos = FVector2D(X, Y + H); A.V1_Pos = FVector2D(X + W, Y + H); A.V2_Pos = FVector2D(X + W, Y);
			A.V0_Color = A.V1_Color = Bottom; A.V2_Color = Top;
			B.V0_Pos = FVector2D(X, Y + H); B.V1_Pos = FVector2D(X + W, Y); B.V2_Pos = FVector2D(X, Y);
			B.V0_Color = Bottom; B.V1_Color = B.V2_Color = Top;
			Tris.Add(A); Tris.Add(B);
			FCanvasTriangleItem Item(Tris, GWhiteTexture);
			Item.BlendMode = SE_BLEND_Opaque;
			C->DrawItem(Item);
		}
		float Width(const FString& S, const FSlateFontInfo& F) const { return S.IsEmpty() ? 0.f : float(M->Measure(S, F).X); }
		/** fillText with textBaseline middle; Align 0 left, .5 centre, 1 right. */
		void Text(const FString& S, const FSlateFontInfo& F, const FLinearColor& Col, float X, float Y, float Align = 0.f) const
		{
			if (S.IsEmpty()) return;
			const float H = float(M->GetMaxCharacterHeight(F));
			FCanvasTextItem T(FVector2D(X - Width(S, F) * Align, Y - H / 2), FText::FromString(S), F, Col);
			C->DrawItem(T);
		}
		FString Fit(const FString& S, const FSlateFontInfo& F, float Max) const
		{
			if (Width(S, F) <= Max) return S;
			FString T = S;
			while (T.Len() > 1 && Width(T + TEXT("…"), F) > Max) T.LeftChopInline(1);
			return T.TrimEnd() + TEXT("…");
		}
	};

	template <typename F>
	void Paint(AActor* Owner, UTextureRenderTarget2D* RT, F&& Body)
	{
		if (!Owner || !RT || !FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer()) return;
		UCanvas* Canvas = nullptr;
		FVector2D Size;
		FDrawToRenderTargetContext Ctx;
		UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(Owner, RT, Canvas, Size, Ctx);
		if (Canvas && Canvas->Canvas)
		{
			FPaint P{ Canvas, FSlateApplication::Get().GetRenderer()->GetFontMeasureService() };
			Canvas->Canvas->PushAbsoluteTransform(FScaleMatrix(FVector(CanvasScale, -CanvasScale, 1.0)) * FTranslationMatrix(FVector(0.0, Size.Y, 0.0)));
			Body(P, float(Size.X) / CanvasScale, float(Size.Y) / CanvasScale);
			Canvas->Canvas->PopTransform();
		}
		UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(Owner, Ctx);
		// the target's mips (bAutoGenerateMips, as S2C::DrawScreen): the canvas draws mip 0 alone, and the monitor
		// seen from the desk samples the smaller ones, which stayed black (the user saw the screens go dark)
		RT->UpdateResourceImmediate(false);
	}

	// an in-place radix-2 FFT (the analyser's 1024 points)
	void Fft(TArray<float>& Re, TArray<float>& Im)
	{
		const int32 N = Re.Num();
		for (int32 I = 1, J = 0; I < N; ++I)
		{
			int32 Bit = N >> 1;
			for (; J & Bit; Bit >>= 1) J ^= Bit;
			J ^= Bit;
			if (I < J) { Swap(Re[I], Re[J]); Swap(Im[I], Im[J]); }
		}
		for (int32 Len = 2; Len <= N; Len <<= 1)
		{
			const double A = -2 * PI / Len;
			for (int32 I = 0; I < N; I += Len)
				for (int32 K = 0; K < Len / 2; ++K)
				{
					const float Wr = float(FMath::Cos(A * K)), Wi = float(FMath::Sin(A * K));
					const float Xr = Re[I + K + Len / 2] * Wr - Im[I + K + Len / 2] * Wi, Xi = Re[I + K + Len / 2] * Wi + Im[I + K + Len / 2] * Wr;
					Re[I + K + Len / 2] = Re[I + K] - Xr; Im[I + K + Len / 2] = Im[I + K] - Xi;
					Re[I + K] += Xr; Im[I + K] += Xi;
				}
		}
	}
}

bool S2C::FFohScreens::Init(AActor* InOwner)
{
	Owner = InOwner;
	UWorld* World = InOwner ? InOwner->GetWorld() : nullptr;
	UMaterialInterface* Led = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Porting/Materials/M_S2C_LedScreen.M_S2C_LedScreen"));
	if (!World || !Led) return false;
	struct FWant { const TCHAR* SlotName; FScreen* Screen; int32 W, H; };
	const FWant Wants[] = { { TEXT("Audio_channel_display"), &Show, 1120, 480 }, { TEXT("Audio_routing_display"), &Room, 1120, 480 },
		{ TEXT("Cue_stack_monitor"), &Light, 1560, 560 } };
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		TArray<UStaticMeshComponent*> Meshes;
		It->GetComponents(Meshes);
		for (UStaticMeshComponent* M : Meshes)
		{
			// the GLB's material name survives as the slot name
			const TArray<FName> Slots = M->GetMaterialSlotNames();
			for (int32 I = 0; I < Slots.Num(); ++I)
				for (const FWant& W : Wants)
				{
					if (W.Screen->IsValid() || !Slots[I].ToString().Contains(W.SlotName)) continue;
					UTextureRenderTarget2D* RT = S2C::MakeScreenTarget(InOwner, float(W.W) / W.H, int32(W.W * CanvasScale));
					UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Led, M);
					Mid->SetTextureParameterValue(TEXT("Art"), RT);
					Mid->SetVectorParameterValue(TEXT("Pix"), FLinearColor(W.W * CanvasScale * 4.f, W.H * CanvasScale * 4.f, 0, 0));   // an LCD: no diode grid
					Mid->SetScalarParameterValue(TEXT("Bright"), .82f);   // MeshBasicMaterial colour 0.82
					M->SetMaterial(I, Mid);
					W.Screen->Target = RT;
					W.Screen->Centre = M->Bounds.Origin;
				}
		}
	}
	UE_LOG(LogS2CFoh, Log, TEXT("FohScreens: show %s, room %s, cues %s"), Show.IsValid() ? TEXT("yes") : TEXT("missing"),
		Room.IsValid() ? TEXT("yes") : TEXT("missing"), Light.IsValid() ? TEXT("yes") : TEXT("missing"));
	return Show.IsValid() || Room.IsValid() || Light.IsValid();
}

void S2C::FFohScreens::SetCover(const FSleeve* Sleeve)
{
	Cover.Reset();
	if (!Sleeve || !Sleeve->IsValid()) return;
	constexpr int32 N = 336;   // the monitor's sleeve cell
	TArray<FColor> Px;
	FImageUtils::ImageResize(Sleeve->Size, Sleeve->Size, Sleeve->Pixels, N, N, Px, false, false);
	UTexture2D* T = UTexture2D::CreateTransient(N, N, PF_B8G8R8A8);
	if (!T) return;
	T->SRGB = false;   // sRGB values drawn as they are, as the walls' sleeves are
	T->Filter = TF_Bilinear;
	void* Data = T->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
	FMemory::Memcpy(Data, Px.GetData(), Px.Num() * sizeof(FColor));
	T->GetPlatformData()->Mips[0].BulkData.Unlock();
	T->UpdateResource();
	Cover.Reset(T);
	Show.Last = -1.0;   // redraw with it
}

bool S2C::FFohScreens::Due(FScreen& S, double Time, double Hz)
{
	if (!S.IsValid() || Time - S.Last < 1.0 / Hz) return false;
	S.Last = Time;
	return true;
}

void S2C::FFohScreens::Update(double Time, const FVector& Camera, const FFohState& S)
{
	auto Close = [&](const FScreen& X) { return X.IsValid() && FVector::Dist(X.Centre, Camera) < Near; };
	if (!Close(Show) && !Close(Room) && !Close(Light)) return;
	if (Due(Show, Time, S.bPlaying ? 4 : 1)) DrawShow(S);
	if (Room.IsValid() && Time - Room.Last >= 1.0 / (S.bPlaying ? 20 : 2))
	{
		ReadRta(S, Time);
		Room.Last = Time;
		DrawRoom(S);
	}
	if (Due(Light, Time, 10)) DrawLight(S);
	// -S2CScreenDump=<dir>: the three pictures as the monitors show them, once a song has played a while
	static FString Dump = [] { FString D; FParse::Value(FCommandLine::Get(), TEXT("S2CScreenDump="), D); return D; }();
	if (!Dump.IsEmpty() && !bDumped && S.bPlaying && S.Position > 20.0 && Owner.IsValid())
	{
		bDumped = true;
		const TPair<FScreen*, const TCHAR*> All[] = { { &Show, TEXT("foh-show.png") }, { &Room, TEXT("foh-room.png") }, { &Light, TEXT("foh-light.png") } };
		for (const auto& [Screen, Name] : All)
			if (Screen->IsValid()) UKismetRenderingLibrary::ExportRenderTarget(Owner.Get(), Screen->Target.Get(), Dump, Name);
	}
}

// beat.js / WebAudio AnalyserNode: a 1024-point Blackman FFT of what is heard, smoothed 0.8, -100..-30 dB to 0..1;
// then foh-screens.js readRta: each 1/3-octave-ish band's highest bin, falling at e^-6t, its peak at 0.25/s
void S2C::FFohScreens::ReadRta(const FFohState& S, double Time)
{
	constexpr int32 N = 1024;
	const float Dt = float(FMath::Min(.5, Time - LastRta));
	LastRta = Time;
	const float Fall = FMath::Exp(-Dt * 6.f), PeakFall = Dt * .25f;
	TArray<float> Bins;
	if (S.bPlaying && S.Pcm && S.PcmRate > 0)
	{
		const int64 End = int64(S.Position * S.PcmRate);
		TArray<float> Re, Im;
		Re.SetNumZeroed(N);
		Im.SetNumZeroed(N);
		for (int32 I = 0; I < N; ++I)
		{
			const int64 K = End - N + I;
			const float X = K >= 0 && K < S.Pcm->Num() ? (*S.Pcm)[K] : 0.f;
			const float A = 2 * PI * I / N;
			Re[I] = X * (.42f - .5f * FMath::Cos(A) + .08f * FMath::Cos(2 * A));
		}
		Fft(Re, Im);
		if (Smoothed.Num() != N / 2) Smoothed.Init(0.f, N / 2);
		// smoothingTimeConstant 0.8 per analyser read (the web reads every frame; here 20 times a second)
		const float Keep = FMath::Pow(.8f, FMath::Max(1.f, Dt * 60.f));
		Bins.SetNumUninitialized(N / 2);
		for (int32 K = 0; K < N / 2; ++K)
		{
			const float Mag = FMath::Sqrt(Re[K] * Re[K] + Im[K] * Im[K]) / N;
			Smoothed[K] = Keep * Smoothed[K] + (1 - Keep) * Mag;
			const float Db = 20.f * FMath::LogX(10.f, FMath::Max(Smoothed[K], 1e-12f));
			Bins[K] = FMath::Clamp((Db + 100.f) / 70.f, 0.f, 1.f);
		}
	}
	const float BinHz = S.PcmRate > 0 ? float(S.PcmRate) / N : 1.f;
	constexpr float Lo = 40.f, Hi = 16000.f;
	for (int32 B = 0; B < Bands; ++B)
	{
		float V = 0.f;
		if (Bins.Num())
		{
			const float A0 = Lo * FMath::Pow(Hi / Lo, float(B) / Bands), A1 = Lo * FMath::Pow(Hi / Lo, float(B + 1) / Bands);
			const int32 A = FMath::Max(1, FMath::FloorToInt(A0 / BinHz)), Z = FMath::Max(A, FMath::Min(Bins.Num() - 1, FMath::CeilToInt(A1 / BinHz)));
			for (int32 I = A; I <= Z && I < Bins.Num(); ++I) V = FMath::Max(V, Bins[I]);
		}
		Level[B] = FMath::Max(V, Level[B] * Fall);
		Peak[B] = FMath::Max(Level[B], Peak[B] - PeakFall);
	}
}

// ── audio, left: the show ──
void S2C::FFohScreens::DrawShow(const FFohState& S)
{
	Paint(Owner.Get(), Show.Target.Get(), [&](const FPaint& P, float W, float H)
	{
		P.Rect(0, 0, W, H, Bg);
		// the venue bar
		P.Rect(0, 0, W, 76, PanelC);
		P.Text(TEXT("SHOW"), MonoF(20, 600), DimC, 28, 38);
		const FString Name = S.Venue ? S.Venue->Name.ToUpper() : FString();
		const FSlateFontInfo NameF = Sans(34, 700);
		P.Text(Name, NameF, TextC, 112, 39);
		const float NameW = P.Width(Name, NameF);
		if (S.Venue) P.Text(FString::Printf(TEXT("%s · %s"), *S.Venue->Type, *S.Venue->Capacity.ToUpper()), MonoF(22, 500), Soft, 112 + NameW + 26, 40);
		P.Disc(W - 120, 38, 9, S.bPlaying ? Live : DimC);
		P.Text(S.bPlaying ? TEXT("ON AIR") : TEXT("STANDBY"), MonoF(20, 700), S.bPlaying ? Live : DimC, W - 102, 39);

		// the sleeve
		const float Art = 336, Ax = 28, Ay = 104;
		P.Rect(Ax, Ay, Art, Art, PanelC);
		if (Cover && !S.Title.IsEmpty())
		{
			FCanvasTileItem T(FVector2D(Ax, Ay), Cover->GetResource(), FVector2D(Art, Art), FLinearColor::White);
			T.BlendMode = SE_BLEND_Opaque;
			P.C->DrawItem(T);
		}
		P.RoundStroke(Ax, Ay, Art, Art, 0, LineC, 2);

		const float X0 = Ax + Art + 36, X1 = W - 32, Wd = X1 - X0;
		if (S.Title.IsEmpty())
		{
			P.Text(TEXT("NO FILE LOADED"), MonoF(30, 600), DimC, X0, Ay + 40);
			return;
		}
		P.Text(TEXT("NOW PLAYING"), MonoF(18, 600), DimC, X0, Ay + 14);
		const FSlateFontInfo TitleF = Sans(50, 700), ArtistF = Sans(30, 500);
		P.Text(P.Fit(S.Title, TitleF, Wd), TitleF, TextC, X0, Ay + 62);
		P.Text(P.Fit(S.Artist, ArtistF, Wd), ArtistF, Soft, X0, Ay + 108);

		// the waveform, played part lit, and the playhead
		const float Wy = Ay + 146, Wh = 118, Mid = Wy + Wh / 2;
		P.Rect(X0, Wy, Wd, Wh, PanelC);
		const double K = S.Duration > 0 ? FMath::Clamp(S.Position / S.Duration, 0.0, 1.0) : 0.0;
		const int32 BarsN = FMath::FloorToInt(Wd / 4);
		for (int32 I = 0; I < BarsN; ++I)
		{
			float Pk = .08f;
			if (S.Peaks && S.Peaks->Num())
			{
				const int32 Np = S.Peaks->Num();
				const int32 A = FMath::FloorToInt(float(I) / BarsN * Np), B = FMath::Max(A + 1, FMath::FloorToInt(float(I + 1) / BarsN * Np));
				for (int32 J = A; J < B && J < Np; ++J) Pk = FMath::Max(Pk, (*S.Peaks)[J]);
			}
			const float Hb = FMath::Max(2.f, Pk * (Wh - 10));
			P.Rect(X0 + I * 4, Mid - Hb / 2, 3, Hb, float(I) / BarsN <= K ? AccentC : Bar);
		}
		P.Rect(X0 + float(K) * Wd - 1.5f, Wy - 6, 3, Wh + 12, FLinearColor::White);
		const FSlateFontInfo TimeF = MonoF(24, 600);
		P.Text(Clock(S.Position), TimeF, TextC, X0, Wy + Wh + 26);
		P.Text(Clock(S.Duration), TimeF, TextC, X1, Wy + Wh + 26, 1.f);

		// what is cued next
		const float Ny = Ay + Art - 14;
		P.Text(TEXT("NEXT ▸"), MonoF(22, 700), DimC, X0, Ny);
		const FSlateFontInfo NextF = Sans(26, 500);
		P.Text(P.Fit(S.NextSong.IsEmpty() ? FString(TEXT("—")) : S.NextSong, NextF, Wd - 110), NextF, S.NextSong.IsEmpty() ? DimC : TextC, X0 + 108, Ny + 1);
	});
}

// ── audio, right: the room ──
void S2C::FFohScreens::DrawRoom(const FFohState& S)
{
	Paint(Owner.Get(), Room.Target.Get(), [&](const FPaint& P, float W, float H)
	{
		P.Rect(0, 0, W, H, Bg);
		P.Rect(0, 0, W, 56, PanelC);
		P.Text(TEXT("ROOM / SYSTEM"), MonoF(24, 700), TextC, 28, 29);
		P.Text(S.Venue ? S.Venue->Name.ToUpper() : FString(), MonoF(20, 500), Soft, 250, 30);
		P.Text(TEXT("RTA · 1/3 OCT · dB"), MonoF(20, 500), DimC, W - 28, 30, 1.f);

		// the analyser: bars and their peaks, over a dB grid
		const float Gx = 64, Gy = 72, Gw = W - 92, Gh = 214;
		P.Rect(Gx, Gy, Gw, Gh, PanelC);
		for (int32 D = 0; D <= 4; ++D)
		{
			const float Y = Gy + D * Gh / 4;
			P.Rect(Gx, Y, Gw, 1, LineC);
			P.Text(FString::FromInt(-D * 15), MonoF(15, 500), DimC, Gx - 8, Y, 1.f);
		}
		const float Bw = Gw / Bands;
		for (int32 B = 0; B < Bands; ++B)
		{
			const float V = Level[B], Pk = Peak[B], Hb = V * Gh, X = Gx + B * Bw + 2;
			// green at the floor, the accent at 70 %, red at the top: the bar shows the part of that ramp it reaches
			if (Hb > .5f)
			{
				const float Split = FMath::Min(V, .7f);
				auto At = [](float T) { return T <= .7f ? FMath::Lerp(Green, AccentC, T / .7f) : FMath::Lerp(AccentC, Live, (T - .7f) / .3f); };
				P.Gradient(X, Gy + Gh - Split * Gh, Bw - 4, Split * Gh, Green, At(Split));
				if (V > .7f) P.Gradient(X, Gy + Gh - Hb, Bw - 4, Hb - Split * Gh, At(.7f), At(V));
			}
			P.Rect(X, Gy + Gh - Pk * Gh - 2, Bw - 4, 3, FLinearColor::White);
		}
		const TPair<float, const TCHAR*> Marks[] = { { 63.f, TEXT("63") }, { 250.f, TEXT("250") }, { 1000.f, TEXT("1k") }, { 4000.f, TEXT("4k") }, { 16000.f, TEXT("16k") } };
		for (const auto& [Hz, Label] : Marks)
		{
			const float B = FMath::Loge(Hz / 40.f) / FMath::Loge(16000.f / 40.f) * Bands;
			P.Text(Label, MonoF(15, 500), DimC, Gx + B * Bw, Gy + Gh + 16, .5f);
		}

		// the room's figures
		auto Fig = [&](const TCHAR* Key) { const FString* V = S.Venue ? S.Venue->Acoustics.Find(Key) : nullptr; return V ? *V : FString(TEXT("—")); };
		const TPair<const TCHAR*, FString> Cells[] = {
			{ TEXT("RT60"), Fig(TEXT("rt60")) }, { TEXT("RT60 125 Hz"), Fig(TEXT("rt60 @125Hz")) }, { TEXT("BASS RATIO"), Fig(TEXT("bass ratio")) },
			{ TEXT("SPACIOUSNESS"), Fig(TEXT("spaciousness")) }, { TEXT("WARMTH"), Fig(TEXT("warmth")).ToUpper() },
			{ TEXT("FIRST REFL."), S.Venue ? S.Venue->FirstReflection : FString(TEXT("—")) }, { TEXT("DISTANCE"), S.Venue ? S.Venue->Distance : FString(TEXT("—")) },
			{ TEXT("LEVEL"), Fig(TEXT("level")) } };
		const float Cw = (W - 56) / 4;
		for (int32 I = 0; I < 8; ++I)
		{
			const float X = 28 + (I % 4) * Cw, Y = 330 + (I / 4) * 74;
			P.Rect(X, Y, Cw - 12, 64, PanelC);
			P.Text(Cells[I].Key, MonoF(15, 600), DimC, X + 14, Y + 18);
			P.Text(Cells[I].Value.IsEmpty() ? FString(TEXT("—")) : Cells[I].Value, MonoF(26, 700), TextC, X + 14, Y + 45);
		}
	});
}

// ── light, left: the cues and playback state ──
void S2C::FFohScreens::DrawLight(const FFohState& S)
{
	Paint(Owner.Get(), Light.Target.Get(), [&](const FPaint& P, float W, float H)
	{
		const bool bManual = S.bManual, bPlaying = S.bPlaying;
		const FLinearColor Mode = bManual ? AccentC : Green;
		P.Rect(0, 0, W, H, Bg);
		P.Rect(32, 82, W - 64, 2, LineC);
		P.Text(TEXT("Lighting cues"), Sans(36, 700), TextC, 34, 44);
		P.Round(W - 228, 20, 194, 48, 8, PanelC);
		P.Text(bManual ? TEXT("MANUAL") : TEXT("AUTO"), MonoF(23, 700), Mode, W - 131, 45, .5f);

		constexpr int32 Cols = 4;
		constexpr float Gx = 34, Gy = 104, Cw = 245, Ch = 128, Gap = 12;
		for (int32 I = 0; I < UE_ARRAY_COUNT(Cues); ++I)
		{
			const FCue& Cue = Cues[I];
			const float X = Gx + (I % Cols) * (Cw + Gap), Y = Gy + (I / Cols) * (Ch + Gap);
			const bool bHit = Cue.Part == -2;
			const bool bActive = bHit ? S.HitT < .6 : bPlaying && S.Part == Cue.Part;
			const FLinearColor Col = bHit ? TextC : Mode;
			P.Round(X, Y, Cw, Ch, 10, bActive ? (bHit ? Hex(0x272d39) : bManual ? Hex(0x39291e) : Hex(0x19312d)) : PanelC);
			P.RoundStroke(X, Y, Cw, Ch, 10, bActive ? Col : LineC, bActive ? 3.f : 1.5f);
			P.Round(X + 16, Y + 15, 46, 34, 5, bActive ? Col : SlotBg);
			P.Text(Cue.Key, MonoF(22, 700), bActive ? Bg : Soft, X + 39, Y + 33, .5f);
			P.Text(Cue.Label, Sans(34, 700), bActive ? TextC : Soft, X + 16, Y + 91);
		}

		const float Sx = 1072, Sw = W - Sx - 34, Sh = 3 * Ch + 2 * Gap;
		P.Round(Sx, Gy, Sw, Sh, 10, PanelC);
		P.RoundStroke(Sx, Gy, Sw, Sh, 10, LineC, 1.5f);
		const float Tx = Sx + 26;
		P.Text(TEXT("CURRENT CUE"), MonoF(21, 600), Soft, Tx, 142);
		P.Text(bPlaying ? CueLabel(S.Part) : FString(TEXT("Standby")), Sans(52, 700), bPlaying ? Mode : TextC, Tx, 198);
		P.Rect(Tx, 247, Sw - 52, 2, LineC);
		P.Text(TEXT("NEXT CUE"), MonoF(21, 600), Soft, Tx, 284);
		const bool bNext = bPlaying && !bManual && S.NextPart >= 0;
		P.Text(bNext ? CueLabel(S.NextPart) : bManual ? FString(TEXT("Held manually")) : FString(TEXT("—")), Sans(38, 700), TextC, Tx, 329);
		if (bNext) P.Text(Clock(S.ToNext), MonoF(22, 600), Soft, Sx + Sw - 26, 330, 1.f);
		P.Rect(Tx, 376, Sw - 52, 2, LineC);
		P.Text(TEXT("BEAT"), MonoF(21, 600), Soft, Tx, 419);
		const int32 Beat = FMath::FloorToInt(FMath::Max(0.0, S.Beat)) % 4;
		for (int32 I = 0; I < 4; ++I) P.Round(Tx + I * 102, 448, 92, 34, 5, bPlaying && I == Beat ? Mode : SlotBg);
	});
}
