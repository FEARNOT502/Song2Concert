// Engine-independent C++20 port of src/three/songmap.js & waveformPeaks in src/songMap.js.
// No Unreal Engine headers allowed in this translation unit.

#include "S2CSongMapCore.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <utility>

namespace S2CSongMapCore
{
	namespace
	{
		constexpr double kPi = 3.14159265358979323846;

		// songmap.js:29
		inline double Clamp(double x, double a = 0.0, double b = 1.0)
		{
			return std::min(b, std::max(a, x));
		}

		// JavaScript Math.round(x) rounds toward +infinity on halves: floor(x + 0.5)
		inline int32_t JsRoundToInt(double x)
		{
			return static_cast<int32_t>(std::floor(x + 0.5));
		}

		// JavaScript (+val.toFixed(2)) / (+val.toFixed(3)) equivalent for finite numbers
		inline double RoundFixed(double Val, double Scale)
		{
			const double Scaled = Val * Scale;
			const double Rounded = (Scaled >= 0.0)
				? std::floor(Scaled + 0.5)
				: -std::floor(-Scaled + 0.5);
			double Out = Rounded / Scale;
			if (Out == 0.0)
			{
				Out = 0.0; // avoid -0.0
			}
			return Out;
		}

		// -- spectrum (songmap.js:31-136) --

		// songmap.js:33-44
		struct FFftPlan
		{
			int32_t N = 0;
			std::vector<uint32_t> Rev;
			std::vector<double> Cos;
			std::vector<double> Sin;
			std::vector<double> Re;
			std::vector<double> Im;
		};

		FFftPlan MakeFftPlan(int32_t N)
		{
			FFftPlan P;
			P.N = N;
			P.Rev.resize(static_cast<size_t>(N));
			int32_t Bits = 0;
			while ((1 << Bits) < N)
			{
				++Bits;
			}
			for (int32_t i = 0; i < N; ++i)
			{
				uint32_t r = 0;
				for (int32_t b = 0; b < Bits; ++b)
				{
					r |= static_cast<uint32_t>(((i >> b) & 1) << (Bits - 1 - b));
				}
				P.Rev[static_cast<size_t>(i)] = r;
			}
			P.Cos.resize(static_cast<size_t>(N / 2));
			P.Sin.resize(static_cast<size_t>(N / 2));
			for (int32_t i = 0; i < N / 2; ++i)
			{
				const double Angle = (2.0 * kPi * static_cast<double>(i)) / static_cast<double>(N);
				P.Cos[static_cast<size_t>(i)] = std::cos(Angle);
				P.Sin[static_cast<size_t>(i)] = -std::sin(Angle);
			}
			P.Re.assign(static_cast<size_t>(N), 0.0);
			P.Im.assign(static_cast<size_t>(N), 0.0);
			return P;
		}

		// songmap.js:47-65
		void RunFft(FFftPlan& P)
		{
			const int32_t N = P.N;
			for (int32_t i = 0; i < N; ++i)
			{
				const int32_t j = static_cast<int32_t>(P.Rev[static_cast<size_t>(i)]);
				if (j > i)
				{
					std::swap(P.Re[static_cast<size_t>(i)], P.Re[static_cast<size_t>(j)]);
					std::swap(P.Im[static_cast<size_t>(i)], P.Im[static_cast<size_t>(j)]);
				}
			}
			for (int32_t Size = 2; Size <= N; Size <<= 1)
			{
				const int32_t Half = Size >> 1;
				const int32_t Step = N / Size;
				for (int32_t i = 0; i < N; i += Size)
				{
					for (int32_t j = 0, k = 0; j < Half; ++j, k += Step)
					{
						const int32_t a = i + j;
						const int32_t b = a + Half;
						const double CosK = P.Cos[static_cast<size_t>(k)];
						const double SinK = P.Sin[static_cast<size_t>(k)];
						const double Reb = P.Re[static_cast<size_t>(b)];
						const double Imb = P.Im[static_cast<size_t>(b)];
						const double Tr = Reb * CosK - Imb * SinK;
						const double Ti = Reb * SinK + Imb * CosK;
						P.Re[static_cast<size_t>(b)] = P.Re[static_cast<size_t>(a)] - Tr;
						P.Im[static_cast<size_t>(b)] = P.Im[static_cast<size_t>(a)] - Ti;
						P.Re[static_cast<size_t>(a)] += Tr;
						P.Im[static_cast<size_t>(a)] += Ti;
					}
				}
			}
		}

		// songmap.js:67-68
		inline double HzToMel(double F)
		{
			return 2595.0 * std::log10(1.0 + F / 700.0);
		}

		inline double MelToHz(double M)
		{
			return 700.0 * (std::pow(10.0, M / 2595.0) - 1.0);
		}

		struct FMelBinWeight
		{
			int32_t Bin = 0;
			double Weight = 0.0;
		};

		// songmap.js:70-87
		std::vector<std::vector<FMelBinWeight>> BuildMelBank(int32_t NBins, double Sr, int32_t NMel, double FMin, double FMax)
		{
			std::vector<double> Pts;
			Pts.reserve(static_cast<size_t>(NMel + 2));
			const double MelMin = HzToMel(FMin);
			const double MelMax = HzToMel(FMax);
			for (int32_t i = 0; i < NMel + 2; ++i)
			{
				Pts.push_back(MelToHz(MelMin + ((MelMax - MelMin) * static_cast<double>(i)) / static_cast<double>(NMel + 1)));
			}

			auto BinHz = [NBins, Sr](int32_t k) -> double
			{
				return (static_cast<double>(k) * Sr) / static_cast<double>((NBins - 1) * 2);
			};

			std::vector<std::vector<FMelBinWeight>> Bank;
			Bank.reserve(static_cast<size_t>(NMel));
			for (int32_t m = 0; m < NMel; ++m)
			{
				const double Lo = Pts[static_cast<size_t>(m)];
				const double Center = Pts[static_cast<size_t>(m + 1)];
				const double Hi = Pts[static_cast<size_t>(m + 2)];
				std::vector<FMelBinWeight> Weights;
				for (int32_t k = 0; k < NBins; ++k)
				{
					const double F = BinHz(k);
					const double V = (F <= Lo || F >= Hi)
						? 0.0
						: (F <= Center ? (F - Lo) / (Center - Lo) : (Hi - F) / (Hi - Center));
					if (V > 0.0)
					{
						Weights.push_back({ k, V * (2.0 / (Hi - Lo)) });
					}
				}
				if (Weights.empty())
				{
					const int32_t k = JsRoundToInt((Center * static_cast<double>((NBins - 1) * 2)) / Sr);
					Weights.push_back({ std::min(NBins - 1, k), 1.0 });
				}
				Bank.push_back(std::move(Weights));
			}
			return Bank;
		}

		// songmap.js:89-90
		constexpr int32_t kNMel = 48;
		constexpr int32_t kNMfcc = 13;

		struct FSpectrumData
		{
			int32_t N = 0;
			int32_t Hop = 0;
			int32_t Nf = 0;
			double Fps = 0.0;
			std::vector<float> Mel;     // Nf * kNMel
			std::vector<float> Chroma;  // Nf * 12
			std::vector<float> Rms;     // Nf
		};

		// songmap.js:92-136
		FSpectrumData ComputeSpectrum(const float* X, size_t XLen, int32_t SrInt)
		{
			const double Sr = static_cast<double>(SrInt);
			const int32_t N = SrInt >= 20000 ? 2048 : 1024;
			const int32_t Hop = N / 4;
			const int32_t Nb = N / 2 + 1;
			const int32_t Nf = (XLen >= static_cast<size_t>(N))
				? static_cast<int32_t>((XLen - static_cast<size_t>(N)) / static_cast<size_t>(Hop) + 1)
				: 0;

			FFftPlan Plan = MakeFftPlan(N);
			std::vector<double> Win(static_cast<size_t>(N));
			for (int32_t i = 0; i < N; ++i)
			{
				Win[static_cast<size_t>(i)] = 0.5 - 0.5 * std::cos((2.0 * kPi * static_cast<double>(i)) / static_cast<double>(N));
			}

			const auto Bank = BuildMelBank(Nb, Sr, kNMel, 30.0, std::min(8000.0, Sr / 2.0));

			FSpectrumData Out;
			Out.N = N;
			Out.Hop = Hop;
			Out.Nf = Nf;
			Out.Fps = Sr / static_cast<double>(Hop);
			Out.Mel.assign(static_cast<size_t>(Nf) * kNMel, 0.0f);
			Out.Chroma.assign(static_cast<size_t>(Nf) * 12, 0.0f);
			Out.Rms.assign(static_cast<size_t>(Nf), 0.0f);

			// chroma weights: bins 55 Hz .. 2000 Hz (songmap.js:104-114)
			std::vector<int8_t> Pc(static_cast<size_t>(Nb), -1);
			std::vector<float> Pw(static_cast<size_t>(Nb), 0.0f);
			for (int32_t k = 1; k < Nb; ++k)
			{
				const double F = (static_cast<double>(k) * Sr) / static_cast<double>(N);
				if (F < 55.0 || F > 2000.0)
				{
					continue;
				}
				const double Midi = 12.0 * std::log2(F / 440.0) + 69.0;
				const int32_t MidiRounded = JsRoundToInt(Midi);
				Pc[static_cast<size_t>(k)] = static_cast<int8_t>(((MidiRounded % 12) + 12) % 12);
				const double Oct = std::log2(F / 330.0);
				Pw[static_cast<size_t>(k)] = static_cast<float>(std::exp(-0.5 * std::pow(Oct / 1.3, 2.0)));
			}

			std::vector<double> Mag(static_cast<size_t>(Nb), 0.0);
			for (int32_t t = 0; t < Nf; ++t)
			{
				const size_t Offset = static_cast<size_t>(t) * static_cast<size_t>(Hop);
				double EnergyAcc = 0.0;
				for (int32_t i = 0; i < N; ++i)
				{
					const double V = static_cast<double>(X[Offset + static_cast<size_t>(i)]);
					Plan.Re[static_cast<size_t>(i)] = V * Win[static_cast<size_t>(i)];
					Plan.Im[static_cast<size_t>(i)] = 0.0;
					EnergyAcc += V * V;
				}
				Out.Rms[static_cast<size_t>(t)] = static_cast<float>(std::sqrt(EnergyAcc / static_cast<double>(N)));
				RunFft(Plan);
				for (int32_t k = 0; k < Nb; ++k)
				{
					const double Re = Plan.Re[static_cast<size_t>(k)];
					const double Im = Plan.Im[static_cast<size_t>(k)];
					Mag[static_cast<size_t>(k)] = Re * Re + Im * Im;
				}
				for (int32_t m = 0; m < kNMel; ++m)
				{
					double Sum = 0.0;
					for (const FMelBinWeight& W : Bank[static_cast<size_t>(m)])
					{
						Sum += Mag[static_cast<size_t>(W.Bin)] * W.Weight;
					}
					Out.Mel[static_cast<size_t>(t) * kNMel + static_cast<size_t>(m)] =
						static_cast<float>(10.0 * std::log10(1e-10 + Sum));
				}
				for (int32_t k = 0; k < Nb; ++k)
				{
					const int8_t PitchClass = Pc[static_cast<size_t>(k)];
					if (PitchClass >= 0)
					{
						const size_t ChromaIdx = static_cast<size_t>(t) * 12 + static_cast<size_t>(PitchClass);
						Out.Chroma[ChromaIdx] = static_cast<float>(
							static_cast<double>(Out.Chroma[ChromaIdx])
							+ std::sqrt(Mag[static_cast<size_t>(k)]) * static_cast<double>(Pw[static_cast<size_t>(k)]));
					}
				}
			}

			// decibels floored 80 dB below loudest band (songmap.js:131-134)
			float Top = -std::numeric_limits<float>::infinity();
			for (float V : Out.Mel)
			{
				if (V > Top)
				{
					Top = V;
				}
			}
			const float FloorDb = Top - 80.0f;
			for (float& V : Out.Mel)
			{
				V = std::max(V, FloorDb);
			}
			return Out;
		}

