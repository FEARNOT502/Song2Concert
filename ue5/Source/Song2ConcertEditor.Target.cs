using UnrealBuildTool;
using System.Collections.Generic;

public class Song2ConcertEditorTarget : TargetRules
{
	public Song2ConcertEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V7;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
		ExtraModuleNames.Add("Song2Concert");
	}
}