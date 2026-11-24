// Standalone MSVC C++20 comparison harness linking only S2CSongMapCore.cpp.
// Compares C++ AnalyzeSong() output against Node.js reference JSONs in docs/ue5/analysis/vectors/.

#include "../../../ue5/Source/Song2Concert/Private/Analysis/S2CSongMapCore.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
	struct FJsonSection
	{
		double Start = 0.0;
		double End = 0.0;
		int32_t Bar = 0;
		int32_t Bars = 0;
		bool bHasBarRange = false;
		std::string Role;
		std::string Light;
		int32_t Group = 0;
		double Energy = 0.5;
		bool bFinal = false;
	};

	struct FRefVector
	{
		std::string Name;
		int32_t SampleRate = 22050;
		size_t NumSamples = 0;
		int32_t Version = 1;
		double Dur = 0.0;
		double Bpm = 0.0;
		std::vector<double> Beats;
		std::vector<double> Downbeats;
		std::vector<double> Kicks;
		std::vector<double> Energy;
		std::vector<FJsonSection> Sections;
		std::vector<float> Peaks;
	};

	class FMiniJsonParser
	{
	public:
		explicit FMiniJsonParser(const std::string& InSrc) : Src(InSrc), Pos(0) {}

		bool ParseRefVector(FRefVector& Out)
		{
			SkipWs();
			if (!Expect('{')) return false;
			while (true)
			{
				SkipWs();
				if (Peek() == '}') { ++Pos; return true; }
				std::string Key;
				if (!ParseString(Key)) return false;
				SkipWs();
				if (!Expect(':')) return false;
				SkipWs();

				if (Key == "name") { if (!ParseString(Out.Name)) return false; }
				else if (Key == "sampleRate") { double V = 0; if (!ParseNumber(V)) return false; Out.SampleRate = static_cast<int32_t>(V); }
				else if (Key == "numSamples") { double V = 0; if (!ParseNumber(V)) return false; Out.NumSamples = static_cast<size_t>(V); }
				else if (Key == "version") { double V = 0; if (!ParseNumber(V)) return false; Out.Version = static_cast<int32_t>(V); }
				else if (Key == "dur") { if (!ParseNumber(Out.Dur)) return false; }
				else if (Key == "bpm") { if (!ParseNumber(Out.Bpm)) return false; }
				else if (Key == "beats") { if (!ParseDoubleArray(Out.Beats)) return false; }
				else if (Key == "downbeats") { if (!ParseDoubleArray(Out.Downbeats)) return false; }
				else if (Key == "kicks") { if (!ParseDoubleArray(Out.Kicks)) return false; }
				else if (Key == "energy") { if (!ParseDoubleArray(Out.Energy)) return false; }
				else if (Key == "peaks")
				{
					std::vector<double> Tmp;
					if (!ParseDoubleArray(Tmp)) return false;
					Out.Peaks.resize(Tmp.size());
					for (size_t i = 0; i < Tmp.size(); ++i) Out.Peaks[i] = static_cast<float>(Tmp[i]);
				}
				else if (Key == "sections") { if (!ParseSectionsArray(Out.Sections)) return false; }
				else { if (!SkipValue()) return false; }

				SkipWs();
				if (Peek() == ',') { ++Pos; continue; }
				if (Peek() == '}') { ++Pos; return true; }
				return false;
			}
		}

		bool ParseStringArray(std::vector<std::string>& Out)
		{
			SkipWs();
			if (!Expect('[')) return false;
			Out.clear();
			while (true)
			{
				SkipWs();
				if (Peek() == ']') { ++Pos; return true; }
				std::string S;
				if (!ParseString(S)) return false;
				Out.push_back(std::move(S));
				SkipWs();
				if (Peek() == ',') { ++Pos; continue; }
				if (Peek() == ']') { ++Pos; return true; }
				return false;
			}
		}

	private:
		const std::string& Src;
		size_t Pos = 0;

		char Peek() const { return (Pos < Src.size()) ? Src[Pos] : '\0'; }
		void SkipWs()
		{
			while (Pos < Src.size() && std::isspace(static_cast<unsigned char>(Src[Pos]))) ++Pos;
		}
		bool Expect(char Ch)
		{
			SkipWs();
			if (Peek() != Ch) return false;
			++Pos;
			return true;
		}

		bool ParseString(std::string& Out)
		{
			SkipWs();
			if (Peek() != '"') return false;
			++Pos;
			Out.clear();
			while (Pos < Src.size())
			{
				const char c = Src[Pos++];
				if (c == '"') return true;
				if (c == '\\')
				{
					if (Pos >= Src.size()) return false;
					const char e = Src[Pos++];
					if (e == '"' || e == '\\' || e == '/') Out.push_back(e);
					else if (e == 'n') Out.push_back('\n');
					else if (e == 'r') Out.push_back('\r');
					else if (e == 't') Out.push_back('\t');
					else Out.push_back(e);
				}
				else
				{
					Out.push_back(c);
				}
			}
			return false;
		}

		bool ParseNumber(double& Out)
		{
			SkipWs();
			const size_t Start = Pos;
			if (Peek() == '-') ++Pos;
			while (Pos < Src.size() && (std::isdigit(static_cast<unsigned char>(Src[Pos]))
				|| Src[Pos] == '.' || Src[Pos] == 'e' || Src[Pos] == 'E' || Src[Pos] == '+' || Src[Pos] == '-'))
			{
				if ((Src[Pos] == '+' || Src[Pos] == '-') && Pos > Start && Src[Pos - 1] != 'e' && Src[Pos - 1] != 'E') break;
				++Pos;
			}
			if (Pos == Start) return false;
			Out = std::strtod(Src.c_str() + Start, nullptr);
			return true;
		}

		bool ParseBool(bool& Out)
		{
			SkipWs();
			if (Src.compare(Pos, 4, "true") == 0) { Out = true; Pos += 4; return true; }
			if (Src.compare(Pos, 5, "false") == 0) { Out = false; Pos += 5; return true; }
			return false;
		}

		bool ParseDoubleArray(std::vector<double>& Out)
		{
			if (!Expect('[')) return false;
			Out.clear();
			while (true)
			{
				SkipWs();
				if (Peek() == ']') { ++Pos; return true; }
				double V = 0.0;
				if (!ParseNumber(V)) return false;
				Out.push_back(V);
				SkipWs();
				if (Peek() == ',') { ++Pos; continue; }
				if (Peek() == ']') { ++Pos; return true; }
				return false;
			}
		}

		bool ParseSectionsArray(std::vector<FJsonSection>& Out)
		{
			if (!Expect('[')) return false;
			Out.clear();
			while (true)
			{
				SkipWs();
				if (Peek() == ']') { ++Pos; return true; }
				if (!Expect('{')) return false;
				FJsonSection Sec;
				while (true)
				{
					SkipWs();
					if (Peek() == '}') { ++Pos; break; }
					std::string Key;
					if (!ParseString(Key)) return false;
					if (!Expect(':')) return false;
					if (Key == "start") { if (!ParseNumber(Sec.Start)) return false; }
					else if (Key == "end") { if (!ParseNumber(Sec.End)) return false; }
					else if (Key == "bar") { double V = 0; if (!ParseNumber(V)) return false; Sec.Bar = static_cast<int32_t>(V); Sec.bHasBarRange = true; }
					else if (Key == "bars") { double V = 0; if (!ParseNumber(V)) return false; Sec.Bars = static_cast<int32_t>(V); Sec.bHasBarRange = true; }
					else if (Key == "role") { if (!ParseString(Sec.Role)) return false; }
					else if (Key == "light") { if (!ParseString(Sec.Light)) return false; }
					else if (Key == "group") { double V = 0; if (!ParseNumber(V)) return false; Sec.Group = static_cast<int32_t>(V); }
					else if (Key == "energy") { if (!ParseNumber(Sec.Energy)) return false; }
					else if (Key == "final") { if (!ParseBool(Sec.bFinal)) return false; }
					else { if (!SkipValue()) return false; }
					SkipWs();
					if (Peek() == ',') { ++Pos; continue; }
					if (Peek() == '}') { ++Pos; break; }
					return false;
				}
				Out.push_back(std::move(Sec));
				SkipWs();
				if (Peek() == ',') { ++Pos; continue; }
				if (Peek() == ']') { ++Pos; return true; }
				return false;
			}
		}

		bool SkipValue()
		{
			SkipWs();
			const char c = Peek();
			if (c == '"') { std::string Tmp; return ParseString(Tmp); }
			if (c == '{')
			{
				++Pos;
				while (true)
				{
					SkipWs();
					if (Peek() == '}') { ++Pos; return true; }
					std::string K;
					if (!ParseString(K) || !Expect(':') || !SkipValue()) return false;
					SkipWs();
					if (Peek() == ',') { ++Pos; continue; }
					if (Peek() == '}') { ++Pos; return true; }
					return false;
				}
			}
			if (c == '[')
			{
				++Pos;
				while (true)
				{
					SkipWs();
					if (Peek() == ']') { ++Pos; return true; }
					if (!SkipValue()) return false;
					SkipWs();
					if (Peek() == ',') { ++Pos; continue; }
					if (Peek() == ']') { ++Pos; return true; }
					return false;
				}
			}
			if (c == 't' || c == 'f') { bool B = false; return ParseBool(B); }
			if (Src.compare(Pos, 4, "null") == 0) { Pos += 4; return true; }
			double N = 0;
			return ParseNumber(N);
		}
	};

	bool ReadTextFile(const std::string& Path, std::string& Out)
	{
		std::ifstream F(Path, std::ios::binary);
		if (!F) return false;
		std::ostringstream Ss;
		Ss << F.rdbuf();
		Out = Ss.str();
		return true;
	}

	bool ReadRawFloat32(const std::string& Path, std::vector<float>& Out)
	{
		std::ifstream F(Path, std::ios::binary | std::ios::ate);
		if (!F) return false;
		const std::streamsize Bytes = F.tellg();
		F.seekg(0, std::ios::beg);
		if (Bytes < 0 || (Bytes % sizeof(float)) != 0) return false;
		Out.resize(static_cast<size_t>(Bytes) / sizeof(float));
		if (Bytes > 0)
		{
			F.read(reinterpret_cast<char*>(Out.data()), Bytes);
		}
		return static_cast<bool>(F);
	}

	double MaxAbsDiffArray(const std::vector<double>& A, const std::vector<double>& B)
	{
		const size_t N = std::min(A.size(), B.size());
		double Mx = 0.0;
		for (size_t i = 0; i < N; ++i)
		{
			Mx = std::max(Mx, std::abs(A[i] - B[i]));
		}
		return Mx;
	}
}