		// -- onsets (songmap.js:140-175) --

		// songmap.js:161-175
		std::vector<float> Detrend(const std::vector<float>& X, int32_t W)
		{
			const int32_t N = static_cast<int32_t>(X.size());
			std::vector<float> Out(static_cast<size_t>(N), 0.0f);
			std::vector<double> Pre(static_cast<size_t>(N) + 1, 0.0);
			double S = 0.0;
			for (int32_t i = 0; i < N; ++i)
			{
				S += static_cast<double>(X[static_cast<size_t>(i)]);
				Pre[static_cast<size_t>(i + 1)] = S;
			}
			double Sq = 0.0;
			for (int32_t i = 0; i < N; ++i)
			{
				const int32_t a = std::max(0, i - W);
				const int32_t b = std::min(N, i + W + 1);
				const double Mean = (Pre[static_cast<size_t>(b)] - Pre[static_cast<size_t>(a)]) / static_cast<double>(b - a);
				const float V = static_cast<float>(std::max(0.0, static_cast<double>(X[static_cast<size_t>(i)]) - Mean));
				Out[static_cast<size_t>(i)] = V;
				Sq += static_cast<double>(V) * static_cast<double>(V);
			}
			double Sd = std::sqrt(Sq / static_cast<double>(std::max(1, N)));
			if (Sd == 0.0)
			{
				Sd = 1.0;
			}
			for (int32_t i = 0; i < N; ++i)
			{
				Out[static_cast<size_t>(i)] = static_cast<float>(static_cast<double>(Out[static_cast<size_t>(i)]) / Sd);
			}
			return Out;
		}

		struct FOnsetsData
		{
			std::vector<float> All;
			std::vector<float> Low;
			std::vector<float> Mid;
		};

		// songmap.js:142-158
		FOnsetsData ComputeOnsets(const FSpectrumData& S)
		{
			const int32_t Nf = S.Nf;
			std::vector<float> All(static_cast<size_t>(Nf), 0.0f);
			std::vector<float> Low(static_cast<size_t>(Nf), 0.0f);
			std::vector<float> Mid(static_cast<size_t>(Nf), 0.0f);
			constexpr int32_t kLowTop = 7;
			constexpr int32_t kMidLo = 14;
			constexpr int32_t kMidHi = 30;

			for (int32_t t = 1; t < Nf; ++t)
			{
				double a = 0.0, l = 0.0, m = 0.0;
				const size_t RowCur = static_cast<size_t>(t) * kNMel;
				const size_t RowPrev = static_cast<size_t>(t - 1) * kNMel;
				for (int32_t b = 0; b < kNMel; ++b)
				{
					const double d = static_cast<double>(S.Mel[RowCur + b]) - static_cast<double>(S.Mel[RowPrev + b]);
					if (d <= 0.0)
					{
						continue;
					}
					a += d;
					if (b < kLowTop)
					{
						l += d;
					}
					else if (b >= kMidLo && b < kMidHi)
					{
						m += d;
					}
				}
				All[static_cast<size_t>(t)] = static_cast<float>(a / static_cast<double>(kNMel));
				Low[static_cast<size_t>(t)] = static_cast<float>(l / static_cast<double>(kLowTop));
				Mid[static_cast<size_t>(t)] = static_cast<float>(m / static_cast<double>(kMidHi - kMidLo));
			}

			const int32_t Win = JsRoundToInt(S.Fps);
			return { Detrend(All, Win), Detrend(Low, Win), Detrend(Mid, Win) };
		}

		// -- tempo and beats (songmap.js:179-250) --

		// songmap.js:181-209
		double EstimateTempoPeriod(const std::vector<float>& Raw, double Fps)
		{
			const int32_t N = static_cast<int32_t>(Raw.size());
			std::vector<float> Env(static_cast<size_t>(N), 0.0f);
			for (int32_t i = 0; i < N; ++i)
			{
				const double Prev = (i - 1 >= 0) ? static_cast<double>(Raw[static_cast<size_t>(i - 1)]) : 0.0;
				const double Cur = static_cast<double>(Raw[static_cast<size_t>(i)]);
				const double Next = (i + 1 < N) ? static_cast<double>(Raw[static_cast<size_t>(i + 1)]) : 0.0;
				Env[static_cast<size_t>(i)] = static_cast<float>(0.25 * Prev + 0.5 * Cur + 0.25 * Next);
			}

			const int32_t MinLag = static_cast<int32_t>(std::floor((60.0 / 200.0) * Fps));
			const int32_t MaxLag = static_cast<int32_t>(std::ceil((60.0 / 55.0) * Fps));
			std::vector<double> Ac(static_cast<size_t>(4 * MaxLag + 2), 0.0);
			for (int32_t Lag = MinLag - 1; Lag <= 4 * MaxLag + 1 && Lag < N; ++Lag)
			{
				if (Lag < 0)
				{
					continue;
				}
				double s = 0.0;
				for (int32_t i = Lag; i < N; ++i)
				{
					s += static_cast<double>(Env[static_cast<size_t>(i)]) * static_cast<double>(Env[static_cast<size_t>(i - Lag)]);
				}
				Ac[static_cast<size_t>(Lag)] = s / static_cast<double>(N - Lag);
			}

			auto AcAt = [&Ac](int32_t Idx) -> double
			{
				if (Idx < 0 || static_cast<size_t>(Idx) >= Ac.size())
				{
					return 0.0;
				}
				return Ac[static_cast<size_t>(Idx)];
			};

			int32_t Best = MinLag;
			double BestV = -std::numeric_limits<double>::infinity();
			for (int32_t Lag = MinLag; Lag <= MaxLag; ++Lag)
			{
				const double Bpm = (60.0 * Fps) / static_cast<double>(Lag);
				const double LogRatio = std::log2(Bpm / 115.0) / 0.9;
				const double Prior = std::exp(-0.5 * LogRatio * LogRatio);
				const double V = (AcAt(Lag)
					+ 0.5 * AcAt(2 * Lag)
					+ 0.33 * AcAt(3 * Lag)
					+ 0.25 * AcAt(4 * Lag)
					+ 0.25 * AcAt(JsRoundToInt(static_cast<double>(Lag) / 2.0))) * Prior;
				if (V > BestV)
				{
					BestV = V;
					Best = Lag;
				}
			}

			if ((60.0 * Fps) / static_cast<double>(Best) > 165.0 && AcAt(2 * Best) > 0.6 * AcAt(Best))
			{
				Best *= 2;
			}

			const double a = AcAt(Best - 1);
			const double b = AcAt(Best);
			const double c = AcAt(Best + 1);
			const double d = a - 2.0 * b + c;
			return static_cast<double>(Best) + (d < 0.0 ? (0.5 * (a - c)) / d : 0.0);
		}

		// songmap.js:211-250
		std::vector<int32_t> TrackBeats(const std::vector<float>& Env, double Period)
		{
			const int32_t N = static_cast<int32_t>(Env.size());
			const double Sd = Period / 32.0;
			const int32_t R = static_cast<int32_t>(std::ceil(Sd * 3.0));
			const double Denom = std::max(0.5, Sd);
			std::vector<double> Local(static_cast<size_t>(N), 0.0);
			for (int32_t i = 0; i < N; ++i)
			{
				double s = 0.0;
				for (int32_t k = -R; k <= R; ++k)
				{
					const int32_t j = i + k;
					if (j >= 0 && j < N)
					{
						const double x = static_cast<double>(k) / Denom;
						s += static_cast<double>(Env[static_cast<size_t>(j)]) * std::exp(-0.5 * x * x);
					}
				}
				Local[static_cast<size_t>(i)] = s;
			}

			constexpr double kTight = 100.0;
			std::vector<double> Score(static_cast<size_t>(N), 0.0);
			std::vector<int32_t> Back(static_cast<size_t>(N), -1);
			const int32_t Lo = JsRoundToInt(Period / 2.0);
			const int32_t Hi = JsRoundToInt(Period * 2.0);

			for (int32_t i = 0; i < N; ++i)
			{
				double Best = 0.0;
				int32_t Arg = -1;
				for (int32_t p = i - Hi; p <= i - Lo; ++p)
				{
					if (p < 0)
					{
						continue;
					}
					const double Ratio = std::log(static_cast<double>(i - p) / Period);
					const double V = Score[static_cast<size_t>(p)] - kTight * Ratio * Ratio;
					if (Arg < 0 || V > Best)
					{
						Best = V;
						Arg = p;
					}
				}
				Score[static_cast<size_t>(i)] = Local[static_cast<size_t>(i)] + (Arg >= 0 ? std::max(0.0, Best) : 0.0);
				Back[static_cast<size_t>(i)] = (Arg >= 0 && Best > 0.0) ? Arg : -1;
			}

			double Med = 0.0;
			if (!Score.empty())
			{
				std::vector<double> Sorted = Score;
				std::stable_sort(Sorted.begin(), Sorted.end());
				Med = Sorted[Sorted.size() >> 1];
			}

			int32_t End = N - 1;
			for (int32_t i = N - 2; i > 0; --i)
			{
				if (Score[static_cast<size_t>(i)] >= Score[static_cast<size_t>(i - 1)]
					&& Score[static_cast<size_t>(i)] >= Score[static_cast<size_t>(i + 1)]
					&& Score[static_cast<size_t>(i)] > 0.5 * Med)
				{
					End = i;
					break;
				}
			}

			std::vector<int32_t> Beats;
			for (int32_t i = End; i >= 0; i = Back[static_cast<size_t>(i)])
			{
				Beats.push_back(i);
				if (Back[static_cast<size_t>(i)] < 0)
				{
					break;
				}
			}
			std::reverse(Beats.begin(), Beats.end());

			double EnergySum = 0.0;
			for (int32_t b : Beats)
			{
				const double V = Local[static_cast<size_t>(b)];
				EnergySum += V * V;
			}
			const double Th = 0.5 * std::sqrt(EnergySum / static_cast<double>(std::max<size_t>(1, Beats.size())));
			size_t a = 0;
			size_t zIdx = Beats.size();
			while (a < zIdx && Local[static_cast<size_t>(Beats[a])] < Th)
			{
				++a;
			}
			while (zIdx > a && Local[static_cast<size_t>(Beats[zIdx - 1])] < Th)
			{
				--zIdx;
			}
			return std::vector<int32_t>(Beats.begin() + static_cast<ptrdiff_t>(a), Beats.begin() + static_cast<ptrdiff_t>(zIdx));
		}

		// -- bars (songmap.js:254-315) --

		// songmap.js:254-258
		double CosSim(const float* A, int32_t Ao, const float* B, int32_t Bo, int32_t Len)
		{
			double d = 0.0, Na = 0.0, Nb = 0.0;
			for (int32_t i = 0; i < Len; ++i)
			{
				const double x = static_cast<double>(A[Ao + i]);
				const double y = static_cast<double>(B[Bo + i]);
				d += x * y;
				Na += x * x;
				Nb += y * y;
			}
			return (Na > 0.0 && Nb > 0.0) ? d / std::sqrt(Na * Nb) : 0.0;
		}

