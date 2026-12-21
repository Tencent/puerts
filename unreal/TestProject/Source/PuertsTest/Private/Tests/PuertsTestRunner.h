#pragma once

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include <functional>

#ifndef PUERTS_TEST_WITH_V8
#define PUERTS_TEST_WITH_V8 1
#endif

#ifndef PUERTS_TEST_WITH_WASM
#define PUERTS_TEST_WITH_WASM 0
#endif

#ifndef PUERTS_TEST_WITH_PYTHON
#define PUERTS_TEST_WITH_PYTHON 1
#endif

class UPuertsTestReporter;

namespace PuertsTest
{
// the script backend a test runs with, every functional test is registered once for each
enum class EBackend
{
    V8,
    Quickjs,
    // browser/host js (PapiWasm), runs on UE Wasm
    Wasm,
    // lua (PapiLua), runs the lua test modules (Content/JavaScript/tests/lua/*.lua) only
    Lua,
    // python (PapiPython), runs the python test modules (Content/JavaScript/tests/python/*.py) only
    Python
};

const TCHAR* BackendName(EBackend Backend);

// Runs a JS test module (Content/JavaScript/<Module>.js) in a fresh FScriptEnv of the backend.
// On PapiWasm with multi-step scripts (StepCount > 1), steps after step 0 are advanced asynchronously via UE Latent
// Automation Commands so the GameThread Worker yields to the browser event loop between steps (letting V8 microtasks,
// timers, WeakRef clearing and FinalizationRegistry callbacks execute naturally).
// Optional OnDone callback runs after the env is destroyed and before Reporter->RemoveFromRoot() whenFinish=true.
UPuertsTestReporter* RunScript(FAutomationTestBase& Test, EBackend Backend, const FString& Module, const FString& BaselineName,
    bool bJsEnv = false, std::function<void(UPuertsTestReporter*)> OnDone = nullptr);

void CollectAllGarbage();
}    // namespace PuertsTest
