#include "Analysis/S2CSongMap.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	bool LoadRawFloat32File(const FString& FilePath, TArray<float>& OutSamples)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *FilePath) || (Bytes.Num() % sizeof(float)) != 0)
		{
			return false;
		}
		const int32 Count = Bytes.Num() / sizeof(float);
		OutSamples.SetNumUninitialized(Count);
		if (Count > 0)
		{
			FMemory::Memcpy(OutSamples.GetData(), Bytes.GetData(), Bytes.Num());
		}
		return true;
	}

	bool ExtractJsonNumberField(const FString& Json, const FString& FieldName, double& OutValue)
	{
		const FString Pattern = FString::Printf(TEXT("\"%s\":"), *FieldName);
		const int32 Idx = Json.Find(Pattern, ESearchCase::CaseSensitive);
		if (Idx == INDEX_NONE)
		{
			return false;
		}
		int32 Pos = Idx + Pattern.Len();
		while (Pos < Json.Len() && FChar::IsWhitespace(Json[Pos]))
		{
			++Pos;
		}
		OutValue = FCString::Atod(*Json + Pos);
		return true;
	}

	bool ExtractJsonNumberArray(const FString& Json, const FString& FieldName, TArray<double>& OutArray)
	{
		OutArray.Reset();
		const FString Pattern = FString::Printf(TEXT("\"%s\":"), *FieldName);
		const int32 Idx = Json.Find(Pattern, ESearchCase::CaseSensitive);
		if (Idx == INDEX_NONE)
		{
			return false;
		}
		int32 Pos = Json.Find(TEXT("["), ESearchCase::CaseSensitive, ESearchDir::FromStart, Idx + Pattern.Len());
		if (Pos == INDEX_NONE)
		{
			return false;
		}
		++Pos;
		while (Pos < Json.Len())
		{
			while (Pos < Json.Len() && (FChar::IsWhitespace(Json[Pos]) || Json[Pos] == TEXT(',')))
			{
				++Pos;
			}
			if (Pos >= Json.Len() || Json[Pos] == TEXT(']'))
			{
				return true;
			}
			int32 TokenEnd = Pos;
			while (TokenEnd < Json.Len()
				&& !FChar::IsWhitespace(Json[TokenEnd])
				&& Json[TokenEnd] != TEXT(',')
				&& Json[TokenEnd] != TEXT(']'))
			{
				++TokenEnd;
			}
			if (TokenEnd == Pos)
			{
				return false;
			}
			OutArray.Add(FCString::Atod(*Json.Mid(Pos, TokenEnd - Pos)));
			Pos = TokenEnd;
		}
		return false;
	}

	bool ExtractJsonSectionSummary(
		const FString& Json,
		TArray<FString>& OutRoles,
		TArray<FString>& OutLights,
		TArray<double>& OutStarts,
		TArray<double>& OutEnds,
		TArray<int32>& OutGroups,
		TArray<double>& OutEnergies,
		TArray<bool>& OutFinals)
	{
		OutRoles.Reset();
		OutLights.Reset();
		OutStarts.Reset();
		OutEnds.Reset();
		OutGroups.Reset();
		OutEnergies.Reset();
		OutFinals.Reset();

		const FString Pattern = TEXT("\"sections\":");
		const int32 SecIdx = Json.Find(Pattern, ESearchCase::CaseSensitive);
		if (SecIdx == INDEX_NONE)
		{
			return false;
		}
		const int32 Pos = Json.Find(TEXT("["), ESearchCase::CaseSensitive, ESearchDir::FromStart, SecIdx + Pattern.Len());
		if (Pos == INDEX_NONE)
		{
			return false;
		}
		const int32 ArrEnd = Json.Find(TEXT("]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Pos);
		if (ArrEnd == INDEX_NONE)
		{
			return false;
		}
		const FString SecBlock = Json.Mid(Pos, ArrEnd - Pos + 1);
		int32 Cur = 0;
		while (true)
		{
			const int32 ObjStart = SecBlock.Find(TEXT("{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Cur);
			if (ObjStart == INDEX_NONE)
			{
				break;
			}
			const int32 ObjEnd = SecBlock.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromStart, ObjStart);
			if (ObjEnd == INDEX_NONE)
			{
				return false;
			}
			const FString Obj = SecBlock.Mid(ObjStart, ObjEnd - ObjStart + 1);

			auto ExtractStr = [&Obj](const FString& Key, FString& OutStr) -> bool
			{
				const FString K = FString::Printf(TEXT("\"%s\":"), *Key);
				const int32 I = Obj.Find(K, ESearchCase::CaseSensitive);
				if (I == INDEX_NONE) return false;
				const int32 Q1 = Obj.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, I + K.Len());
				if (Q1 == INDEX_NONE) return false;
				const int32 Q2 = Obj.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, Q1 + 1);
				if (Q2 == INDEX_NONE) return false;
				OutStr = Obj.Mid(Q1 + 1, Q2 - Q1 - 1);
				return true;
			};

			FString RoleStr, LightStr;
			double StartV = 0.0, EndV = 0.0, GroupV = 0.0, EnergyV = 0.0;
			if (!ExtractStr(TEXT("role"), RoleStr) || !ExtractStr(TEXT("light"), LightStr)
				|| !ExtractJsonNumberField(Obj, TEXT("start"), StartV)
				|| !ExtractJsonNumberField(Obj, TEXT("end"), EndV)
				|| !ExtractJsonNumberField(Obj, TEXT("group"), GroupV)
				|| !ExtractJsonNumberField(Obj, TEXT("energy"), EnergyV))
			{
				return false;
			}
			OutRoles.Add(RoleStr);
			OutLights.Add(LightStr);
			OutStarts.Add(StartV);
			OutEnds.Add(EndV);
			OutGroups.Add(FMath::RoundToInt(GroupV));
			OutEnergies.Add(EnergyV);
			OutFinals.Add(Obj.Contains(TEXT("\"final\": true"), ESearchCase::CaseSensitive)
				|| Obj.Contains(TEXT("\"final\":true"), ESearchCase::CaseSensitive));
			Cur = ObjEnd + 1;
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FS2CSongMapVectorTest,
	"Song2Concert.Analysis.SongMapVectors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FS2CSongMapVectorTest::RunTest(const FString& Parameters)
{
	// 1) LIGHT mapping table check (songmap.js:758)
	TestEqual(TEXT("LIGHT intro"), US2CSongMapLibrary::GetLightStateForRole(TEXT("intro")), FString(TEXT("break")));
	TestEqual(TEXT("LIGHT verse"), US2CSongMapLibrary::GetLightStateForRole(TEXT("verse")), FString(TEXT("verse")));
	TestEqual(TEXT("LIGHT pre"), US2CSongMapLibrary::GetLightStateForRole(TEXT("pre")), FString(TEXT("pre")));
	TestEqual(TEXT("LIGHT chorus"), US2CSongMapLibrary::GetLightStateForRole(TEXT("chorus")), FString(TEXT("chorus")));
	TestEqual(TEXT("LIGHT bridge"), US2CSongMapLibrary::GetLightStateForRole(TEXT("bridge")), FString(TEXT("chorus")));
	TestEqual(TEXT("LIGHT solo"), US2CSongMapLibrary::GetLightStateForRole(TEXT("solo")), FString(TEXT("chorus")));
	TestEqual(TEXT("LIGHT outro"), US2CSongMapLibrary::GetLightStateForRole(TEXT("outro")), FString(TEXT("break")));
	TestEqual(TEXT("LIGHT map size"), US2CSongMapLibrary::GetLightRoleMapping().Num(), 11);

	// 2) Short/silence fallback check (songmap.js:768)
	{
		TArray<float> TinyPcm;
		TinyPcm.SetNumZeroed(4096);
		FS2CSongMap ShortMap;
		US2CSongMapLibrary::AnalyzeSong(TinyPcm, 22050, ShortMap);
		TestEqual(TEXT("Short Bpm == 0"), ShortMap.Bpm, 0.0f);
		TestEqual(TEXT("Short Beats empty"), ShortMap.Beats.Num(), 0);
		TestEqual(TEXT("Short Sections count == 1"), ShortMap.Sections.Num(), 1);
		if (ShortMap.Sections.Num() == 1)
		{
			TestEqual(TEXT("Short Section Kind"), ShortMap.Sections[0].Kind, FString(TEXT("verse")));
			TestFalse(TEXT("Short Section omits bar range"), ShortMap.Sections[0].bHasBarRange);
		}
		TestEqual(TEXT("Short Peaks == 1024"), ShortMap.Peaks.Num(), 1024);
	}

	// 3) Vector 01 & Vector 03 end-to-end check inside UE5 module
	const FString VecDir = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("docs"), TEXT("ue5"), TEXT("analysis"), TEXT("vectors")));

	const TArray<FString> VectorsToCheck = {
		TEXT("01_120bpm_kick_snare"),
		TEXT("03_pop_structure_sections")
	};

	for (const FString& Name : VectorsToCheck)
	{
		const FString RawPath = FPaths::Combine(VecDir, Name + TEXT(".raw"));
		const FString JsonPath = FPaths::Combine(VecDir, Name + TEXT(".json"));

		TArray<float> Mono;
		FString JsonText;
		if (!LoadRawFloat32File(RawPath, Mono))
		{
			AddError(FString::Printf(TEXT("Failed to load raw vector: %s"), *RawPath));
			return false;
		}
		if (!FFileHelper::LoadFileToString(JsonText, *JsonPath))
		{
			AddError(FString::Printf(TEXT("Failed to load json vector: %s"), *JsonPath));
			return false;
		}

		double RefBpm = 0.0;
		TArray<double> RefBeats, RefDownbeats, RefKicks, RefEnergy, RefPeaks;
		TestTrue(TEXT("Parse bpm"), ExtractJsonNumberField(JsonText, TEXT("bpm"), RefBpm));
		TestTrue(TEXT("Parse beats"), ExtractJsonNumberArray(JsonText, TEXT("beats"), RefBeats));
		TestTrue(TEXT("Parse downbeats"), ExtractJsonNumberArray(JsonText, TEXT("downbeats"), RefDownbeats));
		TestTrue(TEXT("Parse kicks"), ExtractJsonNumberArray(JsonText, TEXT("kicks"), RefKicks));
		TestTrue(TEXT("Parse energy"), ExtractJsonNumberArray(JsonText, TEXT("energy"), RefEnergy));
		TestTrue(TEXT("Parse peaks"), ExtractJsonNumberArray(JsonText, TEXT("peaks"), RefPeaks));

		FS2CSongMap UeMap;
		US2CSongMapLibrary::AnalyzeSong(Mono, 22050, UeMap);

		TestEqual(*FString::Printf(TEXT("%s Bpm"), *Name), static_cast<double>(UeMap.Bpm), RefBpm, 1e-3);
		TestEqual(*FString::Printf(TEXT("%s Beats count"), *Name), UeMap.Beats.Num(), RefBeats.Num());
		TestEqual(*FString::Printf(TEXT("%s Downbeats count"), *Name), UeMap.Downbeats.Num(), RefDownbeats.Num());
		TestEqual(*FString::Printf(TEXT("%s Kicks count"), *Name), UeMap.Kicks.Num(), RefKicks.Num());
		TestEqual(*FString::Printf(TEXT("%s Energy count"), *Name), UeMap.Energy.Num(), RefEnergy.Num());
		TestEqual(*FString::Printf(TEXT("%s Peaks count"), *Name), UeMap.Peaks.Num(), RefPeaks.Num());

		double MaxBeatDiff = 0.0;
		for (int32 i = 0; i < FMath::Min(UeMap.Beats.Num(), RefBeats.Num()); ++i)
		{
			MaxBeatDiff = FMath::Max(MaxBeatDiff, FMath::Abs(static_cast<double>(UeMap.Beats[i]) - RefBeats[i]));
		}
		TestTrue(*FString::Printf(TEXT("%s Beats <= 1ms (actual %.4f ms)"), *Name, MaxBeatDiff * 1000.0), MaxBeatDiff <= 0.001);

		double MaxDownDiff = 0.0;
		for (int32 i = 0; i < FMath::Min(UeMap.Downbeats.Num(), RefDownbeats.Num()); ++i)
		{
			MaxDownDiff = FMath::Max(MaxDownDiff, FMath::Abs(static_cast<double>(UeMap.Downbeats[i]) - RefDownbeats[i]));
		}
		TestTrue(*FString::Printf(TEXT("%s Downbeats <= 1ms (actual %.4f ms)"), *Name, MaxDownDiff * 1000.0), MaxDownDiff <= 0.001);

		double MaxKickDiff = 0.0;
		for (int32 i = 0; i < FMath::Min(UeMap.Kicks.Num(), RefKicks.Num()); ++i)
		{
			MaxKickDiff = FMath::Max(MaxKickDiff, FMath::Abs(static_cast<double>(UeMap.Kicks[i]) - RefKicks[i]));
		}
		TestTrue(*FString::Printf(TEXT("%s Kicks <= 1ms (actual %.4f ms)"), *Name, MaxKickDiff * 1000.0), MaxKickDiff <= 0.001);

		double MaxEnergyDiff = 0.0;
		for (int32 i = 0; i < FMath::Min(UeMap.Energy.Num(), RefEnergy.Num()); ++i)
		{
			MaxEnergyDiff = FMath::Max(MaxEnergyDiff, FMath::Abs(static_cast<double>(UeMap.Energy[i]) - RefEnergy[i]));
		}
		TestTrue(*FString::Printf(TEXT("%s Energy <= 1e-3 (actual %.6f)"), *Name, MaxEnergyDiff), MaxEnergyDiff <= 1e-3);

		double MaxPeaksDiff = 0.0;
		for (int32 i = 0; i < FMath::Min(UeMap.Peaks.Num(), RefPeaks.Num()); ++i)
		{
			MaxPeaksDiff = FMath::Max(MaxPeaksDiff, FMath::Abs(static_cast<double>(UeMap.Peaks[i]) - RefPeaks[i]));
		}
		TestTrue(*FString::Printf(TEXT("%s Peaks <= 1e-5 (actual %.8f)"), *Name, MaxPeaksDiff), MaxPeaksDiff <= 1e-5);

		TArray<FString> RefRoles, RefLights;
		TArray<double> RefStarts, RefEnds, RefSecEnergies;
		TArray<int32> RefGroups;
		TArray<bool> RefFinals;
		TestTrue(TEXT("Parse sections"), ExtractJsonSectionSummary(
			JsonText, RefRoles, RefLights, RefStarts, RefEnds, RefGroups, RefSecEnergies, RefFinals));
		TestEqual(*FString::Printf(TEXT("%s Sections count"), *Name), UeMap.Sections.Num(), RefRoles.Num());
		for (int32 s = 0; s < FMath::Min(UeMap.Sections.Num(), RefRoles.Num()); ++s)
		{
			const FS2CSongSection& Sec = UeMap.Sections[s];
			TestEqual(*FString::Printf(TEXT("%s Sec[%d] Kind"), *Name, s), Sec.Kind, RefRoles[s]);
			TestEqual(*FString::Printf(TEXT("%s Sec[%d] Light"), *Name, s), Sec.Light, RefLights[s]);
			TestEqual(*FString::Printf(TEXT("%s Sec[%d] Group"), *Name, s), Sec.Group, RefGroups[s]);
			TestEqual(*FString::Printf(TEXT("%s Sec[%d] bFinal"), *Name, s), Sec.bFinal, RefFinals[s]);
			TestEqual(*FString::Printf(TEXT("%s Sec[%d] Start"), *Name, s), static_cast<double>(Sec.Start), RefStarts[s], 0.001);
			TestEqual(*FString::Printf(TEXT("%s Sec[%d] End"), *Name, s), static_cast<double>(Sec.End), RefEnds[s], 0.001);
			TestEqual(*FString::Printf(TEXT("%s Sec[%d] Energy"), *Name, s), static_cast<double>(Sec.Energy), RefSecEnergies[s], 1e-3);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