		// songmap.js:261-271
		std::vector<float> SyncToBeats(const std::vector<float>& Arr, int32_t W, const std::vector<int32_t>& Beats, int32_t Nf)
		{
			const int32_t Nbt = static_cast<int32_t>(Beats.size());
			std::vector<float> Out(static_cast<size_t>(Nbt) * static_cast<size_t>(W), 0.0f);
			for (int32_t i = 0; i < Nbt; ++i)
			{
				const int32_t a = Beats[static_cast<size_t>(i)];
				const int32_t Prev = (i - 1 >= 0) ? Beats[static_cast<size_t>(i - 1)] : (a - 20);
				const int32_t b = (i + 1 < Nbt) ? Beats[static_cast<size_t>(i + 1)] : std::min(Nf, a + (a - Prev));
				const int32_t m = std::max(1, b - a);
				for (int32_t t = a; t < a + m && t < Nf; ++t)
				{
					for (int32_t k = 0; k < W; ++k)
					{
						Out[static_cast<size_t>(i * W + k)] = static_cast<float>(
							static_cast<double>(Out[static_cast<size_t>(i * W + k)])
							+ static_cast<double>(Arr[static_cast<size_t>(t * W + k)]));
					}
				}
				for (int32_t k = 0; k < W; ++k)
				{
					Out[static_cast<size_t>(i * W + k)] = static_cast<float>(
						static_cast<double>(Out[static_cast<size_t>(i * W + k)]) / static_cast<double>(m));
				}
			}
			return Out;
		}

		// songmap.js:273-278
		std::vector<double> ZScore(const std::vector<double>& Xs)
		{
			const size_t N = Xs.size();
			double Sum = 0.0;
			for (double V : Xs)
			{
				Sum += V;
			}
			const double Mu = Sum / static_cast<double>(std::max<size_t>(1, N));
			double Var = 0.0;
			for (double V : Xs)
			{
				const double Diff = V - Mu;
				Var += Diff * Diff;
			}
			double Sd = std::sqrt(Var / static_cast<double>(std::max<size_t>(1, N)));
			if (Sd == 0.0)
			{
				Sd = 1.0;
			}
			std::vector<double> Out(N);
			for (size_t i = 0; i < N; ++i)
			{
				Out[i] = (Xs[i] - Mu) / Sd;
			}
			return Out;
		}

		// songmap.js:315
		std::vector<float> Sum2Chroma(const std::vector<float>& C, int32_t i)
		{
			std::vector<float> O(12);
			for (int32_t k = 0; k < 12; ++k)
			{
				O[static_cast<size_t>(k)] = static_cast<float>(
					static_cast<double>(C[static_cast<size_t>(i * 12 + k)])
					+ static_cast<double>(C[static_cast<size_t>((i + 1) * 12 + k)]));
			}
			return O;
		}

		// songmap.js:283-314
		std::vector<uint8_t> TrackDownbeats(
			const std::vector<int32_t>& Beats,
			const std::vector<float>& ChromaB,
			const FOnsetsData& On,
			double /*Fps*/)
		{
			const int32_t N = static_cast<int32_t>(Beats.size());
			if (N < 8)
			{
				std::vector<uint8_t> Out(static_cast<size_t>(N), 0);
				for (int32_t i = 0; i < N; ++i)
				{
					Out[static_cast<size_t>(i)] = (i % 4 == 0) ? 1 : 0;
				}
				return Out;
			}

			auto Near = [](const std::vector<float>& Env, int32_t f) -> double
			{
				double M = 0.0;
				for (int32_t k = -2; k <= 2; ++k)
				{
					const int32_t Idx = f + k;
					if (Idx >= 0 && static_cast<size_t>(Idx) < Env.size())
					{
						M = std::max(M, static_cast<double>(Env[static_cast<size_t>(Idx)]));
					}
				}
				return M;
			};

			std::vector<double> RawKick(static_cast<size_t>(N));
			std::vector<double> RawSnare(static_cast<size_t>(N));
			std::vector<double> RawChg(static_cast<size_t>(N));
			std::vector<double> RawChg2(static_cast<size_t>(N));

			for (int32_t i = 0; i < N; ++i)
			{
				RawKick[static_cast<size_t>(i)] = Near(On.Low, Beats[static_cast<size_t>(i)]);
				RawSnare[static_cast<size_t>(i)] = Near(On.Mid, Beats[static_cast<size_t>(i)]);
				RawChg[static_cast<size_t>(i)] = (i == 0)
					? 0.0
					: (1.0 - CosSim(ChromaB.data(), (i - 1) * 12, ChromaB.data(), i * 12, 12));
				if (i < 2 || i + 2 > N)
				{
					RawChg2[static_cast<size_t>(i)] = 0.0;
				}
				else
				{
					const std::vector<float> A = Sum2Chroma(ChromaB, i - 2);
					const std::vector<float> B = Sum2Chroma(ChromaB, i);
					RawChg2[static_cast<size_t>(i)] = 1.0 - CosSim(A.data(), 0, B.data(), 0, 12);
				}
			}

			const std::vector<double> Kick = ZScore(RawKick);
			const std::vector<double> Snare = ZScore(RawSnare);
			const std::vector<double> Chg = ZScore(RawChg);
			const std::vector<double> Chg2 = ZScore(RawChg2);

			std::vector<double> One(static_cast<size_t>(N));
			std::vector<double> Back(static_cast<size_t>(N));
			for (int32_t i = 0; i < N; ++i)
			{
				One[static_cast<size_t>(i)] = 0.6 * Kick[static_cast<size_t>(i)]
					+ 0.9 * Chg[static_cast<size_t>(i)]
					+ 0.6 * Chg2[static_cast<size_t>(i)]
					- 0.25 * Snare[static_cast<size_t>(i)];
				Back[static_cast<size_t>(i)] = 0.5 * Snare[static_cast<size_t>(i)]
					- 0.2 * Kick[static_cast<size_t>(i)];
			}

			constexpr int32_t kS = 4;
			double Score[kS] = { One[0], Back[0], 0.0, Back[0] };
			std::vector<int32_t> From(static_cast<size_t>(N - 1) * kS, 0);

			for (int32_t i = 1; i < N; ++i)
			{
				double Nxt[kS] = {
					-std::numeric_limits<double>::infinity(),
					-std::numeric_limits<double>::infinity(),
					-std::numeric_limits<double>::infinity(),
					-std::numeric_limits<double>::infinity()
				};
				int32_t Arg[kS] = { 0, 0, 0, 0 };

				for (int32_t s = 0; s < kS; ++s)
				{
					const int32_t t = (s + 1) % kS;
					if (Score[s] > Nxt[t])
					{
						Nxt[t] = Score[s];
						Arg[t] = s;
					}
					if (s == 1 || s == 2)
					{
						const double V = Score[s] - 6.0;
						if (V > Nxt[0])
						{
							Nxt[0] = V;
							Arg[0] = s;
						}
					}
				}
				for (int32_t s = 0; s < kS; ++s)
				{
					Nxt[s] += (s == 0) ? One[static_cast<size_t>(i)] : ((s % 2 != 0) ? Back[static_cast<size_t>(i)] : 0.0);
					From[static_cast<size_t>(i - 1) * kS + static_cast<size_t>(s)] = Arg[s];
					Score[s] = Nxt[s];
				}
			}

			int32_t BestS = 0;
			double BestScore = Score[0];
			for (int32_t s = 1; s < kS; ++s)
			{
				if (Score[s] > BestScore)
				{
					BestScore = Score[s];
					BestS = s;
				}
			}

			std::vector<int32_t> Pos(static_cast<size_t>(N), 0);
			int32_t curS = BestS;
			for (int32_t i = N - 1; i >= 0; --i)
			{
				Pos[static_cast<size_t>(i)] = curS;
				if (i > 0)
				{
					curS = From[static_cast<size_t>(i - 1) * kS + static_cast<size_t>(curS)];
				}
			}

			std::vector<uint8_t> IsOne(static_cast<size_t>(N), 0);
			for (int32_t i = 0; i < N; ++i)
			{
				IsOne[static_cast<size_t>(i)] = (Pos[static_cast<size_t>(i)] == 0) ? 1 : 0;
			}
			return IsOne;
		}

		// -- the bar-by-bar picture (songmap.js:319-400) --

		// songmap.js:319-329
		std::vector<float> ComputeMfcc(const std::vector<float>& Mel, int32_t Nf)
		{
			std::vector<float> Out(static_cast<size_t>(Nf) * kNMfcc, 0.0f);
			for (int32_t t = 0; t < Nf; ++t)
			{
				for (int32_t c = 1; c <= kNMfcc; ++c)
				{
					double s = 0.0;
					for (int32_t b = 0; b < kNMel; ++b)
					{
						s += static_cast<double>(Mel[static_cast<size_t>(t * kNMel + b)])
							* std::cos((kPi * static_cast<double>(c) * (static_cast<double>(b) + 0.5)) / static_cast<double>(kNMel));
					}
					Out[static_cast<size_t>(t * kNMfcc + c - 1)] = static_cast<float>(s / static_cast<double>(kNMel));
				}
			}
			return Out;
		}

		struct FBarFeaturesData
		{
			std::vector<int32_t> Bars;
			int32_t Nb = 0;
			std::vector<float> Harm; // Nb * 48
			std::vector<float> Tim;  // Nb * kNMfcc
			std::vector<double> Loud;
			std::vector<double> Low;
			std::vector<double> High;
			std::vector<double> Busy;
		};

		// songmap.js:333-362
		FBarFeaturesData ComputeBarFeatures(
			const FSpectrumData& S,
			const FOnsetsData& On,
			const std::vector<int32_t>& Beats,
			const std::vector<uint8_t>& IsOne,
			const std::vector<float>& ChromaB)
		{
			FBarFeaturesData F;
			const int32_t NBeats = static_cast<int32_t>(Beats.size());
			for (int32_t i = 0; i < NBeats; ++i)
			{
				if (IsOne[static_cast<size_t>(i)] != 0)
				{
					F.Bars.push_back(i);
				}
			}
			const int32_t Nb = static_cast<int32_t>(F.Bars.size());
			F.Nb = Nb;
			const std::vector<float> Mf = ComputeMfcc(S.Mel, S.Nf);
			F.Harm.assign(static_cast<size_t>(Nb) * 48, 0.0f);
			F.Tim.assign(static_cast<size_t>(Nb) * kNMfcc, 0.0f);
			F.Loud.reserve(static_cast<size_t>(Nb));
			F.Low.reserve(static_cast<size_t>(Nb));
			F.High.reserve(static_cast<size_t>(Nb));
			F.Busy.reserve(static_cast<size_t>(Nb));

			for (int32_t j = 0; j < Nb; ++j)
			{
				const int32_t b0 = F.Bars[static_cast<size_t>(j)];
				const int32_t b1 = (j + 1 < Nb) ? F.Bars[static_cast<size_t>(j + 1)] : std::min(NBeats, b0 + 4);
				for (int32_t k = 0; k < 4; ++k)
				{
					const int32_t Bi = std::min(b1 - 1, b0 + k);
					double Norm = 0.0;
					for (int32_t c = 0; c < 12; ++c)
					{
						const double V = static_cast<double>(ChromaB[static_cast<size_t>(Bi * 12 + c)]);
						Norm += V * V;
					}
					Norm = std::sqrt(Norm);
					if (Norm == 0.0)
					{
						Norm = 1.0;
					}
					for (int32_t c = 0; c < 12; ++c)
					{
						F.Harm[static_cast<size_t>(j * 48 + k * 12 + c)] =
							static_cast<float>(static_cast<double>(ChromaB[static_cast<size_t>(Bi * 12 + c)]) / Norm);
					}
				}

				const int32_t f0 = Beats[static_cast<size_t>(b0)];
				int32_t f1 = 0;
				if (b1 < NBeats)
				{
					f1 = Beats[static_cast<size_t>(b1)];
				}
				else
				{
					int32_t BeatStep = 20;
					if (b0 + 1 < NBeats)
					{
						const int32_t Diff = Beats[static_cast<size_t>(b0 + 1)] - Beats[static_cast<size_t>(b0)];
						BeatStep = (Diff != 0) ? Diff : 20;
					}
					f1 = std::min(S.Nf, f0 + 4 * BeatStep);
				}

				const int32_t m = std::max(1, f1 - f0);
				double e = 0.0, l = 0.0, h = 0.0, o = 0.0;
				for (int32_t t = f0; t < f0 + m && t < S.Nf; ++t)
				{
					for (int32_t c = 0; c < kNMfcc; ++c)
					{
						const size_t TimIdx = static_cast<size_t>(j * kNMfcc + c);
						F.Tim[TimIdx] = static_cast<float>(
							static_cast<double>(F.Tim[TimIdx])
							+ static_cast<double>(Mf[static_cast<size_t>(t * kNMfcc + c)]) / static_cast<double>(m));
					}
					const double RmsVal = static_cast<double>(S.Rms[static_cast<size_t>(t)]);
					e += RmsVal * RmsVal;
					double LoSum = 0.0;
					for (int32_t b = 0; b < 7; ++b)
					{
						LoSum += static_cast<double>(S.Mel[static_cast<size_t>(t * kNMel + b)]);
					}
					l += LoSum / 7.0;
					double HiSum = 0.0;
					for (int32_t b = 38; b < kNMel; ++b)
					{
						HiSum += static_cast<double>(S.Mel[static_cast<size_t>(t * kNMel + b)]);
					}
					h += HiSum / static_cast<double>(kNMel - 38);
					o += static_cast<double>(On.All[static_cast<size_t>(t)]);
				}
				F.Loud.push_back(10.0 * std::log10(1e-9 + e / static_cast<double>(m)));
				F.Low.push_back(l / static_cast<double>(m));
				F.High.push_back(h / static_cast<double>(m));
				F.Busy.push_back(o / static_cast<double>(m));
			}
			return F;
		}

