#include "Show/S2CPalette.h"

#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Show/S2CScreenArt.h"

#if WITH_DEV_AUTOMATION_TESTS

// docs/ue5/palette: test sleeves and the palettes the web's own extractPalette gives them
// (docs/ue5/export-palette-vectors.mjs).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FS2CPaletteTest, "Song2Concert.Show.Palette",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FS2CPaletteTest::RunTest(const FString&)
{
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("../docs/ue5/palette"));
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *(Dir / TEXT("expected.json"))))
	{
		AddError(FString::Printf(TEXT("missing %s/expected.json"), *Dir));
		return false;
	}
	TSharedPtr<FJsonObject> Expected;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Expected) || !Expected) { AddError(TEXT("bad expected.json")); return false; }
	for (const auto& [Key, Value] : Expected->Values)
	{
		const FString Name(*Key);
		const TSharedPtr<FJsonObject> E = Value->AsObject();
		S2C::FSleeve Sleeve;
		if (!TestTrue(Name + TEXT(" sleeve"), S2C::LoadSleeveFile(Dir / (Name + TEXT(".png")), Sleeve))) continue;
		const S2C::FPalette P = S2C::ExtractPalette(Sleeve);
		TestEqual(Name + TEXT(" kind"), P.Kind, E->GetStringField(TEXT("kind")));
		// flat blocks downscale the same in any filter; the gradient's edge pixels do not quite
		const float Tol = Name == TEXT("gradient") ? .05f : .01f;
		const TPair<const TCHAR*, FLinearColor> Got[] = { { TEXT("a"), P.A }, { TEXT("b"), P.B }, { TEXT("c"), P.C }, { TEXT("d"), P.D } };
		for (const auto& [Field, C] : Got)
		{
			const TCHAR* Key2 = Field;
			const TArray<TSharedPtr<FJsonValue>>& W = E->GetArrayField(Key2);
			const float Err = FMath::Max3(FMath::Abs(C.R - float(W[0]->AsNumber())), FMath::Abs(C.G - float(W[1]->AsNumber())), FMath::Abs(C.B - float(W[2]->AsNumber())));
			AddInfo(FString::Printf(TEXT("%s.%s UE (%.4f %.4f %.4f) web (%.4f %.4f %.4f) max error %.4f"), *Name, Key2, C.R, C.G, C.B,
				W[0]->AsNumber(), W[1]->AsNumber(), W[2]->AsNumber(), Err));
			TestTrue(FString::Printf(TEXT("%s.%s within %.2f"), *Name, Key2, Tol), Err <= Tol);
		}
	}
	return true;
}

#endif
