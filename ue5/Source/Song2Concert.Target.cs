using UnrealBuildTool;
using System.Collections.Generic;

public class Song2ConcertTarget : TargetRules
{
	public Song2ConcertTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V7;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
		ExtraModuleNames.Add("Song2Concert");
	}
}