		// songmap.js:367-400
		constexpr double kPKey = 0.97;

		struct FSimilarityData
		{
			std::vector<float> H;
			std::vector<float> T;
			int32_t Nb = 0;
		};

		FSimilarityData ComputeSimilarity(const FBarFeaturesData& F)
		{
			const int32_t Nb = F.Nb;
			FSimilarityData M;
			M.Nb = Nb;
			M.H.assign(static_cast<size_t>(Nb) * static_cast<size_t>(Nb), 0.0f);
			M.T.assign(static_cast<size_t>(Nb) * static_cast<size_t>(Nb), 0.0f);

			std::vector<float> Rot(48, 0.0f);
			for (int32_t i = 0; i < Nb; ++i)
			{
				for (int32_t j = i; j < Nb; ++j)
				{
					double Best = 0.0;
					for (int32_t r = 0; r < 12; ++r)
					{
						for (int32_t k = 0; k < 4; ++k)
						{
							for (int32_t c = 0; c < 12; ++c)
							{
								Rot[static_cast<size_t>(k * 12 + c)] =
									F.Harm[static_cast<size_t>(i * 48 + k * 12 + ((c + r) % 12))];
							}
						}
						const double V = CosSim(Rot.data(), 0, F.Harm.data(), j * 48, 48) * (r == 0 ? 1.0 : kPKey);
						if (V > Best)
						{
							Best = V;
						}
					}
					M.H[static_cast<size_t>(i * Nb + j)] = static_cast<float>(Best);
					M.H[static_cast<size_t>(j * Nb + i)] = static_cast<float>(Best);
				}
			}

			const std::vector<double> LoudZ = ZScore(F.Loud);
			const std::vector<double> BusyZ = ZScore(F.Busy);
			std::vector<std::vector<double>> Tz(kNMfcc);
			for (int32_t c = 0; c < kNMfcc; ++c)
			{
				std::vector<double> Col(static_cast<size_t>(Nb));
				for (int32_t j = 0; j < Nb; ++j)
				{
					Col[static_cast<size_t>(j)] = static_cast<double>(F.Tim[static_cast<size_t>(j * kNMfcc + c)]);
				}
				Tz[static_cast<size_t>(c)] = ZScore(Col);
			}

			constexpr int32_t kVecDim = kNMfcc + 2;
			std::vector<double> V(static_cast<size_t>(Nb) * kVecDim);
			for (int32_t j = 0; j < Nb; ++j)
			{
				for (int32_t c = 0; c < kNMfcc; ++c)
				{
					V[static_cast<size_t>(j * kVecDim + c)] = Tz[static_cast<size_t>(c)][static_cast<size_t>(j)];
				}
				V[static_cast<size_t>(j * kVecDim + kNMfcc)] = LoudZ[static_cast<size_t>(j)] * 1.5;
				V[static_cast<size_t>(j * kVecDim + kNMfcc + 1)] = BusyZ[static_cast<size_t>(j)];
			}

			std::vector<double> D2;
			D2.reserve(static_cast<size_t>(Nb * (Nb - 1) / 2));
			for (int32_t i = 0; i < Nb; ++i)
			{
				for (int32_t j = i + 1; j < Nb; ++j)
				{
					double s = 0.0;
					for (int32_t k = 0; k < kVecDim; ++k)
					{
						const double Diff = V[static_cast<size_t>(i * kVecDim + k)] - V[static_cast<size_t>(j * kVecDim + k)];
						s += Diff * Diff;
					}
					M.T[static_cast<size_t>(i * Nb + j)] = static_cast<float>(s);
					D2.push_back(s);
				}
			}
			std::stable_sort(D2.begin(), D2.end());
			double Sig = (!D2.empty()) ? D2[D2.size() >> 1] : 1.0;
			if (Sig == 0.0)
			{
				Sig = 1.0;
			}
			for (int32_t i = 0; i < Nb; ++i)
			{
				M.T[static_cast<size_t>(i * Nb + i)] = 1.0f;
				for (int32_t j = i + 1; j < Nb; ++j)
				{
					const float SimVal = static_cast<float>(
						std::exp(-static_cast<double>(M.T[static_cast<size_t>(i * Nb + j)]) / Sig));
					M.T[static_cast<size_t>(i * Nb + j)] = SimVal;
					M.T[static_cast<size_t>(j * Nb + i)] = SimVal;
				}
			}

			std::vector<double> Hs;
			Hs.reserve(static_cast<size_t>(Nb * (Nb - 1) / 2));
			for (int32_t i = 0; i < Nb; ++i)
			{
				for (int32_t j = i + 1; j < Nb; ++j)
				{
					Hs.push_back(static_cast<double>(M.H[static_cast<size_t>(i * Nb + j)]));
				}
			}
			std::stable_sort(Hs.begin(), Hs.end());
			const double Med = (!Hs.empty()) ? Hs[Hs.size() >> 1] : 0.5;
			const double Top = (!Hs.empty())
				? Hs[static_cast<size_t>(std::floor(static_cast<double>(Hs.size()) * 0.97))]
				: 1.0;
			const double Denom = std::max(0.02, Top - Med);
			for (float& Hv : M.H)
			{
				Hv = static_cast<float>(Clamp((static_cast<double>(Hv) - Med) / Denom, -1.0, 1.0));
			}
			return M;
		}

		// -- boundaries (songmap.js:406-506) --

		// songmap.js:406-422
		std::vector<float> Checker(const std::vector<float>& Mat, int32_t Nb, int32_t W)
		{
			std::vector<float> Out(static_cast<size_t>(Nb + 1), 0.0f);
			const double Wd = static_cast<double>(W);
			for (int32_t b = 1; b < Nb; ++b)
			{
				double s = 0.0, n = 0.0;
				for (int32_t i = -W; i < W; ++i)
				{
					for (int32_t j = -W; j < W; ++j)
					{
						const int32_t x = b + i;
						const int32_t y = b + j;
						if (x < 0 || y < 0 || x >= Nb || y >= Nb)
						{
							continue;
						}
						const double xi = (static_cast<double>(i) + 0.5) / Wd;
						const double yj = (static_cast<double>(j) + 0.5) / Wd;
						const double g = std::exp(-0.5 * (xi * xi + yj * yj) * 2.0);
						const double Sign = ((i < 0) == (j < 0)) ? 1.0 : -1.0;
						s += Sign * g * static_cast<double>(Mat[static_cast<size_t>(x * Nb + y)]);
						n += g;
					}
				}
				Out[static_cast<size_t>(b)] = (n != 0.0) ? static_cast<float>(s / n) : 0.0f;
			}
			return Out;
		}

		// songmap.js:427-463
		std::vector<float> RepeatEdges(const std::vector<float>& H, int32_t Nb)
		{
			std::vector<float> Out(static_cast<size_t>(Nb + 1), 0.0f);
			if (Nb < 6)
			{
				return Out;
			}

			const int32_t k = std::max<int32_t>(3, JsRoundToInt(static_cast<double>(Nb) * 0.08));
			std::vector<std::vector<uint8_t>> Nn(static_cast<size_t>(Nb), std::vector<uint8_t>(static_cast<size_t>(Nb), 0));
			for (int32_t i = 0; i < Nb; ++i)
			{
				struct FCand { double Val; int32_t Idx; };
				std::vector<FCand> Row;
				Row.reserve(static_cast<size_t>(Nb));
				for (int32_t j = 0; j < Nb; ++j)
				{
					if (std::abs(i - j) > 1)
					{
						Row.push_back({ static_cast<double>(H[static_cast<size_t>(i * Nb + j)]), j });
					}
				}
				std::stable_sort(Row.begin(), Row.end(), [](const FCand& a, const FCand& b)
				{
					return a.Val > b.Val;
				});
				const int32_t Limit = std::min(k, static_cast<int32_t>(Row.size()));
				for (int32_t idx = 0; idx < Limit; ++idx)
				{
					if (Row[static_cast<size_t>(idx)].Val > 0.0)
					{
						Nn[static_cast<size_t>(i)][static_cast<size_t>(Row[static_cast<size_t>(idx)].Idx)] = 1;
					}
				}
			}

			std::vector<float> R(static_cast<size_t>(Nb) * static_cast<size_t>(Nb), 0.0f);
			for (int32_t i = 0; i < Nb; ++i)
			{
				for (int32_t j = 0; j < Nb; ++j)
				{
					if (Nn[static_cast<size_t>(i)][static_cast<size_t>(j)] != 0
						&& Nn[static_cast<size_t>(j)][static_cast<size_t>(i)] != 0)
					{
						R[static_cast<size_t>(i * Nb + j)] = 1.0f;
					}
				}
			}

			std::vector<float> L(static_cast<size_t>(Nb) * static_cast<size_t>(Nb), 0.0f);
			for (int32_t i = 0; i < Nb; ++i)
			{
				for (int32_t l = 0; l < Nb; ++l)
				{
					double s = 0.0, w = 0.0;
					for (int32_t di = -1; di <= 1; ++di)
					{
						for (int32_t dl = -1; dl <= 1; ++dl)
						{
							const int32_t ii = i + di;
							const int32_t ll = (l + dl + Nb) % Nb;
							if (ii < 0 || ii >= Nb)
							{
								continue;
							}
							const double g = (di != 0 ? 0.6 : 1.0) * (dl != 0 ? 0.5 : 1.0);
							s += g * static_cast<double>(R[static_cast<size_t>(ii * Nb + ((ii + ll) % Nb))]);
							w += g;
						}
					}
					L[static_cast<size_t>(i * Nb + l)] = static_cast<float>(s / w);
				}
			}

			for (int32_t b = 1; b < Nb; ++b)
			{
				double d = 0.0;
				for (int32_t l = 0; l < Nb; ++l)
				{
					const double After = (static_cast<double>(L[static_cast<size_t>(b * Nb + l)])
						+ static_cast<double>((b + 1 < Nb) ? L[static_cast<size_t>((b + 1) * Nb + l)] : L[static_cast<size_t>(b * Nb + l)])) / 2.0;
					const double Before = (static_cast<double>(L[static_cast<size_t>((b - 1) * Nb + l)])
						+ static_cast<double>((b - 2 >= 0) ? L[static_cast<size_t>((b - 2) * Nb + l)] : L[static_cast<size_t>((b - 1) * Nb + l)])) / 2.0;
					const double Diff = After - Before;
					d += Diff * Diff;
				}
				Out[static_cast<size_t>(b)] = static_cast<float>(std::sqrt(d));
			}
			return Out;
		}

