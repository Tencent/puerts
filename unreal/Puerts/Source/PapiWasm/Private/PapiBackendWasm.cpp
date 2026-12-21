/*
 * Tencent is pleased to support the open source community by making Puerts available.
 * Copyright (C) 2020 Tencent.  All rights reserved.
 * Puerts is licensed under the BSD 3-Clause License, except for the third-party components listed in the file 'LICENSE' which may
 * be subject to their corresponding license terms. This file is subject to the terms and conditions defined in file 'LICENSE',
 * which is part of this source code package.
 */

#include "PapiBackendWasm.h"
#include "PesapiWasmImpl.h"
#include "WasmJsBridge.h"
#include <atomic>
#include <cstdlib>
#include <cstring>

#if defined(__EMSCRIPTEN__)
#include <emscripten/proxying.h>
#include <emscripten/threading.h>
#endif

namespace PUERTS_NAMESPACE
{
namespace
{
std::atomic<int32_t> GNextWasmEnvId{1};

struct FWorkerSpawnArgs
{
    int32_t EnvId;
    void* CtxPtr;
    void* ChannelPtr;
};

void SpawnJsWorkerSync(int32_t EnvId, void* CtxPtr, wasmimpl::FSharedChannel* Channel)
{
#if defined(__EMSCRIPTEN__)
    FWorkerSpawnArgs Args{EnvId, CtxPtr, Channel};
    if (emscripten_is_main_runtime_thread())
    {
        papi_wasm_main_spawn_worker(Args.EnvId, Args.CtxPtr, Args.ChannelPtr);
    }
    else
    {
        emscripten_proxy_sync(
            emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
            [](void* Raw)
            {
                auto* A = static_cast<FWorkerSpawnArgs*>(Raw);
                papi_wasm_main_spawn_worker(A->EnvId, A->CtxPtr, A->ChannelPtr);
            },
            &Args);
    }
    while (__atomic_load_n(&Channel->Turn, __ATOMIC_ACQUIRE) == wasmimpl::TURN_BOOTING)
    {
        emscripten_futex_wait(&Channel->Turn, wasmimpl::TURN_BOOTING, 50.0);
    }
#endif
}

void TerminateJsWorkerSync(int32_t EnvId)
{
#if defined(__EMSCRIPTEN__)
    if (emscripten_is_main_runtime_thread())
    {
        papi_wasm_main_terminate_worker(EnvId);
    }
    else
    {
        int32_t Id = EnvId;
        emscripten_proxy_sync(
            emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
            [](void* Raw) { papi_wasm_main_terminate_worker(*static_cast<int32_t*>(Raw)); }, &Id);
    }
#endif
}
}    // namespace

FPapiBackendWasm::FPapiBackendWasm(const FPapiBackendParams& InParams) : FPapiBackendJs(InParams), Params(InParams)
{
}

FPapiBackendWasm::~FPapiBackendWasm()
{
    check(!Context);
}

std::unique_ptr<IPapiBackend> FPapiBackendWasm::Create(const FPapiBackendParams& InParams)
{
    return std::make_unique<FPapiBackendWasm>(InParams);
}

int FPapiBackendWasm::GetApiVersion()
{
    return PESAPI_VERSION;
}

struct pesapi_ffi* FPapiBackendWasm::GetApi()
{
    return &wasmimpl::g_pesapi_ffi;
}

pesapi_env_ref FPapiBackendWasm::CreateEnvRef()
{
    check(!Context);
    Context = new wasmimpl::FPapiWasmContext();
    Context->EnvId = GNextWasmEnvId.fetch_add(1);
    Context->LoadFile = LoadFile;
    Context->LoadAddon = [this](pesapi_env InEnv, const char* Name) { return LoadAddon(InEnv, Name); };

    void* Mem = malloc(sizeof(wasmimpl::FSharedChannel));
    memset(Mem, 0, sizeof(wasmimpl::FSharedChannel));
    Context->Channel = reinterpret_cast<wasmimpl::FSharedChannel*>(Mem);
    Context->Channel->Turn = wasmimpl::TURN_BOOTING;
    Context->Channel->ArenaTop = wasmimpl::SHARED_CHANNEL_ARENA_OFFSET;

    SpawnJsWorkerSync(Context->EnvId, Context, Context->Channel);

    MainEnvRef = wasmimpl::g_pesapi_ffi.create_env_ref(reinterpret_cast<pesapi_env>(Context));
    return MainEnvRef;
}

void FPapiBackendWasm::DestroyEnvRef(pesapi_env_ref EnvRef)
{
    if (!Context)
    {
        return;
    }
    if (EnvRef)
    {
        wasmimpl::g_pesapi_ffi.release_env_ref(EnvRef);
    }
    MainEnvRef = nullptr;

    // Terminate the dedicated JS Worker first so it never touches Context or Channel while C++ cleans up
    const int32_t EnvId = Context->EnvId;
    wasmimpl::FSharedChannel* Channel = Context->Channel;
    Context->Channel = nullptr;
    TerminateJsWorkerSync(EnvId);

    void* PData = const_cast<void*>(Context->EnvPrivate);
    ScriptClassRegistry* Reg = Context->Registry ? Context->Registry : GetDefaultClassRegistry();
    auto Cache = std::move(Context->NativeCache);
    Context->NativeCache.clear();
    for (auto& KV : Cache)
    {
        for (const auto& Entry : KV.second)
        {
            const JSClassDefinition* Def = FindClassByID(Reg, Entry.TypeId);
            if (Def)
            {
                if (Entry.CallFinalize && Def->Finalize)
                {
                    Def->Finalize(&wasmimpl::g_pesapi_ffi, KV.first, Def->Data, PData);
                }
                if (Def->OnExit)
                {
                    Def->OnExit(KV.first, Def->Data, PData, Entry.UserData);
                }
            }
        }
    }
    Cache.clear();

    auto FuncFinalizers = std::move(Context->FuncFinalizers);
    Context->FuncFinalizers.clear();
    for (wasmimpl::FFuncFinalizeRecord* Rec : FuncFinalizers)
    {
        if (Rec && Rec->Finalize)
        {
            Rec->Finalize(&wasmimpl::g_pesapi_ffi, Rec->Data, PData);
        }
        delete Rec;
    }

    Context->WeakRefs.clear();
    Context->LifeCycle.reset();

    if (Params.OnEnvReleased)
    {
        Params.OnEnvReleased();
    }

    if (Channel)
    {
        free(Channel);
    }
    delete Context;
    Context = nullptr;
}

void FPapiBackendWasm::RegisterBuiltinModule(pesapi_env Env, const char* Name, pesapi_value Exports)
{
    auto* Ctx = reinterpret_cast<wasmimpl::FPapiWasmContext*>(Env);
    wasmimpl::FSharedChannel* Ch = Ctx->Channel;
    const uint32_t SavedTop = Ch->ArenaTop;
    const char* SafeName = Name ? Name : "";
    const size_t Len = strlen(SafeName);
    bool bHeap = false;
    uint8_t* Buf = wasmimpl::AllocInArenaOrHeap(Ch, Len + 1, bHeap);
    memcpy(Buf, SafeName, Len + 1);
    Ch->Args[0] = reinterpret_cast<uintptr_t>(Buf);
    Ch->Args[1] = Len;
    Ch->Val0 =
        Exports ? *reinterpret_cast<const wasmimpl::FJSValue*>(Exports) : wasmimpl::MakeTagValue(wasmimpl::JS_TAG_UNDEFINED, 0);
    wasmimpl::SendJsCommand(Ctx, wasmimpl::CMD_REGISTER_BUILTIN_MODULE);
    if (bHeap)
    {
        free(Buf);
    }
    Ch->ArenaTop = SavedTop;
}

void FPapiBackendWasm::LowMemoryNotification()
{
    if (Context && Context->Channel)
    {
        wasmimpl::SendJsCommand(Context, wasmimpl::CMD_LOW_MEMORY_GC);
    }
}

bool FPapiBackendWasm::IdleNotificationDeadline(double DeadlineInSeconds)
{
    return true;
}

void FPapiBackendWasm::RequestMinorGarbageCollectionForTesting()
{
    LowMemoryNotification();
}

void FPapiBackendWasm::RequestFullGarbageCollectionForTesting()
{
    LowMemoryNotification();
}

void FPapiBackendWasm::DrainPendingFinalizers()
{
}

FString FPapiBackendWasm::GetStatisticsLog()
{
    if (!Context || !Context->Channel)
    {
        return FString();
    }
    wasmimpl::FSharedChannel* Ch = Context->Channel;
    const uint32_t SavedTop = Ch->ArenaTop;
    wasmimpl::SendJsCommand(Context, wasmimpl::CMD_GET_STATS);
    FString Ret;
    if (Ch->Val0.tag == wasmimpl::JS_TAG_STRING && Ch->Val0.u0.ptr)
    {
        Ret = UTF8_TO_TCHAR(static_cast<const char*>(Ch->Val0.u0.ptr));
        wasmimpl::FreeJSValueData(Ch->Val0);
    }
    Ch->ArenaTop = SavedTop;
    return Ret;
}

FString FPapiBackendWasm::CurrentStackTrace()
{
    if (!Context || !Context->Channel)
    {
        return FString();
    }
    wasmimpl::FSharedChannel* Ch = Context->Channel;
    const uint32_t SavedTop = Ch->ArenaTop;
    wasmimpl::SendJsCommand(Context, wasmimpl::CMD_GET_STACK_TRACE);
    FString Ret;
    if (Ch->Val0.tag == wasmimpl::JS_TAG_STRING && Ch->Val0.u0.ptr)
    {
        Ret = UTF8_TO_TCHAR(static_cast<const char*>(Ch->Val0.u0.ptr));
        wasmimpl::FreeJSValueData(Ch->Val0);
    }
    Ch->ArenaTop = SavedTop;
    return Ret;
}

ScriptClassRegistry* FPapiBackendWasm::GetRegistry()
{
    return Context && Context->Registry ? Context->Registry : GetDefaultClassRegistry();
}

static pesapi_value FinishBackendValCommand(wasmimpl::FPapiWasmContext* Ctx, const wasmimpl::FJSValue& RawOut, uint32_t SavedTop)
{
    wasmimpl::FSharedChannel* Ch = Ctx->Channel;
    if (Ch->HasPendingException)
    {
        Ch->ArenaTop = SavedTop;
        wasmimpl::CapturePendingExceptionIfAny(Ctx, Ctx->CurrentScope);
        return nullptr;
    }
    if (RawOut.tag == wasmimpl::JS_TAG_UNINITIALIZED)
    {
        Ch->ArenaTop = SavedTop;
        return nullptr;
    }
    wasmimpl::FJSValue Out = RawOut;
    wasmimpl::MaterializeOwnedJSValue(Out);
    Ch->ArenaTop = SavedTop;
    wasmimpl::FJSValue* Slot = Ctx->CurrentScope ? Ctx->CurrentScope->AllocValue() : nullptr;
    if (!Slot)
    {
        wasmimpl::FreeJSValueData(Out);
        return nullptr;
    }
    *Slot = Out;
    return reinterpret_cast<pesapi_value>(Slot);
}

void FPapiBackendWasm::StartRuntime(pesapi_env Env)
{
    auto* Ctx = reinterpret_cast<wasmimpl::FPapiWasmContext*>(Env);
    wasmimpl::SendJsCommand(Ctx, wasmimpl::CMD_START_RUNTIME);
}

void FPapiBackendWasm::StopRuntime()
{
    if (Context && Context->Channel)
    {
        wasmimpl::SendJsCommand(Context, wasmimpl::CMD_STOP_RUNTIME);
    }
}

pesapi_value FPapiBackendWasm::ImportModule(pesapi_env Env, const char* Specifier, const char* Referrer)
{
    auto* Ctx = reinterpret_cast<wasmimpl::FPapiWasmContext*>(Env);
    wasmimpl::FSharedChannel* Ch = Ctx->Channel;
    const uint32_t SavedTop = Ch->ArenaTop;
    const char* SafeSpec = Specifier ? Specifier : "";
    const char* SafeRef = Referrer ? Referrer : "";
    const size_t SpecLen = strlen(SafeSpec);
    const size_t RefLen = strlen(SafeRef);
    bool bSpecHeap = false;
    bool bRefHeap = false;
    uint8_t* SpecBuf = wasmimpl::AllocInArenaOrHeap(Ch, SpecLen + 1, bSpecHeap);
    uint8_t* RefBuf = wasmimpl::AllocInArenaOrHeap(Ch, RefLen + 1, bRefHeap);
    memcpy(SpecBuf, SafeSpec, SpecLen + 1);
    memcpy(RefBuf, SafeRef, RefLen + 1);

    Ch->Args[0] = reinterpret_cast<uintptr_t>(SpecBuf);
    Ch->Args[1] = SpecLen;
    Ch->Args[2] = reinterpret_cast<uintptr_t>(RefBuf);
    Ch->Args[3] = RefLen;
    wasmimpl::SendJsCommand(Ctx, wasmimpl::CMD_IMPORT_MODULE);
    if (bSpecHeap)
    {
        free(SpecBuf);
    }
    if (bRefHeap)
    {
        free(RefBuf);
    }
    return FinishBackendValCommand(Ctx, Ch->Val0, SavedTop);
}

pesapi_value FPapiBackendWasm::GetBuiltinModule(pesapi_env Env, const char* Name)
{
    auto* Ctx = reinterpret_cast<wasmimpl::FPapiWasmContext*>(Env);
    wasmimpl::FSharedChannel* Ch = Ctx->Channel;
    const uint32_t SavedTop = Ch->ArenaTop;
    const char* SafeName = Name ? Name : "";
    const size_t Len = strlen(SafeName);
    bool bHeap = false;
    uint8_t* Buf = wasmimpl::AllocInArenaOrHeap(Ch, Len + 1, bHeap);
    memcpy(Buf, SafeName, Len + 1);
    Ch->Args[0] = reinterpret_cast<uintptr_t>(Buf);
    Ch->Args[1] = Len;
    wasmimpl::SendJsCommand(Ctx, wasmimpl::CMD_GET_BUILTIN_MODULE);
    if (bHeap)
    {
        free(Buf);
    }
    return FinishBackendValCommand(Ctx, Ch->Val0, SavedTop);
}

void FPapiBackendWasm::SetModuleHooks(pesapi_env Env, pesapi_value Require, pesapi_value Resolve)
{
    auto* Ctx = reinterpret_cast<wasmimpl::FPapiWasmContext*>(Env);
    wasmimpl::FSharedChannel* Ch = Ctx->Channel;
    Ch->Val0 =
        Require ? *reinterpret_cast<const wasmimpl::FJSValue*>(Require) : wasmimpl::MakeTagValue(wasmimpl::JS_TAG_UNDEFINED, 0);
    Ch->Val1 =
        Resolve ? *reinterpret_cast<const wasmimpl::FJSValue*>(Resolve) : wasmimpl::MakeTagValue(wasmimpl::JS_TAG_UNDEFINED, 0);
    wasmimpl::SendJsCommand(Ctx, wasmimpl::CMD_SET_MODULE_HOOKS);
}

pesapi_value FPapiBackendWasm::CompileCjs(pesapi_env Env, pesapi_value Content, const char* DebugPath, const char* Path)
{
    auto* Ctx = reinterpret_cast<wasmimpl::FPapiWasmContext*>(Env);
    wasmimpl::FSharedChannel* Ch = Ctx->Channel;
    const uint32_t SavedTop = Ch->ArenaTop;
    const char* SafeDbg = DebugPath ? DebugPath : "";
    const char* SafePath = Path ? Path : "";
    const size_t DbgLen = strlen(SafeDbg);
    const size_t PathLen = strlen(SafePath);
    bool bDbgHeap = false;
    bool bPathHeap = false;
    uint8_t* DbgBuf = wasmimpl::AllocInArenaOrHeap(Ch, DbgLen + 1, bDbgHeap);
    uint8_t* PathBuf = wasmimpl::AllocInArenaOrHeap(Ch, PathLen + 1, bPathHeap);
    memcpy(DbgBuf, SafeDbg, DbgLen + 1);
    memcpy(PathBuf, SafePath, PathLen + 1);

    Ch->Val0 =
        Content ? *reinterpret_cast<const wasmimpl::FJSValue*>(Content) : wasmimpl::MakeTagValue(wasmimpl::JS_TAG_UNDEFINED, 0);
    Ch->Args[0] = reinterpret_cast<uintptr_t>(DbgBuf);
    Ch->Args[1] = DbgLen;
    Ch->Args[2] = reinterpret_cast<uintptr_t>(PathBuf);
    Ch->Args[3] = PathLen;
    wasmimpl::SendJsCommand(Ctx, wasmimpl::CMD_COMPILE_CJS);
    if (bDbgHeap)
    {
        free(DbgBuf);
    }
    if (bPathHeap)
    {
        free(PathBuf);
    }
    return FinishBackendValCommand(Ctx, Ch->Val1, SavedTop);
}

void FPapiBackendWasm::SetPromiseRejectHandler(pesapi_env Env, pesapi_value Handler)
{
    auto* Ctx = reinterpret_cast<wasmimpl::FPapiWasmContext*>(Env);
    wasmimpl::FSharedChannel* Ch = Ctx->Channel;
    Ch->Val0 =
        Handler ? *reinterpret_cast<const wasmimpl::FJSValue*>(Handler) : wasmimpl::MakeTagValue(wasmimpl::JS_TAG_UNDEFINED, 0);
    wasmimpl::SendJsCommand(Ctx, wasmimpl::CMD_SET_PROMISE_REJECT_HANDLER);
}

#if !defined(__EMSCRIPTEN__)
EXTERN_C_START
void papi_wasm_main_spawn_worker(int32_t, void*, void*)
{
}
void papi_wasm_main_terminate_worker(int32_t)
{
}
EXTERN_C_END
#endif

}    // namespace PUERTS_NAMESPACE
