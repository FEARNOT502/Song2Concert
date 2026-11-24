#include "Show/S2CPalette.h"

#include "ImageUtils.h"
#include "Show/S2CScreenArt.h"

namespace
{
	double Clamp01(double X) { return FMath::Clamp(X, 0.0, 1.0); }
	double Smooth(double A, double B, double X) { const double T = Clamp01((X - A) / (B - A)); return T * T * (3 - 2 * T); }

	FVector3d SrgbToOklab(double R, double G, double B)
	{
		auto L = [](double X) { return X <= 0.04045 ? X / 12.92 : FMath::Pow((X + 0.055) / 1.055, 2.4); };
		R = L(R); G = L(G); B = L(B);
		const double l = FMath::Pow(0.4122214708 * R + 0.5363325363 * G + 0.0514459929 * B, 1.0 / 3);
		const double m = FMath::Pow(0.2119034982 * R + 0.6806995451 * G + 0.1073969566 * B, 1.0 / 3);
		const double s = FMath::Pow(0.0883024619 * R + 0.2817188376 * G + 0.6299787005 * B, 1.0 / 3);
		return { 0.2104542553 * l + 0.793617785 * m - 0.0040720468 * s,
			1.9779984951 * l - 2.428592205 * m + 0.4505937099 * s,
			0.0259040371 * l + 0.7827717662 * m - 0.808675766 * s };
	}

	FVector3d OklabToLinear(double L, double A, double B)
	{
		const double l = FMath::Pow(L + 0.3963377774 * A + 0.2158037573 * B, 3);
		const double m = FMath::Pow(L - 0.1055613458 * A - 0.0638541728 * B, 3);
		const double s = FMath::Pow(L - 0.0894841775 * A - 1.291485548 * B, 3);
		return { 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
			-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
			-0.0041960863 * l - 0.7034186147 * m + 1.707614701 * s };
	}

	bool InGamut(double L, double C, double H)
	{
		const FVector3d P = OklabToLinear(L, C * FMath::Cos(H), C * FMath::Sin(H));
		return P.X >= -1e-4 && P.Y >= -1e-4 && P.Z >= -1e-4 && P.X <= 1.0001 && P.Y <= 1.0001 && P.Z <= 1.0001;
	}

	double MaxChroma(double L, double H)
	{
		double Lo = 0, Hi = 0.37;
		for (int32 i = 0; i < 20; ++i) { const double M = (Lo + Hi) / 2; if (InGamut(L, M, H)) Lo = M; else Hi = M; }
		return Lo;
	}

	// where a hue is most colourful (yellow near white, blue deep down)
	double CuspL(double H)
	{
		double Best = 0.7, Bc = 0;
		for (double L = 0.35; L <= 0.97; L += 0.02) { const double C = MaxChroma(L, H); if (C > Bc) { Bc = C; Best = L; } }
		return Best;
	}

	FLinearColor LedColor(double L0, double H, double Sat, double Pull = 0.65)
	{
		const double L = Pull > 0 ? FMath::Clamp(FMath::Lerp(L0, CuspL(H), Pull), 0.55, 0.92) : L0;
		const double C = MaxChroma(L, H) * Sat;
		const FVector3d P = OklabToLinear(L, C * FMath::Cos(H), C * FMath::Sin(H));
		return FLinearColor(float(Clamp01(P.X)), float(Clamp01(P.Y)), float(Clamp01(P.Z)));
	}

	struct FGroup { double L = 0, C = 0, H = 0, Area = 0, Score = 0; };

	double Rel(const FGroup& X) { return Clamp01(X.C / FMath::Max(0.02, MaxChroma(FMath::Clamp(X.L, 0.2, 0.95), X.H))); }
	double HueDist(double A, double B) { const double D = FMath::Fmod(FMath::Abs(A - B), UE_DOUBLE_TWO_PI); return FMath::Min(D, UE_DOUBLE_TWO_PI - D); }
}