		struct FBoundariesResult
		{
			std::vector<int32_t> Cuts;
			std::vector<double> Energy;
			std::vector<float> Nov;
		};

		// songmap.js:465-506
		FBoundariesResult ComputeBoundaries(const FBarFeaturesData& F, const FSimilarityData& M, int32_t Nb, const FAnalyzeOptions& P)
		{
			const std::vector<double> LoudZ = ZScore(F.Loud);
			const std::vector<double> LowZ = ZScore(F.Low);
			const std::vector<double> HighZ = ZScore(F.High);
			const std::vector<double> BusyZ = ZScore(F.Busy);

			std::vector<double> Energy(static_cast<size_t>(Nb));
			for (int32_t j = 0; j < Nb; ++j)
			{
				const size_t idx = static_cast<size_t>(j);
				Energy[idx] = 0.45 * LoudZ[idx] + 0.2 * LowZ[idx] + 0.15 * HighZ[idx] + 0.2 * BusyZ[idx];
			}

			const std::vector<float> cT = Checker(M.T, Nb, 4);
			const std::vector<float> cT2 = Checker(M.T, Nb, 2);
			const std::vector<float> cH = Checker(M.H, Nb, 4);
			const std::vector<float> Rep = RepeatEdges(M.H, Nb);
			std::vector<float> Jump(static_cast<size_t>(Nb + 1), 0.0f);

			auto MeanRange = [&Energy, Nb](int32_t a, int32_t c) -> double
			{
				double s = 0.0;
				int32_t n = 0;
				for (int32_t j = a; j < c; ++j)
				{
					if (j >= 0 && j < Nb)
					{
						s += Energy[static_cast<size_t>(j)];
						++n;
					}
				}
				return n > 0 ? s / static_cast<double>(n) : 0.0;
			};

			for (int32_t b = 1; b < Nb; ++b)
			{
				Jump[static_cast<size_t>(b)] = static_cast<float>(std::abs(MeanRange(b, b + 2) - MeanRange(b - 2, b)));
			}

			auto NormVec = [Nb](const std::vector<float>& A) -> std::vector<double>
			{
				std::vector<double> Slice;
				if (Nb > 1)
				{
					Slice.reserve(static_cast<size_t>(Nb - 1));
					for (int32_t i = 1; i < Nb; ++i)
					{
						Slice.push_back(static_cast<double>(A[static_cast<size_t>(i)]));
					}
				}
				std::stable_sort(Slice.begin(), Slice.end());
				double Hi = (!Slice.empty())
					? Slice[static_cast<size_t>(std::floor(static_cast<double>(Slice.size()) * 0.95))]
					: 1.0;
				if (Hi == 0.0)
				{
					Hi = 1.0;
				}
				std::vector<double> Out(A.size());
				for (size_t i = 0; i < A.size(); ++i)
				{
					Out[i] = std::max(0.0, static_cast<double>(A[i])) / Hi;
				}
				return Out;
			};

			const std::vector<double> nT = NormVec(cT);
			const std::vector<double> nT2 = NormVec(cT2);
			const std::vector<double> nH = NormVec(cH);
			const std::vector<double> nR = NormVec(Rep);
			const std::vector<double> nJ = NormVec(Jump);

			std::vector<float> Nov(static_cast<size_t>(Nb + 1), 0.0f);
			for (int32_t b = 1; b < Nb; ++b)
			{
				const size_t idx = static_cast<size_t>(b);
				Nov[idx] = static_cast<float>(0.3 * nT[idx] + 0.1 * nT2[idx] + 0.15 * nH[idx] + 0.3 * nR[idx] + 0.15 * nJ[idx]);
			}

			int32_t Off = 0;
			double OffV = -1.0;
			for (int32_t o = 0; o < 4; ++o)
			{
				double s = 0.0;
				for (int32_t b = o; b < Nb; b += 4)
				{
					s += static_cast<double>(Nov[static_cast<size_t>(b)]);
				}
				if (s > OffV)
				{
					OffV = s;
					Off = o;
				}
			}

			auto LenPrior = [&P](int32_t L) -> double
			{
				double Base = -0.3;
				if (L == 8) Base = 0.35;
				else if (L == 16) Base = 0.3;
				else if (L == 4) Base = 0.1;
				else if (L == 12) Base = 0.1;
				else if (L == 6) Base = -0.15;
				else if (L == 2) Base = -0.35;
				else if (L > 16) Base = -0.2 - 0.04 * static_cast<double>(L - 16);
				return P.Len * Base;
			};

			auto GridBonus = [Off](int32_t b) -> double
			{
				const int32_t Mod4 = (((b - Off) % 4) + 4) % 4;
				if (Mod4 == 0)
				{
					return 0.12;
				}
				return ((b - Off) % 2 == 0) ? -0.02 : -0.12;
			};

			const double Cost = P.Cost;
			std::vector<double> Best(static_cast<size_t>(Nb + 1), -std::numeric_limits<double>::infinity());
			std::vector<int32_t> From(static_cast<size_t>(Nb + 1), -1);
			Best[0] = 0.0;

			for (int32_t b = 1; b <= Nb; ++b)
			{
				const int32_t MaxL = std::min(b, 32);
				for (int32_t L = 1; L <= MaxL; ++L)
				{
					const int32_t a = b - L;
					if (Best[static_cast<size_t>(a)] == -std::numeric_limits<double>::infinity())
					{
						continue;
					}
					const bool Edge = (a == 0 || b == Nb);
					const double Lp = LenPrior(L);
					const double Pr = Edge ? std::max(-0.1, Lp) : Lp;
					const double Gain = (b == Nb) ? 0.0 : (static_cast<double>(Nov[static_cast<size_t>(b)]) - Cost + GridBonus(b));
					const double V = Best[static_cast<size_t>(a)] + Pr + Gain;
					if (V > Best[static_cast<size_t>(b)])
					{
						Best[static_cast<size_t>(b)] = V;
						From[static_cast<size_t>(b)] = a;
					}
				}
			}

			std::vector<int32_t> Cuts;
			for (int32_t b = Nb; b > 0; b = From[static_cast<size_t>(b)])
			{
				Cuts.push_back(b);
			}
			Cuts.push_back(0);
			std::reverse(Cuts.begin(), Cuts.end());

			return { std::move(Cuts), std::move(Energy), std::move(Nov) };
		}

		// -- names (songmap.js:512-753) --

		using FSeg = std::pair<int32_t, int32_t>;

		// songmap.js:512-525
		double SegSim(const FSimilarityData& M, int32_t Nb, const FSeg& A, const FSeg& B)
		{
			const int32_t la = A.second - A.first;
			const int32_t lb = B.second - B.first;
			const FSeg& S = (la <= lb) ? A : B;
			const FSeg& L = (la <= lb) ? B : A;
			const int32_t ls = S.second - S.first;
			const int32_t ll = L.second - L.first;
			double Best = -1.0;
			for (int32_t o = 0; o <= ll - ls; ++o)
			{
				double h = 0.0, t = 0.0;
				for (int32_t d = 0; d < ls; ++d)
				{
					const int32_t i = S.first + d;
					const int32_t j = L.first + o + d;
					h += static_cast<double>(M.H[static_cast<size_t>(i * Nb + j)]);
					t += static_cast<double>(M.T[static_cast<size_t>(i * Nb + j)]);
				}
				const double V = (0.7 * h + 0.3 * t) / static_cast<double>(ls);
				if (V > Best)
				{
					Best = V;
				}
			}
			return Best - 0.15 * std::abs(std::log2(static_cast<double>(ll) / static_cast<double>(ls)));
		}

		// songmap.js:527-547
		std::vector<int32_t> ClusterSegments(const FSimilarityData& M, int32_t Nb, const std::vector<FSeg>& Segs, double Th)
		{
			const int32_t N = static_cast<int32_t>(Segs.size());
			std::vector<double> Sim(static_cast<size_t>(N) * static_cast<size_t>(N), 0.0);
			for (int32_t i = 0; i < N; ++i)
			{
				for (int32_t j = i + 1; j < N; ++j)
				{
					const double V = SegSim(M, Nb, Segs[static_cast<size_t>(i)], Segs[static_cast<size_t>(j)]);
					Sim[static_cast<size_t>(i * N + j)] = V;
					Sim[static_cast<size_t>(j * N + i)] = V;
				}
			}

			std::vector<std::vector<int32_t>> Groups(static_cast<size_t>(N));
			for (int32_t i = 0; i < N; ++i)
			{
				Groups[static_cast<size_t>(i)] = { i };
			}

			for (;;)
			{
				int32_t Bi = -1, Bj = -1;
				double Bv = Th;
				const int32_t GCount = static_cast<int32_t>(Groups.size());
				for (int32_t i = 0; i < GCount; ++i)
				{
					for (int32_t j = i + 1; j < GCount; ++j)
					{
						double s = 0.0;
						for (int32_t a : Groups[static_cast<size_t>(i)])
						{
							for (int32_t b : Groups[static_cast<size_t>(j)])
							{
								s += Sim[static_cast<size_t>(a * N + b)];
							}
						}
						s /= static_cast<double>(Groups[static_cast<size_t>(i)].size() * Groups[static_cast<size_t>(j)].size());
						if (s > Bv)
						{
							Bv = s;
							Bi = i;
							Bj = j;
						}
					}
				}
				if (Bi < 0)
				{
					break;
				}
				Groups[static_cast<size_t>(Bi)].insert(
					Groups[static_cast<size_t>(Bi)].end(),
					Groups[static_cast<size_t>(Bj)].begin(),
					Groups[static_cast<size_t>(Bj)].end());
				Groups.erase(Groups.begin() + static_cast<ptrdiff_t>(Bj));
			}

			std::stable_sort(Groups.begin(), Groups.end(), [](const std::vector<int32_t>& A, const std::vector<int32_t>& B)
			{
				return *std::min_element(A.begin(), A.end()) < *std::min_element(B.begin(), B.end());
			});

			std::vector<int32_t> Label(static_cast<size_t>(N), 0);
			for (int32_t k = 0; k < static_cast<int32_t>(Groups.size()); ++k)
			{
				for (int32_t i : Groups[static_cast<size_t>(k)])
				{
					Label[static_cast<size_t>(i)] = k;
				}
			}
			return Label;
		}

		// songmap.js:550-551
		constexpr double kChorusMax = 0.42;
		constexpr double kRepT = 0.45;
		constexpr double kRepMax = 0.62;
		constexpr double kRepLoud = 0.6;
		constexpr double kRepW = 1.2;

