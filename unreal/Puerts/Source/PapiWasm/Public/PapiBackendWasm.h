/*
 * Tencent is pleased to support the open source community by making Puerts available.
 * Copyright (C) 2020 Tencent.  All rights reserved.
 * Puerts is licensed under the BSD 3-Clause License, except for the third-party components listed in the file 'LICENSE' which may
 * be subject to their corresponding license terms. This file is subject to the terms and conditions defined in file 'LICENSE',
 * which is part of this source code package.
 */

#pragma once

#include "PapiBackendJs.h"
#include "NamespaceDef.h"
#include <memory>

namespace PUERTS_NAMESPACE
{
namespace wasmimpl
{
struct FPapiWasmContext;
}

// The browser/host JavaScript backend for UE Wasm: executes JS/TS directly on the browser's JIT engine in the GameThread Worker.
class PAPIWASM_API FPapiBackendWasm : public FPapiBackendJs
{
public:
    explicit FPapiBackendWasm(const FPapiBackendParams& InParams);

    static std::unique_ptr<IPapiBackend> Create(const FPapiBackendParams& InParams);

    virtual ~FPapiBackendWasm() override;

    virtual int GetApiVersion() override;

    virtual struct pesapi_ffi* GetApi() override;

    virtual pesapi_env_ref CreateEnvRef() override;

    virtual void DestroyEnvRef(pesapi_env_ref EnvRef) override;

    virtual void RegisterBuiltinModule(pesapi_env Env, const char* Name, pesapi_value Exports) override;

    virtual void LowMemoryNotification() override;

    virtual bool IdleNotificationDeadline(double DeadlineInSeconds) override;

    virtual void RequestMinorGarbageCollectionForTesting() override;

    virtual void RequestFullGarbageCollectionForTesting() override;

    virtual FString GetStatisticsLog() override;

    virtual FString CurrentStackTrace() override;

    virtual ScriptClassRegistry* GetRegistry() override;

    // Drains FinalizationRegistry cleanups queued by the host JS GC on the current thread.
    static void DrainPendingFinalizers();

protected:
    virtual void StartRuntime(pesapi_env Env) override;

    virtual void StopRuntime() override;

    virtual pesapi_value ImportModule(pesapi_env Env, const char* Specifier, const char* Referrer) override;

    virtual pesapi_value GetBuiltinModule(pesapi_env Env, const char* Name) override;

    virtual void SetModuleHooks(pesapi_env Env, pesapi_value Require, pesapi_value Resolve) override;

    virtual pesapi_value CompileCjs(pesapi_env Env, pesapi_value Content, const char* DebugPath, const char* Path) override;

    virtual void SetPromiseRejectHandler(pesapi_env Env, pesapi_value Handler) override;

private:
    FPapiBackendParams Params;

    wasmimpl::FPapiWasmContext* Context = nullptr;
};
}    // namespace PUERTS_NAMESPACE
