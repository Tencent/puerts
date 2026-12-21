/*
 * Tencent is pleased to support the open source community by making Puerts available.
 * Copyright (C) 2020 Tencent.  All rights reserved.
 * Puerts is licensed under the BSD 3-Clause License, except for the third-party components listed in the file 'LICENSE' which may
 * be subject to their corresponding license terms. This file is subject to the terms and conditions defined in file 'LICENSE',
 * which is part of this source code package.
 */

using UnrealBuildTool;
using System.IO;

// The browser/host JavaScript backend for UE Wasm: implements pesapi on top of the browser's own JIT JavaScript engine via an
// Emscripten JS library (--js-library), running on the same pthread Web Worker as the UE GameThread.
public class PapiWasm : ModuleRules
{
    public PapiWasm(ReadOnlyTargetRules Target) : base(Target)
    {
#if UE_5_6_OR_LATER
        CppCompileWarningSettings.ShadowVariableWarningLevel = WarningLevel.Warning;
        CppCompileWarningSettings.UndefinedIdentifierWarningLevel = WarningLevel.Off;
#else
        ShadowVariableWarningLevel = WarningLevel.Warning;
        bEnableUndefinedIdentifierWarnings = false;
#endif

        PublicDependencyModuleNames.AddRange(new string[]
        {
            "Core", "CoreUObject", "Engine", "ScriptEnv"
        });

        PrivateIncludePaths.Add(Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "ScriptEnv", "Private")));

        bEnableExceptions = true;

        if (Target.Platform.ToString() == "Wasm")
        {
            string JsLibraryPath = Path.Combine(ModuleDirectory, "Private", "js", "papi_wasm.js").Replace('\\', '/');
            string PortPath = Path.Combine(ModuleDirectory, "Private", "js", "papi_wasm.port.py").Replace('\\', '/');
            PublicSystemLibraries.Add($"--js-library={JsLibraryPath}");
            PublicSystemLibraries.Add($"--use-port={PortPath}");
            PublicSystemLibraries.Add("-sDEFAULT_LIBRARY_FUNCS_TO_INCLUDE=$PapiWasm");
        }
    }
}