		// songmap.js:557-595
		std::vector<uint8_t> RepeatedBars(const std::vector<float>& H, const std::vector<double>& E, int32_t Nb, double T = kRepT, int32_t MinLen = 8)
		{
			std::vector<uint8_t> Mask(static_cast<size_t>(Nb), 0);
			if (Nb < 24)
			{
				return Mask;
			}
			struct FRun { int32_t a; int32_t b; int32_t lag; };
			std::vector<FRun> Runs;
			for (int32_t Lag = 8; Lag < Nb - 8; ++Lag)
			{
				int32_t a = -1;
				for (int32_t i = 0; i + Lag <= Nb; ++i)
				{
					double s = 0.0;
					int32_t n = 0;
					if (i + Lag < Nb)
					{
						for (int32_t k = -1; k <= 1; ++k)
						{
							if (i + k >= 0 && i + k + Lag < Nb)
							{
								s += static_cast<double>(H[static_cast<size_t>((i + k) * Nb + i + k + Lag)]);
								++n;
							}
						}
					}
					const bool On = (i + Lag < Nb) && (n > 0) && (s / static_cast<double>(n) >= T);
					if (On && a < 0)
					{
						a = i;
					}
					else if (!On && a >= 0)
					{
						if (i - a >= MinLen)
						{
							Runs.push_back({ a, i, Lag });
						}
						a = -1;
					}
				}
			}
			if (Runs.empty())
			{
				return Mask;
			}
			std::stable_sort(Runs.begin(), Runs.end(), [](const FRun& u, const FRun& v)
			{
				return (v.b - v.a) < (u.b - u.a);
			});

			auto Overlap = [](int32_t x0, int32_t x1, int32_t y0, int32_t y1) -> int32_t
			{
				return std::max(0, std::min(x1, y1) - std::max(x0, y0));
			};

			bool bHasBest = false;
			std::vector<uint8_t> BestMask;
			double Bs = -std::numeric_limits<double>::infinity();

			const size_t SeedCount = std::min<size_t>(16, Runs.size());
			for (size_t si = 0; si < SeedCount; ++si)
			{
				const FRun& Seed = Runs[si];
				std::vector<FSeg> Occ = { { Seed.a, Seed.b }, { Seed.a + Seed.lag, Seed.b + Seed.lag } };
				for (int32_t Pass = 0; Pass < 2; ++Pass)
				{
					std::vector<FSeg> Add;
					for (const FRun& r : Runs)
					{
						for (const FSeg& seg : Occ)
						{
							const int32_t c = seg.first;
							const int32_t d = seg.second;
							const int32_t Len = d - c;
							const double Thresh = 0.6 * static_cast<double>(std::min(Len, r.b - r.a));
							if (static_cast<double>(Overlap(r.a, r.b, c, d)) >= Thresh)
							{
								Add.push_back({ r.a + r.lag, r.b + r.lag });
							}
							if (static_cast<double>(Overlap(r.a + r.lag, r.b + r.lag, c, d)) >= Thresh)
							{
								Add.push_back({ r.a, r.b });
							}
						}
					}
					Occ.insert(Occ.end(), Add.begin(), Add.end());
				}

				std::vector<uint8_t> M(static_cast<size_t>(Nb), 0);
				for (const FSeg& seg : Occ)
				{
					const int32_t c = std::max(0, seg.first);
					const int32_t d = std::min(Nb, seg.second);
					for (int32_t j = c; j < d; ++j)
					{
						M[static_cast<size_t>(j)] = 1;
					}
				}
				int32_t Bars = 0;
				double e = 0.0;
				for (int32_t j = 0; j < Nb; ++j)
				{
					if (M[static_cast<size_t>(j)] != 0)
					{
						++Bars;
						e += E[static_cast<size_t>(j)];
					}
				}
				if (static_cast<double>(Bars) > kRepMax * static_cast<double>(Nb) || Bars < 12)
				{
					continue;
				}
				const double V = static_cast<double>(Bars) * (1.0 + kRepLoud * e / static_cast<double>(Bars));
				if (V > Bs)
				{
					Bs = V;
					BestMask = std::move(M);
					bHasBest = true;
				}
			}

			return bHasBest ? BestMask : Mask;
		}

		struct FNameResult
		{
			std::vector<std::string> Role;
			std::vector<double> SegE;
		};