FLinearColor S2C::Kelvin(float K)
{
	const double T = K / 100.0;
	double R, G, B;
	if (T <= 66) { R = 255; G = 99.47 * FMath::Loge(T) - 161.12; B = T <= 19 ? 0 : 138.52 * FMath::Loge(T - 10) - 305.04; }
	else { R = 329.7 * FMath::Pow(T - 60, -0.1332); G = 288.12 * FMath::Pow(T - 60, -0.0755); B = 255; }
	auto Lin = [](double X) { X = Clamp01(X / 255); return float(X <= 0.04045 ? X / 12.92 : FMath::Pow((X + 0.055) / 1.055, 2.4)); };
	return FLinearColor(Lin(R), Lin(G), Lin(B));
}

S2C::FPalette S2C::AppPalette()
{
	return { FLinearColor::FromSRGBColor(FColor(0xFF, 0x97, 0x45)), FLinearColor::FromSRGBColor(FColor(0xC8, 0x6B, 0xFF)),
		FLinearColor::FromSRGBColor(FColor(0x7F, 0xB8, 0xFF)), FLinearColor::FromSRGBColor(FColor(0xFF, 0xD0, 0x8A)), TEXT("app") };
}

S2C::FPalette S2C::ExtractPalette(const FSleeve& Sleeve)
{
	if (!Sleeve.IsValid()) return AppPalette();
	constexpr int32 T = 64, N = T * T;
	TArray<FColor> Px;
	FImageUtils::ImageResize(Sleeve.Size, Sleeve.Size, Sleeve.Pixels, T, T, Px, false, false);

	// the visibly coloured pixels, counted by area, a little more weight toward the middle
	struct FPt { double L, A, B, W; };
	TArray<FPt> Pts;
	for (int32 i = 0; i < Px.Num(); ++i)
	{
		const FVector3d Lab = SrgbToOklab(Px[i].R / 255.0, Px[i].G / 255.0, Px[i].B / 255.0);
		const double C = FMath::Sqrt(Lab.Y * Lab.Y + Lab.Z * Lab.Z);
		if (C < 0.03 || Lab.X < 0.12 || Lab.X > 0.97) continue;
		const double X = i % T, Y = i / T;
		const double W = 1 + 0.35 * (1 - FMath::Sqrt(FMath::Square(X / T - 0.5) + FMath::Square(Y / T - 0.5)) * 2);
		Pts.Add({ Lab.X, Lab.Y, Lab.Z, W });
	}
	const double Share = double(Pts.Num()) / N;
	if (Share < 0.004)
	{
		// a black-and-white sleeve: its light is white, cool to neutral
		return { Kelvin(6500), Kelvin(4800), Kelvin(8000), Kelvin(5600), TEXT("neutral") };
	}

	// k-means, seeded from the pixels furthest apart (deterministic)
	const int32 K = FMath::Min(6, Pts.Num());
	constexpr double LW = 0.5;
	auto D2 = [](const FPt& P, const FVector3d& Q) { return FMath::Square((P.L - Q.X) * LW) + FMath::Square(P.A - Q.Y) + FMath::Square(P.B - Q.Z); };
	TArray<FVector3d> Cent = { FVector3d(Pts[Pts.Num() / 2].L, Pts[Pts.Num() / 2].A, Pts[Pts.Num() / 2].B) };
	TArray<double> Near;
	for (const FPt& P : Pts) Near.Add(D2(P, Cent[0]));
	while (Cent.Num() < K)
	{
		int32 Bi = 0;
		for (int32 i = 1; i < Pts.Num(); ++i) if (Near[i] > Near[Bi]) Bi = i;
		if (Near[Bi] < 1e-5) break;
		Cent.Add(FVector3d(Pts[Bi].L, Pts[Bi].A, Pts[Bi].B));
		for (int32 i = 0; i < Pts.Num(); ++i) Near[i] = FMath::Min(Near[i], D2(Pts[i], Cent.Last()));
	}
	TArray<int32> Own;
	Own.SetNumZeroed(Pts.Num());
	for (int32 It = 0; It < 10; ++It)
	{
		for (int32 i = 0; i < Pts.Num(); ++i)
		{
			int32 Bk = 0; double Bd = TNumericLimits<double>::Max();
			for (int32 k = 0; k < Cent.Num(); ++k) { const double D = D2(Pts[i], Cent[k]); if (D < Bd) { Bd = D; Bk = k; } }
			Own[i] = Bk;
		}
		TArray<FVector4d> Sum;
		Sum.SetNumZeroed(Cent.Num());
		for (int32 i = 0; i < Pts.Num(); ++i) Sum[Own[i]] += FVector4d(Pts[i].L * Pts[i].W, Pts[i].A * Pts[i].W, Pts[i].B * Pts[i].W, Pts[i].W);
		for (int32 k = 0; k < Cent.Num(); ++k) if (Sum[k].W > 0) Cent[k] = FVector3d(Sum[k].X, Sum[k].Y, Sum[k].Z) / Sum[k].W;
	}
	double WSum = 0;
	for (const FPt& P : Pts) WSum += P.W;
	TArray<FGroup> Groups;
	for (int32 k = 0; k < Cent.Num(); ++k)
	{
		double W = 0;
		for (int32 i = 0; i < Pts.Num(); ++i) if (Own[i] == k) W += Pts[i].W;
		FGroup G;
		G.L = Cent[k].X; G.C = FMath::Sqrt(Cent[k].Y * Cent[k].Y + Cent[k].Z * Cent[k].Z); G.H = FMath::Atan2(Cent[k].Z, Cent[k].Y);
		G.Area = W / WSum * Share;
		if (G.Area > 0) Groups.Add(G);
	}
	// two groups that are the same colour to the eye are one
	Groups.StableSort([](const FGroup& X, const FGroup& Y) { return X.Area > Y.Area; });
	TArray<FGroup> Merged;
	for (const FGroup& X : Groups)
	{
		FGroup* M = Merged.FindByPredicate([&X](const FGroup& Y)
		{
			const double Dx = X.C * FMath::Cos(X.H) - Y.C * FMath::Cos(Y.H), Dy = X.C * FMath::Sin(X.H) - Y.C * FMath::Sin(Y.H);
			return FMath::Sqrt(FMath::Square((X.L - Y.L) * 0.8) + Dx * Dx + Dy * Dy) < 0.06;
		});
		if (M) M->Area += X.Area; else Merged.Add(X);
	}
	Groups = MoveTemp(Merged);
	// skin (warm, light-to-mid, not very saturated) is scored down
	for (FGroup& X : Groups)
	{
		X.Score = FMath::Pow(X.Area, 0.75) * Smooth(0.12, 0.5, Rel(X)) * Smooth(0.025, 0.06, X.C) * (0.75 + 0.25 * Smooth(0.2, 0.5, X.L));
		if (X.H > 0.45 && X.H < 1.25 && X.C < 0.13 && X.L > 0.45 && X.L < 0.88) X.Score *= 0.2;
	}
	Groups.StableSort([](const FGroup& X, const FGroup& Y) { return X.Score > Y.Score; });
	const FGroup& P = Groups[0];
	auto Differs = [](const FGroup& X, const FGroup& Y) { return HueDist(X.H, Y.H) > 0.5 || FMath::Abs(X.L - Y.L) > 0.28; };
	const FGroup* Q = nullptr;
	for (int32 i = 1; i < Groups.Num() && !Q; ++i) if (Differs(Groups[i], P) && Groups[i].Score > P.Score * 0.12) Q = &Groups[i];
	const FGroup* R = nullptr;
	for (int32 i = 1; i < Groups.Num() && !R; ++i)
	{
		const FGroup& X = Groups[i];
		if (&X != Q && Differs(X, P) && (!Q || Differs(X, *Q)) && X.Score > P.Score * 0.08) R = &X;
	}
	// the light keeps the colour's character: how deep it sits and how much of its hue it has
	auto Light = [](const FGroup& X, double Lift = 0)
	{
		const double L = FMath::Clamp(FMath::Lerp(X.L, CuspL(X.H), 0.35) + Lift, 0.5, 0.9);
		const double Sat = FMath::Clamp(0.4 + 0.75 * Rel(X), 0.45, 1.0);
		return LedColor(L, X.H, Sat, 0);
	};
	FPalette Out;
	Out.A = Light(P);
	Out.B = Q ? Light(*Q) : Light(P, P.L > 0.65 ? -0.16 : 0.14);
	FGroup Pale = P;
	Pale.C *= 0.55;
	Out.C = R ? Light(*R) : Q ? Light(P, P.L > 0.65 ? -0.14 : 0.12) : Light(Pale, 0.1);
	Out.D = LedColor(0.9, P.H, 0.3, 0);
	Out.Kind = Q ? TEXT("duo") : TEXT("mono");
	return Out;
}
