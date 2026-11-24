#pragma once

// Engine-independent C++20 port of src/three/songmap.js & waveformPeaks in src/songMap.js.
// Pure standard C++20 only (no Unreal Engine headers).

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace S2CSongMapCore
{
	// songmap.js:762
	struct FAnalyzeOptions
	{
		double Cost = 0.5;
		double Len = 1.0;
		double Th = 0.6;
	};

	// songmap.js:768, 806-814
	struct FSection
	{
		double Start = 0.0;
		double End = 0.0;
		int32_t Bar = 0;
		int32_t Bars = 0;
		bool bHasBarRange = false; // false on short/empty fallback (songmap.js:768)
		std::string Role;
		std::string Light;
		int32_t Group = 0;
		double Energy = 0.5;
		bool bFinal = false;
	};

	// songmap.js:768, 836-845 + src/songMap.js:45-60
	struct FSongMapResult
	{
		int32_t Version = 1;
		double Dur = 0.0;
		double Bpm = 0.0;
		std::vector<double> Beats;
		std::vector<double> Downbeats;
		std::vector<double> Kicks;
		std::vector<double> Energy;
		std::vector<FSection> Sections;
		std::vector<float> Peaks;
	};

	// songmap.js:758 - LIGHT role-to-rig-part lookup
	std::string MapRoleToLight(const std::string& Role);

	// src/songMap.js:45-60 - waveformPeaks(pcm, slices = 1024)
	std::vector<float> ComputeWaveformPeaks(const float* Pcm, size_t NumSamples, int32_t Slices = 1024);

	// songmap.js:764-846 - analyzeSong(x, sr, opts) (also populates Peaks if desired by caller)
	FSongMapResult AnalyzeSong(
		const float* Pcm,
		size_t NumSamples,
		int32_t SampleRate,
		const FAnalyzeOptions& Opts = FAnalyzeOptions{},
		bool bComputePeaks = true);
}
