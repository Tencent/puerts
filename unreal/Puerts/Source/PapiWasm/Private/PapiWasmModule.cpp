/*
 * Tencent is pleased to support the open source community by making Puerts available.
 * Copyright (C) 2020 Tencent.  All rights reserved.
 * Puerts is licensed under the BSD 3-Clause License, except for the third-party components listed in the file 'LICENSE' which may
 * be subject to their corresponding license terms. This file is subject to the terms and conditions defined in file 'LICENSE',
 * which is part of this source code package.
 */

#include "PapiWasmModule.h"
#include "ScriptEnvModule.h"
#include "JSClassRegister.h"
#include "PesapiWasmImpl.h"

class FPapiWasmModule : public IPapiWasmModule
{
    void StartupModule() override;
    void ShutdownModule() override;

    bool OwnsFFI = false;
};

IMPLEMENT_MODULE(FPapiWasmModule, PapiWasm)

void FPapiWasmModule::StartupModule()
{
    if (!PUERTS_NAMESPACE::GetPesapiFFI())
    {
        PUERTS_NAMESPACE::SetPesapiFFI(&PUERTS_NAMESPACE::wasmimpl::g_pesapi_ffi);
        OwnsFFI = true;
    }
}

void FPapiWasmModule::ShutdownModule()
{
    if (OwnsFFI)
    {
        if (IScriptEnvModule* ScriptEnvModule = FModuleManager::GetModulePtr<IScriptEnvModule>("ScriptEnv"))
        {
            ScriptEnvModule->ReleaseGlobalCaches();
        }
        PUERTS_NAMESPACE::SetPesapiFFI(nullptr);
        OwnsFFI = false;
    }
}
