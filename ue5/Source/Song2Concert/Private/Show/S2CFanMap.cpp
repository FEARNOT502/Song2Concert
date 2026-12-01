#include "Show/S2CFanMap.h"

#include "App/S2CVenues.h"
#include "CanvasItem.h"
#include "Components/SceneCaptureComponent2D.h"
#include "TextureResource.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Canvas.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Show/S2CScreenArt.h"

DEFINE_LOG_CATEGORY_STATIC(LogS2CFanMap, Log, All);

namespace
{
	constexpr int32 Width = 1024, Height = 768;   // foh-screens.js: [1024, 768] on a high-quality machine
	constexpr float Near = 2800.f;                 // foh-screens.js NEAR: 28 m from the desk
	constexpr double Hz = 10.0;
	constexpr double Overhead = 300000.0;          // 3 km up: a narrow lens, nearly a plan (the top tier 1 % larger)
	const FLinearColor Outline = FLinearColor::FromSRGBColor(FColor(0x8a, 0xa0, 0xc4));
}

bool S2C::FFanMap::Init(AActor* Owner)
{
	UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	if (!World) return false;
	AActor* Sticks = nullptr;
	TArray<TPair<UStaticMeshComponent*, int32>> Monitors;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->ActorHasTag(TEXT("S2C.Sticks"))) Sticks = *It;
		TArray<UStaticMeshComponent*> Meshes;
		It->GetComponents(Meshes);
		// the GLB's material name survives as the mesh's slot name (the import renamed the material itself)
		for (UStaticMeshComponent* M : Meshes)
		{
			const TArray<FName> Slots = M->GetMaterialSlotNames();
			for (int32 I = 0; I < Slots.Num(); ++I)
				if (Slots[I].ToString().Contains(TEXT("Fan_map_display"))) Monitors.Add({ M, I });
		}
	}
	UMaterialInterface* Led = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Porting/Materials/M_S2C_LedScreen.M_S2C_LedScreen"));
	if (!Sticks || Monitors.IsEmpty() || !Led)
	{
		UE_LOG(LogS2CFanMap, Warning, TEXT("FanMap: sticks %s, monitors %d, LED material %s"), Sticks ? TEXT("found") : TEXT("missing"), Monitors.Num(), Led ? TEXT("found") : TEXT("missing"));
		return false;
	}

	// the stage's outline (DomeBlockMap data: the decks in app metres, x and z)
	FString Text;
	TSharedPtr<FJsonObject> O;
	if (FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("NonAssets/Venues/dome-block-map.json")))
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), O) && O)
	{
		for (const TSharedPtr<FJsonValue>& Deck : O->GetArrayField(TEXT("decks")))
		{
			TArray<FVector>& Ring = Decks.AddDefaulted_GetRef();
			for (const TSharedPtr<FJsonValue>& P : Deck->AsArray())
				Ring.Add(FVector(P->AsArray()[0]->AsNumber() * 100.0, P->AsArray()[1]->AsNumber() * 100.0, 260.0));
		}
	}

	// fanMap: the room as the desk sees it, the way from the console to the stage at the top (a 360 desk looks the
	// other way from a GENERAL one); the box round the sticks and the stage in that frame, 4 % to spare
	FVector2D Ahead(S2C::FVenueCatalog::Get().StageTargetUE() - S2C::FVenueCatalog::Get().FohEyeUE());
	if (!Ahead.Normalize()) Ahead = FVector2D(0, -1);
	const FRotator Rot(-90.f, float(FMath::RadiansToDegrees(FMath::Atan2(Ahead.Y, Ahead.X))), 0.f);   // looking down, up = Ahead
	Right = FRotationMatrix(Rot).GetScaledAxis(EAxis::Y);
	Up = FRotationMatrix(Rot).GetScaledAxis(EAxis::Z);
	FBox Box = Sticks->GetComponentsBoundingBox(true);
	for (const TArray<FVector>& Ring : Decks) for (const FVector& P : Ring) Box += P;
	const FVector C = Box.GetCenter();
	double ExtR = 0, ExtU = 0;   // the box's half extents along the picture's right and up
	for (const double Sx : { -1.0, 1.0 }) for (const double Sy : { -1.0, 1.0 })
	{
		const FVector Corner(Box.GetExtent().X * Sx, Box.GetExtent().Y * Sy, 0);
		ExtR = FMath::Max(ExtR, FMath::Abs(FVector::DotProduct(Corner, Right)));
		ExtU = FMath::Max(ExtU, FMath::Abs(FVector::DotProduct(Corner, Up)));
	}
	const double HalfH = FMath::Max(ExtU, ExtR / Aspect) * 1.04, HalfW = HalfH * Aspect;
	Eye = FVector(C.X, C.Y, Overhead);
	TanHalf = float(HalfW / Overhead);

	UTextureRenderTarget2D* RT = S2C::MakeScreenTarget(Owner, Aspect, Width);
	UTextureRenderTarget2D* ShotRT = S2C::MakeScreenTarget(Owner, Aspect, Width);
	RT->ClearColor = FLinearColor::FromSRGBColor(FColor(0x05, 0x07, 0x0b));
	USceneCaptureComponent2D* Cap = NewObject<USceneCaptureComponent2D>(Owner, TEXT("S2CFanMapCapture"));
	Cap->bCaptureEveryFrame = false;
	Cap->bCaptureOnMovement = false;
	Cap->bAlwaysPersistRenderingState = true;
	Cap->ProjectionType = ECameraProjectionMode::Perspective;
	Cap->FOVAngle = FMath::RadiansToDegrees(2.f * FMath::Atan(TanHalf));
	Cap->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	Cap->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	Cap->ShowOnlyActors.Add(Sticks);
	Cap->TextureTarget = ShotRT;
	Cap->ShowFlags.SetFog(false);
	Cap->ShowFlags.SetVolumetricFog(false);
	Cap->ShowFlags.SetAtmosphere(false);
	Cap->ShowFlags.SetBloom(false);
	Cap->ShowFlags.SetMotionBlur(false);
	Cap->ShowFlags.SetTemporalAA(false);
	Cap->ShowFlags.SetAntiAliasing(false);
	Cap->ShowFlags.SetEyeAdaptation(false);
	// the show's own exposure at its darkest (Show_PostProcess: brightness 1..4), without the scene's bloom
	Cap->PostProcessSettings.bOverride_AutoExposureMinBrightness = true;
	Cap->PostProcessSettings.AutoExposureMinBrightness = 1.f;
	Cap->PostProcessSettings.bOverride_AutoExposureMaxBrightness = true;
	Cap->PostProcessSettings.AutoExposureMaxBrightness = 1.f;
	Cap->PostProcessSettings.bOverride_BloomIntensity = true;
	Cap->PostProcessSettings.BloomIntensity = 0.f;
	Cap->PostProcessBlendWeight = 1.f;
	Cap->SetWorldLocationAndRotation(Eye, Rot);
	Cap->RegisterComponentWithWorld(World);
	Capture = Cap;
	Target = RT;
	Shot = ShotRT;

	// the monitor face: the LED material with a pitch far finer than the screen's pixels (an LCD, not a wall)
	FBox ScreenBox(ForceInit);
	for (const auto& [Mesh, Index] : Monitors)
	{
		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Led, Mesh);
		Mid->SetTextureParameterValue(TEXT("Art"), RT);
		Mid->SetVectorParameterValue(TEXT("Pix"), FLinearColor(Width * 4.f, Height * 4.f, 0, 0));
		Mid->SetScalarParameterValue(TEXT("Bright"), 1.f);
		Mesh->SetMaterial(Index, Mid);
		Faces.Add(Mid);
		ScreenBox += Mesh->Bounds.GetBox();
	}
	Screen = ScreenBox.GetCenter();
	UE_LOG(LogS2CFanMap, Log, TEXT("FanMap: %d monitor face(s) at %s; plan %.0f x %.0f m round %s, lens %.2f deg"), Monitors.Num(), *Screen.ToString(),
		HalfW * 2 / 100, HalfH * 2 / 100, *C.ToString(), Cap->FOVAngle);
	return true;
}

