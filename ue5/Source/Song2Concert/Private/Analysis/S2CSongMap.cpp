#include "Analysis/S2CSongMap.h"
#include "Analysis/S2CSongMapCore.h"
#include "Containers/StringConv.h"

void US2CSongMapLibrary::AnalyzeSong(const TArray<float>& Mono, int32 SampleRate, FS2CSongMap& Out)
{
	Out = FS2CSongMap{};

	const float* DataPtr = Mono.IsEmpty() ? nullptr : Mono.GetData();
	const size_t NumSamples = static_cast<size_t>(Mono.Num());

	const S2CSongMapCore::FSongMapResult Result =
		S2CSongMapCore::AnalyzeSong(DataPtr, NumSamples, SampleRate, S2CSongMapCore::FAnalyzeOptions{}, true);

	Out.Version = Result.Version;
	Out.Duration = static_cast<float>(Result.Dur);
	Out.Bpm = static_cast<float>(Result.Bpm);

	Out.Beats.Reserve(static_cast<int32>(Result.Beats.size()));
	for (double V : Result.Beats)
	{
		Out.Beats.Add(static_cast<float>(V));
	}

	Out.Downbeats.Reserve(static_cast<int32>(Result.Downbeats.size()));
	for (double V : Result.Downbeats)
	{
		Out.Downbeats.Add(static_cast<float>(V));
	}

	Out.Kicks.Reserve(static_cast<int32>(Result.Kicks.size()));
	for (double V : Result.Kicks)
	{
		Out.Kicks.Add(static_cast<float>(V));
	}

	Out.Energy.Reserve(static_cast<int32>(Result.Energy.size()));
	for (double V : Result.Energy)
	{
		Out.Energy.Add(static_cast<float>(V));
	}

	Out.Sections.Reserve(static_cast<int32>(Result.Sections.size()));
	for (const S2CSongMapCore::FSection& Src : Result.Sections)
	{
		FS2CSongSection Dst;
		Dst.Start = static_cast<float>(Src.Start);
		Dst.End = static_cast<float>(Src.End);
		Dst.Bar = Src.Bar;
		Dst.Bars = Src.Bars;
		Dst.bHasBarRange = Src.bHasBarRange;
		Dst.Kind = UTF8_TO_TCHAR(Src.Role.c_str());
		Dst.Role = Dst.Kind;
		Dst.Light = UTF8_TO_TCHAR(Src.Light.c_str());
		Dst.Group = Src.Group;
		Dst.Energy = static_cast<float>(Src.Energy);
		Dst.bFinal = Src.bFinal;
		Out.Sections.Add(MoveTemp(Dst));
	}

	Out.Peaks.Reserve(static_cast<int32>(Result.Peaks.size()));
	for (float V : Result.Peaks)
	{
		Out.Peaks.Add(V);
	}
}

FString US2CSongMapLibrary::GetLightStateForRole(const FString& RoleOrKind)
{
	const std::string Utf8Role(TCHAR_TO_UTF8(*RoleOrKind));
	const std::string Light = S2CSongMapCore::MapRoleToLight(Utf8Role);
	return FString(UTF8_TO_TCHAR(Light.c_str()));
}

TMap<FString, FString> US2CSongMapLibrary::GetLightRoleMapping()
{
	// src/three/songmap.js:758
	return {
		{ TEXT("intro"), TEXT("break") },
		{ TEXT("verse"), TEXT("verse") },
		{ TEXT("pre"), TEXT("pre") },
		{ TEXT("chorus"), TEXT("chorus") },
		{ TEXT("post"), TEXT("chorus") },
		{ TEXT("interlude"), TEXT("verse") },
		{ TEXT("dance"), TEXT("chorus") },
		{ TEXT("bridge"), TEXT("chorus") },
		{ TEXT("solo"), TEXT("chorus") },
		{ TEXT("break"), TEXT("break") },
		{ TEXT("outro"), TEXT("break") }
	};
}

void US2CSongMapLibrary::ComputeWaveformPeaks(const TArray<float>& Mono, TArray<float>& OutPeaks, int32 NumSlices)
{
	OutPeaks.Reset();
	const float* DataPtr = Mono.IsEmpty() ? nullptr : Mono.GetData();
	const std::vector<float> Peaks =
		S2CSongMapCore::ComputeWaveformPeaks(DataPtr, static_cast<size_t>(Mono.Num()), NumSlices);
	OutPeaks.Append(Peaks.data(), static_cast<int32>(Peaks.size()));
}