		// songmap.js:597-753
		FNameResult NameSections(
			const std::vector<FSeg>& Segs,
			const std::vector<int32_t>& Label,
			const std::vector<double>& E,
			int32_t Nb,
			const FBarFeaturesData* F,
			const FSimilarityData* M,
			double Th,
			const std::vector<uint8_t>* Rep)
		{
			const int32_t N = static_cast<int32_t>(Segs.size());
			std::vector<double> SegE(static_cast<size_t>(N), 0.0);
			std::vector<double> SegLow(static_cast<size_t>(N), 0.0);
			for (int32_t i = 0; i < N; ++i)
			{
				const int32_t a = Segs[static_cast<size_t>(i)].first;
				const int32_t b = Segs[static_cast<size_t>(i)].second;
				double sE = 0.0;
				double sL = 0.0;
				for (int32_t j = a; j < b; ++j)
				{
					sE += E[static_cast<size_t>(j)];
					if (F)
					{
						sL += F->Low[static_cast<size_t>(j)] - F->Loud[static_cast<size_t>(j)];
					}
				}
				const double Den = static_cast<double>(b - a);
				SegE[static_cast<size_t>(i)] = sE / Den;
				SegLow[static_cast<size_t>(i)] = F ? (sL / Den) : 0.0;
			}

			const int32_t K = (*std::max_element(Label.begin(), Label.end())) + 1;
			std::vector<std::vector<int32_t>> Groups(static_cast<size_t>(K));
			for (int32_t i = 0; i < N; ++i)
			{
				Groups[static_cast<size_t>(Label[static_cast<size_t>(i)])].push_back(i);
			}

			std::vector<std::string> Role(static_cast<size_t>(N)); // empty string == JS null

			auto Mid = [&Segs, Nb](int32_t i) -> double
			{
				return static_cast<double>(Segs[static_cast<size_t>(i)].first + Segs[static_cast<size_t>(i)].second)
					/ 2.0 / static_cast<double>(Nb);
			};

			auto RepFrac = [&Segs, Rep](int32_t i) -> double
			{
				if (!Rep)
				{
					return 0.0;
				}
				const int32_t a = Segs[static_cast<size_t>(i)].first;
				const int32_t b = Segs[static_cast<size_t>(i)].second;
				double s = 0.0;
				for (int32_t j = a; j < b; ++j)
				{
					s += static_cast<double>((*Rep)[static_cast<size_t>(j)]);
				}
				return s / static_cast<double>(b - a);
			};

			std::vector<double> Sorted = SegE;
			std::stable_sort(Sorted.begin(), Sorted.end());
			const double EMed = Sorted[Sorted.size() >> 1];

			auto Repeats = [&Groups](int32_t g) -> bool
			{
				return Groups[static_cast<size_t>(g)].size() >= 2;
			};

			int32_t Opener = -1;
			for (int32_t g : Label)
			{
				if (Repeats(g))
				{
					Opener = g;
					break;
				}
			}

			int32_t Chorus = -1;
			double Cv = -std::numeric_limits<double>::infinity();
			for (int32_t g = 0; g < K; ++g)
			{
				const auto& m = Groups[static_cast<size_t>(g)];
				if (m.size() < 2)
				{
					continue;
				}
				double e = 0.0;
				int32_t Bars = 0;
				int32_t LateCount = 0;
				int32_t AfterCount = 0;
				bool bEnd = false;
				double InRepSum = 0.0;
				for (int32_t i : m)
				{
					e += SegE[static_cast<size_t>(i)];
					const int32_t SegBars = Segs[static_cast<size_t>(i)].second - Segs[static_cast<size_t>(i)].first;
					Bars += SegBars;
					if (Mid(i) > 0.3)
					{
						++LateCount;
					}
					if (i > 0 && Label[static_cast<size_t>(i - 1)] != g && Repeats(Label[static_cast<size_t>(i - 1)]))
					{
						++AfterCount;
					}
					if (Mid(i) > 0.65)
					{
						bEnd = true;
					}
					InRepSum += RepFrac(i) * static_cast<double>(SegBars);
				}
				const double MLen = static_cast<double>(m.size());
				e /= MLen;
				const double Late = static_cast<double>(LateCount) / MLen;
				const double After = static_cast<double>(AfterCount) / MLen;
				const double EndVal = bEnd ? 1.0 : 0.0;
				const double InRep = InRepSum / static_cast<double>(Bars);

				const double V = 1.3 * e
					+ 0.35 * std::log2(MLen)
					+ 0.1 * std::log2(static_cast<double>(Bars) / 8.0 + 1.0)
					+ 0.3 * Late
					+ 0.35 * After
					+ 0.2 * EndVal
					- (g == Opener ? 0.45 : 0.0)
					+ kRepW * InRep;
				if (V > Cv)
				{
					Cv = V;
					Chorus = g;
				}
			}

			if (Chorus >= 0)
			{
				double e = 0.0;
				for (int32_t i : Groups[static_cast<size_t>(Chorus)])
				{
					e += SegE[static_cast<size_t>(i)];
				}
				e /= static_cast<double>(Groups[static_cast<size_t>(Chorus)].size());
				if (e < EMed)
				{
					Chorus = -1;
				}
			}

			if (Chorus >= 0)
			{
				for (int32_t i : Groups[static_cast<size_t>(Chorus)])
				{
					Role[static_cast<size_t>(i)] = "chorus";
				}
			}
			else
			{
				const double ETh = Sorted[static_cast<size_t>(std::floor(static_cast<double>(N) * 0.7))];
				for (int32_t i = 0; i < N; ++i)
				{
					const double e = SegE[static_cast<size_t>(i)];
					if (e >= ETh && e > 0.3)
					{
						Role[static_cast<size_t>(i)] = "chorus";
					}
				}
			}

			auto Like = [M, Nb, N, &Role, &Segs](int32_t i, const std::string& r) -> double
			{
				if (!M)
				{
					return -1.0;
				}
				double Best = -std::numeric_limits<double>::infinity();
				bool bAny = false;
				for (int32_t j = 0; j < N; ++j)
				{
					if (Role[static_cast<size_t>(j)] == r && j != i)
					{
						const double V = SegSim(*M, Nb, Segs[static_cast<size_t>(i)], Segs[static_cast<size_t>(j)]);
						if (!bAny || V > Best)
						{
							Best = V;
							bAny = true;
						}
					}
				}
				return bAny ? Best : -1.0;
			};

			if (M)
			{
				for (int32_t i = 0; i < N; ++i)
				{
					if (Role[static_cast<size_t>(i)].empty()
						&& Mid(i) > 0.25
						&& SegE[static_cast<size_t>(i)] > EMed - 0.2
						&& Like(i, "chorus") > Th - 0.15
						&& (!Rep || RepFrac(i) > 0.4))
					{
						Role[static_cast<size_t>(i)] = "chorus";
					}
				}
			}

			if (Rep)
			{
				for (int32_t i = 0; i < N; ++i)
				{
					if (Role[static_cast<size_t>(i)].empty()
						&& RepFrac(i) >= 0.7
						&& SegE[static_cast<size_t>(i)] >= EMed - 0.35
						&& Mid(i) > 0.12)
					{
						Role[static_cast<size_t>(i)] = "chorus";
					}
				}
			}

			if (Chorus >= 0 && M)
			{
				auto BarsOf = [&Segs](int32_t i) -> int32_t
				{
					return Segs[static_cast<size_t>(i)].second - Segs[static_cast<size_t>(i)].first;
				};
				int32_t Held = 0;
				for (int32_t i = 0; i < N; ++i)
				{
					if (Role[static_cast<size_t>(i)] == "chorus")
					{
						Held += BarsOf(i);
					}
				}
				struct FExtra { int32_t Idx; double Score; };
				std::vector<FExtra> Extra;
				for (int32_t i = 0; i < N; ++i)
				{
					if (Role[static_cast<size_t>(i)] == "chorus" && Label[static_cast<size_t>(i)] != Chorus)
					{
						double MaxSim = -std::numeric_limits<double>::infinity();
						for (int32_t j : Groups[static_cast<size_t>(Chorus)])
						{
							MaxSim = std::max(MaxSim, SegSim(*M, Nb, Segs[static_cast<size_t>(i)], Segs[static_cast<size_t>(j)]));
						}
						Extra.push_back({ i, RepFrac(i) + MaxSim * 0.5 });
					}
				}
				std::stable_sort(Extra.begin(), Extra.end(), [](const FExtra& a, const FExtra& b)
				{
					return a.Score < b.Score;
				});
				for (const FExtra& ex : Extra)
				{
					if (static_cast<double>(Held) <= kChorusMax * static_cast<double>(Nb))
					{
						break;
					}
					Role[static_cast<size_t>(ex.Idx)].clear();
					Held -= BarsOf(ex.Idx);
				}
			}

			double ChE = 1.0;
			{
				double Sum = 0.0;
				int32_t Cnt = 0;
				for (int32_t i = 0; i < N; ++i)
				{
					if (Role[static_cast<size_t>(i)] == "chorus")
					{
						Sum += SegE[static_cast<size_t>(i)];
						++Cnt;
					}
				}
				if (Cnt > 0)
				{
					ChE = Sum / static_cast<double>(Cnt);
				}
			}

			// post-chorus (songmap.js:666-670)
			for (int32_t i = 1; i < N; ++i)
			{
				const int32_t Len = Segs[static_cast<size_t>(i)].second - Segs[static_cast<size_t>(i)].first;
				if (Role[static_cast<size_t>(i)].empty()
					&& Role[static_cast<size_t>(i - 1)] == "chorus"
					&& SegE[static_cast<size_t>(i)] > ChE - 0.35
					&& Len <= 8
					&& (Groups[static_cast<size_t>(Label[static_cast<size_t>(i)])].size() >= 2
						|| SegE[static_cast<size_t>(i)] > ChE - 0.15))
				{
					Role[static_cast<size_t>(i)] = "post";
				}
			}

			// pre-chorus (songmap.js:675-689)
			std::vector<int32_t> Into;
			std::vector<uint8_t> InInto(static_cast<size_t>(N), 0);
			for (int32_t i = 1; i < N; ++i)
			{
				if (Role[static_cast<size_t>(i)] == "chorus"
					&& Role[static_cast<size_t>(i - 1)] != "chorus"
					&& Role[static_cast<size_t>(i - 1)] != "post")
				{
					Into.push_back(i - 1);
					InInto[static_cast<size_t>(i - 1)] = 1;
				}
			}
			std::vector<int32_t> PreCount(static_cast<size_t>(K), 0);
			for (int32_t p : Into)
			{
				if (Role[static_cast<size_t>(p)].empty())
				{
					++PreCount[static_cast<size_t>(Label[static_cast<size_t>(p)])];
				}
			}
			for (int32_t p : Into)
			{
				if (!Role[static_cast<size_t>(p)].empty())
				{
					continue;
				}
				const int32_t g = Label[static_cast<size_t>(p)];
				const int32_t Len = Segs[static_cast<size_t>(p)].second - Segs[static_cast<size_t>(p)].first;
				int32_t Elsewhere = 0;
				bool bAllLed = true;
				for (int32_t idx : Groups[static_cast<size_t>(g)])
				{
					if (InInto[static_cast<size_t>(idx)] == 0 && Role[static_cast<size_t>(idx)].empty())
					{
						++Elsewhere;
					}
					if (InInto[static_cast<size_t>(idx)] != 0)
					{
						if (!(idx >= 2
							&& Role[static_cast<size_t>(idx - 1)] != "chorus"
							&& Role[static_cast<size_t>(idx - 1)] != "post"))
						{
							bAllLed = false;
						}
					}
				}
				const double Rise = E[static_cast<size_t>(Segs[static_cast<size_t>(p)].second - 1)]
					- E[static_cast<size_t>(Segs[static_cast<size_t>(p)].first)];
				if (!bAllLed || SegE[static_cast<size_t>(p)] < EMed - 0.5)
				{
					continue;
				}
				if ((Elsewhere == 0 && (PreCount[static_cast<size_t>(g)] >= 2 || Len <= 8))
					|| (Len <= 8 && Rise > 0.4))
				{
					Role[static_cast<size_t>(p)] = "pre";
				}
			}

			// verse (songmap.js:692-700)
			int32_t Verse = -1;
			double Vv = -std::numeric_limits<double>::infinity();
			std::vector<int32_t> UnassignedVerse(static_cast<size_t>(K), 0);
			for (int32_t g = 0; g < K; ++g)
			{
				if (g == Chorus)
				{
					continue;
				}
				int32_t Count = 0;
				int32_t EarlyCount = 0;
				for (int32_t i : Groups[static_cast<size_t>(g)])
				{
					if (Role[static_cast<size_t>(i)].empty())
					{
						++Count;
						if (Mid(i) < 0.6)
						{
							++EarlyCount;
						}
					}
				}
				UnassignedVerse[static_cast<size_t>(g)] = Count;
				if (Count == 0)
				{
					continue;
				}
				const double V = static_cast<double>(Count)
					+ 0.5 * static_cast<double>(EarlyCount)
					- (Count == 1 ? 1.0 : 0.0);
				if (V > Vv)
				{
					Vv = V;
					Verse = g;
				}
			}
			if (Verse >= 0 && UnassignedVerse[static_cast<size_t>(Verse)] >= 2)
			{
				for (int32_t i : Groups[static_cast<size_t>(Verse)])
				{
					if (Role[static_cast<size_t>(i)].empty())
					{
						Role[static_cast<size_t>(i)] = "verse";
					}
				}
			}

			// interlude (songmap.js:706-710)
			for (int32_t i = 1; i < N - 1; ++i)
			{
				if (!Role[static_cast<size_t>(i)].empty()
					|| (Role[static_cast<size_t>(i - 1)] != "chorus" && Role[static_cast<size_t>(i - 1)] != "post"))
				{
					continue;
				}
				const int32_t Len = Segs[static_cast<size_t>(i)].second - Segs[static_cast<size_t>(i)].first;
				if (SegE[static_cast<size_t>(i)] >= EMed - 0.3
					&& SegE[static_cast<size_t>(i)] < ChE - 0.25
					&& ((Label[static_cast<size_t>(i)] == Label[0] && Len <= 8) || Len <= 4))
				{
					Role[static_cast<size_t>(i)] = "interlude";
				}
			}

			// intro (songmap.js:714-718)
			int32_t FirstMain = -1;
			for (int32_t i = 0; i < N; ++i)
			{
				if (Role[static_cast<size_t>(i)] == "verse"
					|| Role[static_cast<size_t>(i)] == "chorus"
					|| Role[static_cast<size_t>(i)] == "pre")
				{
					FirstMain = i;
					break;
				}
			}
			const int32_t IntroLim = (FirstMain < 0) ? N : FirstMain;
			const double IntroMaxBar = std::max(16.0, static_cast<double>(Nb) * 0.15);
			for (int32_t i = 0; i < IntroLim; ++i)
			{
				if (!Role[static_cast<size_t>(i)].empty()
					|| static_cast<double>(Segs[static_cast<size_t>(i)].second) > IntroMaxBar)
				{
					break;
				}
				Role[static_cast<size_t>(i)] = "intro";
			}

			// outro (songmap.js:719-721)
			int32_t LastCh = -1;
			for (int32_t i = N - 1; i >= 0; --i)
			{
				if (Role[static_cast<size_t>(i)] == "chorus" || Role[static_cast<size_t>(i)] == "post")
				{
					LastCh = i;
					break;
				}
			}
			if (LastCh >= 0)
			{
				for (int32_t i = LastCh + 1; i < N; ++i)
				{
					if (Role[static_cast<size_t>(i)].empty()
						&& (static_cast<double>(Segs[static_cast<size_t>(i)].first) / static_cast<double>(Nb) > 0.8)
						&& (SegE[static_cast<size_t>(i)] < ChE - 0.3 || i == N - 1))
					{
						Role[static_cast<size_t>(i)] = "outro";
					}
				}
			}

			// rest: similarity to verse / pre (songmap.js:725-728)
			if (M)
			{
				for (int32_t i = 0; i < N; ++i)
				{
					if (!Role[static_cast<size_t>(i)].empty())
					{
						continue;
					}
					if (Like(i, "verse") > Th - 0.12)
					{
						Role[static_cast<size_t>(i)] = "verse";
					}
					else if (Like(i, "pre") > Th - 0.12)
					{
						Role[static_cast<size_t>(i)] = "pre";
					}
				}
			}

			// last loud stretch before outro -> chorus (songmap.js:731-735)
			if (N > 0)
			{
				int32_t i = N - 1;
				while (i > 0 && Role[static_cast<size_t>(i)] == "outro")
				{
					--i;
				}
				if (Role[static_cast<size_t>(i)].empty() && Mid(i) > 0.6 && SegE[static_cast<size_t>(i)] > ChE - 0.3)
				{
					Role[static_cast<size_t>(i)] = "chorus";
				}
			}

			// break / solo / dance / bridge / pre / verse fallback (songmap.js:737-750)
			bool bHasChLow = false;
			double ChLow = 0.0;
			{
				double Sum = 0.0;
				int32_t Cnt = 0;
				for (int32_t i = 0; i < N; ++i)
				{
					if (Role[static_cast<size_t>(i)] == "chorus")
					{
						Sum += SegLow[static_cast<size_t>(i)];
						++Cnt;
					}
				}
				if (Cnt > 0)
				{
					bHasChLow = true;
					ChLow = Sum / static_cast<double>(Cnt);
				}
			}

			for (int32_t i = 0; i < N; ++i)
			{
				if (!Role[static_cast<size_t>(i)].empty())
				{
					continue;
				}
				const int32_t Len = Segs[static_cast<size_t>(i)].second - Segs[static_cast<size_t>(i)].first;
				const size_t GSize = Groups[static_cast<size_t>(Label[static_cast<size_t>(i)])].size();
				if (SegE[static_cast<size_t>(i)] < std::min(-0.5, EMed - 0.6))
				{
					Role[static_cast<size_t>(i)] = "break";
				}
				else if (F && bHasChLow && Mid(i) > 0.45 && GSize == 1
					&& SegE[static_cast<size_t>(i)] >= EMed - 0.2
					&& SegLow[static_cast<size_t>(i)] < ChLow - 2.5)
				{
					Role[static_cast<size_t>(i)] = "solo";
				}
				else if (SegE[static_cast<size_t>(i)] > ChE - 0.1 && Mid(i) > 0.45)
				{
					Role[static_cast<size_t>(i)] = "dance";
				}
				else if (Mid(i) > 0.45 && GSize == 1)
				{
					Role[static_cast<size_t>(i)] = "bridge";
				}
				else if (i + 1 < N && Role[static_cast<size_t>(i + 1)] == "chorus"
					&& SegE[static_cast<size_t>(i)] > EMed && Len <= 8)
				{
					Role[static_cast<size_t>(i)] = "pre";
				}
				else
				{
					Role[static_cast<size_t>(i)] = "verse";
				}
			}

			return { std::move(Role), std::move(SegE) };
		}
	} // namespace