int main(int argc, char** argv)
{
	const std::string VecDir = (argc > 1) ? argv[1] : "docs/ue5/analysis/vectors";
	std::string ManifestStr;
	if (!ReadTextFile(VecDir + "/manifest.json", ManifestStr))
	{
		std::cerr << "Failed to open " << VecDir << "/manifest.json\n";
		return 2;
	}

	std::vector<std::string> Names;
	{
		FMiniJsonParser P(ManifestStr);
		if (!P.ParseStringArray(Names))
		{
			std::cerr << "Failed to parse manifest.json\n";
			return 2;
		}
	}

	bool bAllPass = true;
	for (const std::string& Name : Names)
	{
		std::string JsonText;
		std::vector<float> Pcm;
		FRefVector Ref;
		if (!ReadTextFile(VecDir + "/" + Name + ".json", JsonText) || !ReadRawFloat32(VecDir + "/" + Name + ".raw", Pcm))
		{
			std::cerr << "[ERROR] Could not read vector " << Name << "\n";
			return 2;
		}
		{
			FMiniJsonParser P(JsonText);
			if (!P.ParseRefVector(Ref))
			{
				std::cerr << "[ERROR] Failed to parse JSON for " << Name << "\n";
				return 2;
			}
		}

		const auto T0 = std::chrono::steady_clock::now();
		const S2CSongMapCore::FSongMapResult Cpp = S2CSongMapCore::AnalyzeSong(Pcm.data(), Pcm.size(), Ref.SampleRate);
		const double ElapsedMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - T0).count();

		const double BpmDiff = std::abs(Cpp.Bpm - Ref.Bpm);
		const bool bBpmOk = BpmDiff < 1e-4;

		const bool bBeatsCountOk = (Cpp.Beats.size() == Ref.Beats.size());
		const double BeatsMaxDiffMs = MaxAbsDiffArray(Cpp.Beats, Ref.Beats) * 1000.0;
		const bool bBeatsOk = bBeatsCountOk && (BeatsMaxDiffMs <= 1.0);

		const bool bDownCountOk = (Cpp.Downbeats.size() == Ref.Downbeats.size());
		const double DownMaxDiffMs = MaxAbsDiffArray(Cpp.Downbeats, Ref.Downbeats) * 1000.0;
		const bool bDownOk = bDownCountOk && (DownMaxDiffMs <= 1.0);

		const bool bKicksCountOk = (Cpp.Kicks.size() == Ref.Kicks.size());
		const double KicksMaxDiffMs = MaxAbsDiffArray(Cpp.Kicks, Ref.Kicks) * 1000.0;
		const bool bKicksOk = bKicksCountOk && (KicksMaxDiffMs <= 1.0);

		const bool bEnergyCountOk = (Cpp.Energy.size() == Ref.Energy.size());
		const double EnergyMaxDiff = MaxAbsDiffArray(Cpp.Energy, Ref.Energy);
		const bool bEnergyOk = bEnergyCountOk && (EnergyMaxDiff <= 1e-3);

		bool bSecCountOk = (Cpp.Sections.size() == Ref.Sections.size());
		bool bSecMetaOk = bSecCountOk;
		double SecBoundMaxDiffMs = 0.0;
		double SecEnergyMaxDiff = 0.0;
		const size_t SecN = std::min(Cpp.Sections.size(), Ref.Sections.size());
		for (size_t i = 0; i < SecN; ++i)
		{
			const auto& CS = Cpp.Sections[i];
			const auto& RS = Ref.Sections[i];
			if (CS.Role != RS.Role || CS.Light != RS.Light || CS.Group != RS.Group
				|| CS.bFinal != RS.bFinal || CS.Bar != RS.Bar || CS.Bars != RS.Bars
				|| CS.bHasBarRange != RS.bHasBarRange)
			{
				bSecMetaOk = false;
			}
			SecBoundMaxDiffMs = std::max(SecBoundMaxDiffMs, std::abs(CS.Start - RS.Start) * 1000.0);
			SecBoundMaxDiffMs = std::max(SecBoundMaxDiffMs, std::abs(CS.End - RS.End) * 1000.0);
			SecEnergyMaxDiff = std::max(SecEnergyMaxDiff, std::abs(CS.Energy - RS.Energy));
		}
		const bool bSecOk = bSecCountOk && bSecMetaOk && (SecBoundMaxDiffMs <= 1.0) && (SecEnergyMaxDiff <= 1e-3);

		const bool bPeaksCountOk = (Cpp.Peaks.size() == Ref.Peaks.size());
		double PeaksMaxDiff = 0.0;
		const size_t PeaksN = std::min(Cpp.Peaks.size(), Ref.Peaks.size());
		for (size_t i = 0; i < PeaksN; ++i)
		{
			PeaksMaxDiff = std::max(PeaksMaxDiff, std::abs(static_cast<double>(Cpp.Peaks[i]) - static_cast<double>(Ref.Peaks[i])));
		}
		const bool bPeaksOk = bPeaksCountOk && (PeaksMaxDiff <= 1e-5);

		const bool bVecPass = bBpmOk && bBeatsOk && bDownOk && bKicksOk && bEnergyOk && bSecOk && bPeaksOk;
		if (!bVecPass) bAllPass = false;

		std::printf("[%s] %s (%.2f ms)\n", bVecPass ? "PASS" : "FAIL", Name.c_str(), ElapsedMs);
		std::printf("  bpm      : js=%.2f cpp=%.2f |diff|=%.6f (%s)\n",
			Ref.Bpm, Cpp.Bpm, BpmDiff, bBpmOk ? "OK" : "MISMATCH");
		std::printf("  beats    : js=%zu cpp=%zu maxDiff=%.4f ms (%s)\n",
			Ref.Beats.size(), Cpp.Beats.size(), BeatsMaxDiffMs, bBeatsOk ? "OK" : "MISMATCH");
		std::printf("  downbeats: js=%zu cpp=%zu maxDiff=%.4f ms (%s)\n",
			Ref.Downbeats.size(), Cpp.Downbeats.size(), DownMaxDiffMs, bDownOk ? "OK" : "MISMATCH");
		std::printf("  kicks    : js=%zu cpp=%zu maxDiff=%.4f ms (%s)\n",
			Ref.Kicks.size(), Cpp.Kicks.size(), KicksMaxDiffMs, bKicksOk ? "OK" : "MISMATCH");
		std::printf("  energy   : js=%zu cpp=%zu maxDiff=%.6f (%s)\n",
			Ref.Energy.size(), Cpp.Energy.size(), EnergyMaxDiff, bEnergyOk ? "OK" : "MISMATCH");
		std::printf("  sections : js=%zu cpp=%zu meta=%s maxBoundDiff=%.4f ms maxEnergyDiff=%.6f (%s)\n",
			Ref.Sections.size(), Cpp.Sections.size(), bSecMetaOk ? "EXACT" : "DIFF",
			SecBoundMaxDiffMs, SecEnergyMaxDiff, bSecOk ? "OK" : "MISMATCH");
		std::printf("  peaks    : js=%zu cpp=%zu maxDiff=%.8f (%s)\n",
			Ref.Peaks.size(), Cpp.Peaks.size(), PeaksMaxDiff, bPeaksOk ? "OK" : "MISMATCH");

		if (!bSecOk)
		{
			for (size_t i = 0; i < std::max(Ref.Sections.size(), Cpp.Sections.size()); ++i)
			{
				std::printf("    sec[%zu] ", i);
				if (i < Ref.Sections.size())
					std::printf("JS(%s/%s g=%d b=%d+%d %.3f-%.3f e=%.3f fin=%d) ",
						Ref.Sections[i].Role.c_str(), Ref.Sections[i].Light.c_str(), Ref.Sections[i].Group,
						Ref.Sections[i].Bar, Ref.Sections[i].Bars, Ref.Sections[i].Start, Ref.Sections[i].End,
						Ref.Sections[i].Energy, Ref.Sections[i].bFinal ? 1 : 0);
				if (i < Cpp.Sections.size())
					std::printf("CPP(%s/%s g=%d b=%d+%d %.3f-%.3f e=%.3f fin=%d)",
						Cpp.Sections[i].Role.c_str(), Cpp.Sections[i].Light.c_str(), Cpp.Sections[i].Group,
						Cpp.Sections[i].Bar, Cpp.Sections[i].Bars, Cpp.Sections[i].Start, Cpp.Sections[i].End,
						Cpp.Sections[i].Energy, Cpp.Sections[i].bFinal ? 1 : 0);
				std::printf("\n");
			}
		}
	}

	std::printf("\nOVERALL: %s (%zu vectors)\n", bAllPass ? "ALL PASS" : "FAILED", Names.size());
	return bAllPass ? 0 : 1;
}
