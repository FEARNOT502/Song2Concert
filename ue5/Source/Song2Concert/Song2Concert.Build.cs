using UnrealBuildTool;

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
			PublicSystemLibraries.AddRange(new string[] { "Ole32.lib", "Shell32.lib" });
		}
	}
}