	// songmap.js:758
	std::string MapRoleToLight(const std::string& Role)
	{
		if (Role == "intro" || Role == "break" || Role == "outro")
		{
			return "break";
		}
		if (Role == "verse" || Role == "interlude")
		{
			return "verse";
		}
		if (Role == "pre")
		{
			return "pre";
		}
		if (Role == "chorus" || Role == "post" || Role == "dance" || Role == "bridge" || Role == "solo")
		{
			return "chorus";
		}
		return "verse";
	}

	// src/songMap.js:45-60
	std::vector<float> ComputeWaveformPeaks(const float* Pcm, size_t NumSamples, int32_t Slices)
	{
		if (Slices <= 0)
		{
			return {};
		}
		std::vector<float> Peaks(static_cast<size_t>(Slices), 0.0f);
		const double Step = static_cast<double>(NumSamples) / static_cast<double>(Slices);
		double Top = 1e-6;
		for (int32_t s = 0; s < Slices; ++s)
		{
			const size_t Begin = static_cast<size_t>(std::floor(static_cast<double>(s) * Step));
			const size_t End = static_cast<size_t>(std::floor(static_cast<double>(s + 1) * Step));
			double p = 0.0;
			for (size_t i = Begin; i < End && i < NumSamples; ++i)
			{
				const double V = std::abs(static_cast<double>(Pcm[i]));
				if (V > p)
				{
					p = V;
				}
			}
			Peaks[static_cast<size_t>(s)] = static_cast<float>(p);
			const double Stored = static_cast<double>(Peaks[static_cast<size_t>(s)]);
			if (Stored > Top)
			{
				Top = Stored;
			}
		}
		for (int32_t s = 0; s < Slices; ++s)
		{
			Peaks[static_cast<size_t>(s)] = static_cast<float>(static_cast<double>(Peaks[static_cast<size_t>(s)]) / Top);
		}
		return Peaks;
	}

	// songmap.js:764-846
	FSongMapResult AnalyzeSong(
		const float* Pcm,
		size_t NumSamples,
		int32_t SampleRate,
		const FAnalyzeOptions& Opts,
		bool bComputePeaks)
	{
		const double Dur = (SampleRate > 0) ? (static_cast<double>(NumSamples) / static_cast<double>(SampleRate)) : 0.0;

		FSongMapResult Empty;
		Empty.Version = 1;
		Empty.Dur = Dur;
		Empty.Bpm = 0.0;
		FSection FallbackSec;
		FallbackSec.Start = 0.0;
		FallbackSec.End = Dur;
		FallbackSec.Bar = 0;
		FallbackSec.Bars = 0;
		FallbackSec.bHasBarRange = false;
		FallbackSec.Role = "verse";
		FallbackSec.Light = "verse";
		FallbackSec.Group = 0;
		FallbackSec.Energy = 0.5;
		FallbackSec.bFinal = false;
		Empty.Sections.push_back(std::move(FallbackSec));
		if (bComputePeaks)
		{
			Empty.Peaks = ComputeWaveformPeaks(Pcm, NumSamples, 1024);
		}

		if (!Pcm || NumSamples == 0 || SampleRate <= 0)
		{
			return Empty;
		}

		const FSpectrumData S = ComputeSpectrum(Pcm, NumSamples, SampleRate);
		if (S.Nf < 64)
		{
			return Empty;
		}

		const FOnsetsData On = ComputeOnsets(S);
		const double Period = EstimateTempoPeriod(On.All, S.Fps);
		const std::vector<int32_t> BeatF = TrackBeats(On.All, Period);
		if (BeatF.size() < 16)
		{
			return Empty;
		}

		const std::vector<float> ChromaB = SyncToBeats(S.Chroma, 12, BeatF, S.Nf);
		const std::vector<uint8_t> IsOne = TrackDownbeats(BeatF, ChromaB, On, S.Fps);
		const FBarFeaturesData F = ComputeBarFeatures(S, On, BeatF, IsOne, ChromaB);
		if (F.Nb < 8)
		{
			return Empty;
		}

		const FSimilarityData M = ComputeSimilarity(F);
		const FBoundariesResult Bound = ComputeBoundaries(F, M, F.Nb, Opts);

		std::vector<FSeg> Segs0;
		for (size_t i = 0; i + 1 < Bound.Cuts.size(); ++i)
		{
			Segs0.emplace_back(Bound.Cuts[i], Bound.Cuts[i + 1]);
		}

		std::vector<int32_t> Label0 = ClusterSegments(M, F.Nb, Segs0, Opts.Th);

		// neighbours in the same group are one section (songmap.js:783-790)
		std::vector<FSeg> Segs;
		std::vector<int32_t> Label;
		for (size_t i = 0; i < Segs0.size(); ++i)
		{
			if (!Label.empty() && Label.back() == Label0[i])
			{
				Segs.back().second = Segs0[i].second;
			}
			else
			{
				Segs.push_back(Segs0[i]);
				Label.push_back(Label0[i]);
			}
		}

		const std::vector<uint8_t> Rep = RepeatedBars(M.H, Bound.Energy, F.Nb);
		FNameResult Named = NameSections(Segs, Label, Bound.Energy, F.Nb, &F, &M, Opts.Th, &Rep);

		// neighbours with the same name are one section (songmap.js:797-803)
		for (int32_t i = static_cast<int32_t>(Segs.size()) - 1; i > 0; --i)
		{
			const size_t ui = static_cast<size_t>(i);
			const size_t up = static_cast<size_t>(i - 1);
			if (Named.Role[ui] == Named.Role[up]
				&& Named.Role[ui] != "chorus"
				&& (Segs[ui].second - Segs[up].first <= 32
					|| Named.Role[ui] == "intro"
					|| Named.Role[ui] == "outro"
					|| Named.Role[ui] == "break"))
			{
				const double LenPrev = static_cast<double>(Segs[up].second - Segs[up].first);
				const double LenCur = static_cast<double>(Segs[ui].second - Segs[ui].first);
				const double LenTotal = static_cast<double>(Segs[ui].second - Segs[up].first);
				Named.SegE[up] = (Named.SegE[up] * LenPrev + Named.SegE[ui] * LenCur) / LenTotal;
				Segs[up] = { Segs[up].first, Segs[ui].second };
				Segs.erase(Segs.begin() + static_cast<ptrdiff_t>(ui));
				Named.Role.erase(Named.Role.begin() + static_cast<ptrdiff_t>(ui));
				Label.erase(Label.begin() + static_cast<ptrdiff_t>(ui));
				Named.SegE.erase(Named.SegE.begin() + static_cast<ptrdiff_t>(ui));
			}
		}

		auto FrameToSec = [&S](int32_t f) -> double
		{
			return static_cast<double>(f) / S.Fps;
		};

		std::vector<double> BarT;
		BarT.reserve(F.Bars.size());
		for (int32_t Bi : F.Bars)
		{
			BarT.push_back(FrameToSec(BeatF[static_cast<size_t>(Bi)]));
		}

		FSongMapResult Result;
		Result.Version = 1;
		Result.Dur = Dur;
		Result.Bpm = RoundFixed((60.0 * S.Fps) / Period, 100.0);

		Result.Sections.reserve(Segs.size());
		for (size_t i = 0; i < Segs.size(); ++i)
		{
			const int32_t a = Segs[i].first;
			const int32_t b = Segs[i].second;
			FSection Sec;
			Sec.Start = (i == 0) ? 0.0 : BarT[static_cast<size_t>(a)];
			Sec.End = (i + 1 == Segs.size()) ? Dur : BarT[static_cast<size_t>(b)];
			Sec.Bar = a;
			Sec.Bars = b - a;
			Sec.bHasBarRange = true;
			Sec.Role = Named.Role[i];
			Sec.Light = MapRoleToLight(Named.Role[i]);
			Sec.Group = Label[i];
			Sec.Energy = RoundFixed(Clamp(0.5 + 0.25 * Named.SegE[i], 0.0, 1.0), 1000.0);
			Sec.bFinal = false;
			Result.Sections.push_back(std::move(Sec));
		}

		// final chorus flag (songmap.js:814)
		for (int32_t i = static_cast<int32_t>(Result.Sections.size()) - 1; i >= 0; --i)
		{
			if (Result.Sections[static_cast<size_t>(i)].Role == "chorus")
			{
				Result.Sections[static_cast<size_t>(i)].bFinal = true;
				break;
			}
		}

		// kicks (songmap.js:817-827)
		const std::vector<float>& Lo = On.Low;
		const int32_t W = JsRoundToInt(S.Fps * 0.1);
		int32_t Last = -1000000000;
		for (int32_t f = 1; f < static_cast<int32_t>(Lo.size()) - 1; ++f)
		{
			const double Cur = static_cast<double>(Lo[static_cast<size_t>(f)]);
			if (Cur < 1.2
				|| Cur < static_cast<double>(Lo[static_cast<size_t>(f - 1)])
				|| Cur < static_cast<double>(Lo[static_cast<size_t>(f + 1)]))
			{
				continue;
			}
			double Mx = 0.0;
			for (int32_t k = -W; k <= W; ++k)
			{
				const int32_t Idx = f + k;
				if (Idx >= 0 && static_cast<size_t>(Idx) < Lo.size())
				{
					Mx = std::max(Mx, static_cast<double>(Lo[static_cast<size_t>(Idx)]));
				}
			}
			if (Cur < Mx)
			{
				continue;
			}
			if (static_cast<double>(f - Last) < S.Fps * 0.18)
			{
				continue;
			}
			Result.Kicks.push_back(RoundFixed(FrameToSec(f), 1000.0));
			Last = f;
		}

		// per-beat loudness 0..1 (songmap.js:829-843)
		const int32_t PeriodRound = JsRoundToInt(Period);
		std::vector<double> Eb(BeatF.size(), 0.0);
		for (size_t i = 0; i < BeatF.size(); ++i)
		{
			const int32_t f = BeatF[i];
			const int32_t g = (i + 1 < BeatF.size()) ? BeatF[i + 1] : (f + PeriodRound);
			double s = 0.0;
			int32_t n = 0;
			for (int32_t k = f; k < g && k < S.Nf; ++k)
			{
				const double RmsVal = static_cast<double>(S.Rms[static_cast<size_t>(k)]);
				s += RmsVal * RmsVal;
				++n;
			}
			Eb[i] = 10.0 * std::log10(1e-9 + s / static_cast<double>(std::max(1, n)));
		}

		std::vector<double> Es = Eb;
		std::stable_sort(Es.begin(), Es.end());
		const double E10 = Es[static_cast<size_t>(std::floor(static_cast<double>(Es.size()) * 0.1))];
		const double E95 = Es[static_cast<size_t>(std::floor(static_cast<double>(Es.size()) * 0.95))];
		const double ESpread = std::max(1.0, E95 - E10);

		Result.Beats.reserve(BeatF.size());
		Result.Energy.reserve(BeatF.size());
		for (size_t i = 0; i < BeatF.size(); ++i)
		{
			Result.Beats.push_back(RoundFixed(FrameToSec(BeatF[i]), 1000.0));
			Result.Energy.push_back(RoundFixed(Clamp((Eb[i] - E10) / ESpread), 1000.0));
		}

		Result.Downbeats.reserve(BarT.size());
		for (double V : BarT)
		{
			Result.Downbeats.push_back(RoundFixed(V, 1000.0));
		}

		if (bComputePeaks)
		{
			Result.Peaks = ComputeWaveformPeaks(Pcm, NumSamples, 1024);
		}
		return Result;
	}
}