// The capture, turned upside down onto the monitor's picture (the GLB face's v runs the other way in UE), and
// the stage's outline over it
void S2C::FFanMap::Present()
{
	UTextureRenderTarget2D* RT = Target.Get();
	UTextureRenderTarget2D* ShotRT = Shot.Get();
	UWorld* World = Capture.IsValid() ? Capture->GetWorld() : nullptr;
	if (!RT || !ShotRT || !World) return;
	UCanvas* Canvas = nullptr;
	FVector2D Size;
	FDrawToRenderTargetContext Ctx;
	UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(World, RT, Canvas, Size, Ctx);
	if (Canvas)
	{
		FCanvasTileItem Copy(FVector2D::ZeroVector, ShotRT->GetResource(), Size, FVector2D(0, 1), FVector2D(1, 0), FLinearColor::White);
		Copy.BlendMode = SE_BLEND_Opaque;
		Canvas->DrawItem(Copy);
		auto ToPixel = [&](const FVector& P)
		{
			const FVector D = P - Eye;
			const double Depth = -D.Z;
			const double X = FVector::DotProduct(D, Right) / (Depth * TanHalf), Y = FVector::DotProduct(D, Up) / (Depth * TanHalf / Aspect);
			return FVector2D((X + 1) * .5 * Size.X, (1 + Y) * .5 * Size.Y);   // (upside down, as the copy)
		};
		// the stage's outline is not drawn (the user: the fan lights alone read better); the decks still frame the map
		(void)ToPixel;
	}
	UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(World, Ctx);
	// the target's mips (bAutoGenerateMips, as S2C::DrawScreen): the canvas draws mip 0 alone, and the monitor seen
	// from the desk samples the smaller ones, which stayed black
	RT->UpdateResourceImmediate(false);
}

void S2C::FFanMap::Update(double Time, const FVector& Camera)
{
	USceneCaptureComponent2D* Cap = Capture.Get();
	if (!Cap || FVector::Dist(Camera, Screen) > Near || Time - Last < 1.0 / Hz) return;
	Last = Time;
	Cap->CaptureScene();
	Present();
	// -S2CScreenDump=<dir>: the map as the monitor shows it, once it has settled (with the LED walls' dumps)
	static FString Dump = [] { FString D; FParse::Value(FCommandLine::Get(), TEXT("S2CScreenDump="), D); return D; }();
	if (!Dump.IsEmpty() && ++Captures == 20 && Target.IsValid())
		UKismetRenderingLibrary::ExportRenderTarget(Cap->GetWorld(), Target.Get(), Dump, TEXT("fanmap.png"));
}
