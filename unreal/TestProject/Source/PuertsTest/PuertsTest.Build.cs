using UnrealBuildTool;

public class PuertsTest : ModuleRules
{
    public PuertsTest(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        bEnableExceptions = true;

        bool bIsWasm = Target.Platform.ToString() == "Wasm";
        bool bWithV8 = !bIsWasm;
        bool bWithWasm = bIsWasm;
        bool bWithPython = !bIsWasm &&
            (Target.Platform == UnrealTargetPlatform.Win64 || Target.Platform == UnrealTargetPlatform.Mac || Target.Platform == UnrealTargetPlatform.Linux);

        PublicDefinitions.Add("PUERTS_TEST_WITH_V8=" + (bWithV8 ? "1" : "0"));
        PublicDefinitions.Add("PUERTS_TEST_WITH_WASM=" + (bWithWasm ? "1" : "0"));
        PublicDefinitions.Add("PUERTS_TEST_WITH_PYTHON=" + (bWithPython ? "1" : "0"));

        PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "ScriptEnv", "PapiQuickjs", "PapiLua" });
        if (bWithWasm)
        {
            PublicDependencyModuleNames.Add("PapiWasm");
        }
        if (bWithV8)
        {
            PublicDependencyModuleNames.AddRange(new string[] { "JsEnv", "PapiV8" });
        }
        if (bWithPython)
        {
            PublicDependencyModuleNames.Add("PapiPython");
        }
        PrivateDependencyModuleNames.AddRange(new string[] { "Json" });

        if (Target.bBuildEditor)
        {
            // PuertsTestBlueprintUtils: creates, changes and compiles blueprints and user defined structs
            PrivateDependencyModuleNames.AddRange(new string[] { "UnrealEd", "BlueprintGraph", "KismetCompiler" });
        }
    }
}
