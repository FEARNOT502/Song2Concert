using UnrealBuildTool;
using System.IO;

// Owned by Claude Code. Audio/ (Codex), Analysis/ (Antigravity) and Show/ (Claude Code) share this module;
// ask for new dependencies instead of editing this file.
public class Song2Concert : ModuleRules
{
	public Song2Concert(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		CppStandard = CppStandardVersion.Cpp20;
		// each file on its own: unity blobs put Audio/'s file-scope names next to one another (C4459 as errors)
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput",
			"AudioMixer", "AudioExtensions", "SignalProcessing", "Synthesis",
		});
		PrivateDependencyModuleNames.AddRange(new string[] {
			"ApplicationCore", "Slate", "SlateCore", "UMG", "Niagara", "RenderCore", "ImageWrapper", "Json",
		});

		// Header-only third-party code (dr_libs) lives in Source/ThirdParty, outside this module.
		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "..", "ThirdParty"));

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicSystemLibraries.AddRange(new string[] { "Ole32.lib", "Shell32.lib", "runtimeobject.lib" });   // runtimeobject: the Windows media controls (App/S2CMediaControls)
			// the engine's libFLAC (encoder): EXPORT FLAC (Audio/S2CFlacExport). Linked by hand rather than as the libFLAC
			// module: its include folder has an assert.h that would hide the system one from every file here (dr_flac)
			string Flac = Path.Combine(EngineDirectory, "Source", "ThirdParty", "libFLAC", "flac-1.4.3");
			PrivateIncludePaths.Add(Flac);   // "include/stream_encoder.h"
			PrivateDefinitions.Add("FLAC__NO_DLL=1");
			PublicAdditionalLibraries.Add(Path.Combine(Flac, "lib", "Win64", "Release", "FLAC.lib"));
		}
	}
}