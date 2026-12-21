/*
 * Tencent is pleased to support the open source community by making Puerts available.
 * Copyright (C) 2020 Tencent.  All rights reserved.
 * Puerts is licensed under the BSD 3-Clause License, except for the third-party components listed in the file 'LICENSE',
 * which is part of this source code package.
 */

#include "PesapiWasmImpl.h"
#include "WasmJsBridge.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

#if defined(__EMSCRIPTEN__)
#include <emscripten/threading.h>
#endif

namespace PUERTS_NAMESPACE
{
namespace wasmimpl
{
static inline pesapi_value ToPesapiValue(FJSValue* V)
{
    return reinterpret_cast<pesapi_value>(V);
}

static inline FJSValue* FromPesapiValue(pesapi_value V)
{
    return reinterpret_cast<FJSValue*>(V);
}

static inline const FJSValue* FromPesapiValueConst(pesapi_value V)
{
    return reinterpret_cast<const FJSValue*>(V);
}

static inline FPapiWasmContext* FromPesapiEnv(pesapi_env Env)
{
    return reinterpret_cast<FPapiWasmContext*>(Env);
}

static inline pesapi_env ToPesapiEnv(FPapiWasmContext* Ctx)
{
    return reinterpret_cast<pesapi_env>(Ctx);
}

static inline pesapi_scope__* FromPesapiScope(pesapi_scope Scope)
{
    return reinterpret_cast<pesapi_scope__*>(Scope);
}

static inline pesapi_env_ref__* FromPesapiEnvRef(pesapi_env_ref Ref)
{
    return reinterpret_cast<pesapi_env_ref__*>(Ref);
}

static inline pesapi_value_ref__* FromPesapiValueRef(pesapi_value_ref Ref)
{
    return reinterpret_cast<pesapi_value_ref__*>(Ref);
}

static inline FCallbackInfo* FromPesapiInfo(pesapi_callback_info Info)
{
    return reinterpret_cast<FCallbackInfo*>(Info);
}

static FJSValue LiteralUndefined = MakeTagValue(JS_TAG_UNDEFINED, 0);
static FJSValue LiteralNull = MakeTagValue(JS_TAG_NULL, 0);
static FJSValue LiteralTrue = MakeTagValue(JS_TAG_BOOL, 1);
static FJSValue LiteralFalse = MakeTagValue(JS_TAG_BOOL, 0);

static inline int32_t AtomicLoadTurn(FSharedChannel* Ch)
{
    return __atomic_load_n(&Ch->Turn, __ATOMIC_ACQUIRE);
}

static inline void AtomicStoreTurnAndWake(FSharedChannel* Ch, int32_t NewTurn)
{
    __atomic_store_n(&Ch->Turn, NewTurn, __ATOMIC_RELEASE);
#if defined(__EMSCRIPTEN__)
    emscripten_futex_wake(&Ch->Turn, 1);
#endif
}

static inline void WaitWhileTurnEquals(FSharedChannel* Ch, int32_t WaitTurn)
{
    for (int Spin = 0; Spin < 2000; ++Spin)
    {
        if (AtomicLoadTurn(Ch) != WaitTurn)
        {
            return;
        }
    }
#if defined(__EMSCRIPTEN__)
    while (AtomicLoadTurn(Ch) == WaitTurn)
    {
        emscripten_futex_wait(&Ch->Turn, WaitTurn, 50.0);
    }
#endif
}

uint8_t* AllocInArenaOrHeap(FSharedChannel* Ch, size_t Bytes, bool& OutHeapAllocated)
{
    size_t Aligned = (Bytes + 7u) & ~size_t(7u);
    if (Aligned == 0)
    {
        Aligned = 8;
    }
    if (Ch && size_t(Ch->ArenaTop) + Aligned <= SHARED_CHANNEL_TOTAL_BYTES)
    {
        uint8_t* Ptr = reinterpret_cast<uint8_t*>(Ch) + Ch->ArenaTop;
        Ch->ArenaTop += static_cast<uint32_t>(Aligned);
        OutHeapAllocated = false;
        return Ptr;
    }
    OutHeapAllocated = true;
    return static_cast<uint8_t*>(malloc(Aligned));
}

void MaterializeOwnedJSValue(FJSValue& Val)
{
    if ((Val.tag == JS_TAG_STRING || Val.tag == JS_TAG_STRING16) && !(Val.flags & JS_VALUE_FLAG_NEED_FREE))
    {
        size_t ElemSize = Val.tag == JS_TAG_STRING16 ? 2 : 1;
        size_t ByteCount = (Val.u1.len + 1) * ElemSize;
        void* Copy = malloc(ByteCount);
        if (Val.u1.len > 0 && Val.u0.ptr)
        {
            memcpy(Copy, Val.u0.ptr, Val.u1.len * ElemSize);
        }
        if (ElemSize == 2)
        {
            static_cast<uint16_t*>(Copy)[Val.u1.len] = 0;
        }
        else
        {
            static_cast<char*>(Copy)[Val.u1.len] = '\0';
        }
        Val.u0.ptr = Copy;
        Val.flags |= JS_VALUE_FLAG_NEED_FREE;
    }
}

static void HandleCppOpFromWorker(FPapiWasmContext* Ctx)
{
    FSharedChannel* Ch = Ctx->Channel;
    const auto Op = static_cast<ECppOp>(Ch->OpCode);
    ScriptClassRegistry* Reg = Ctx->Registry ? Ctx->Registry : GetDefaultClassRegistry();

    switch (Op)
    {
        case CPP_OP_LOAD_CLASS:
        {
            const void* TypeId = reinterpret_cast<const void*>(static_cast<uintptr_t>(Ch->Args[0]));
            const JSClassDefinition* Def = LoadClassByID(Reg, TypeId);
            if (!Def)
            {
                Ch->Status = 0;
                Ch->Args[1] = 0;
                Ch->Args[2] = 0;
                break;
            }
            uint32_t MethodCnt = 0;
            for (const JSFunctionInfo* F = Def->Methods; F && F->Name && F->Callback; ++F)
            {
                ++MethodCnt;
            }
            uint32_t FuncCnt = 0;
            for (const JSFunctionInfo* F = Def->Functions; F && F->Name && F->Callback; ++F)
            {
                ++FuncCnt;
            }
            uint32_t PropCnt = 0;
            for (const JSPropertyInfo* P = Def->Properties; P && P->Name; ++P)
            {
                ++PropCnt;
            }
            uint32_t VarCnt = 0;
            for (const JSPropertyInfo* P = Def->Variables; P && P->Name; ++P)
            {
                ++VarCnt;
            }

            const size_t TotalBytes = 56 + size_t(MethodCnt + FuncCnt) * 24 + size_t(PropCnt + VarCnt) * 40;
            bool bHeap = false;
            uint8_t* Buf = AllocInArenaOrHeap(Ch, TotalBytes, bHeap);

            auto* U64 = reinterpret_cast<uint64_t*>(Buf);
            auto* U32 = reinterpret_cast<uint32_t*>(Buf);
            U64[0] = reinterpret_cast<uintptr_t>(Def);
            U64[1] = reinterpret_cast<uintptr_t>(Def->SuperTypeId);
            U64[2] = reinterpret_cast<uintptr_t>(Def->Data);
            const char* ExposedName = nullptr;
#if WITH_EDITOR || !defined(UE_SHIPPING)
            if (PESAPI_IS_OBJECT_TYPE_ID(Def->TypeId) && Def->ScriptName)
            {
                ExposedName = Def->ScriptName;
            }
#endif
            U64[3] = reinterpret_cast<uintptr_t>(ExposedName);
            U32[8] = Def->Initialize ? 1u : 0u;
            U32[9] = MethodCnt;
            U32[10] = FuncCnt;
            U32[11] = PropCnt;
            U32[12] = VarCnt;
            U32[13] = 0;

            uint64_t* Cursor = reinterpret_cast<uint64_t*>(Buf + 56);
            for (uint32_t i = 0; i < MethodCnt; ++i)
            {
                Cursor[0] = reinterpret_cast<uintptr_t>(Def->Methods[i].Name);
                Cursor[1] = reinterpret_cast<uintptr_t>(Def->Methods[i].Callback);
                Cursor[2] = reinterpret_cast<uintptr_t>(Def->Methods[i].Data);
                Cursor += 3;
            }
            for (uint32_t i = 0; i < FuncCnt; ++i)
            {
                Cursor[0] = reinterpret_cast<uintptr_t>(Def->Functions[i].Name);
                Cursor[1] = reinterpret_cast<uintptr_t>(Def->Functions[i].Callback);
                Cursor[2] = reinterpret_cast<uintptr_t>(Def->Functions[i].Data);
                Cursor += 3;
            }
            for (uint32_t i = 0; i < PropCnt; ++i)
            {
                Cursor[0] = reinterpret_cast<uintptr_t>(Def->Properties[i].Name);
                Cursor[1] = reinterpret_cast<uintptr_t>(Def->Properties[i].Getter);
                Cursor[2] = reinterpret_cast<uintptr_t>(Def->Properties[i].GetterData);
                Cursor[3] = reinterpret_cast<uintptr_t>(Def->Properties[i].Setter);
                Cursor[4] = reinterpret_cast<uintptr_t>(Def->Properties[i].SetterData);
                Cursor += 5;
            }
            for (uint32_t i = 0; i < VarCnt; ++i)
            {
                Cursor[0] = reinterpret_cast<uintptr_t>(Def->Variables[i].Name);
                Cursor[1] = reinterpret_cast<uintptr_t>(Def->Variables[i].Getter);
                Cursor[2] = reinterpret_cast<uintptr_t>(Def->Variables[i].GetterData);
                Cursor[3] = reinterpret_cast<uintptr_t>(Def->Variables[i].Setter);
                Cursor[4] = reinterpret_cast<uintptr_t>(Def->Variables[i].SetterData);
                Cursor += 5;
            }

            Ch->Args[1] = reinterpret_cast<uintptr_t>(Buf);
            Ch->Args[2] = bHeap ? 1 : 0;
            Ch->Status = 1;
            break;
        }
        case CPP_OP_INVOKE_CALLBACK:
        {
            auto Callback = reinterpret_cast<pesapi_callback>(static_cast<uintptr_t>(Ch->Args[0]));
            auto* Info = reinterpret_cast<FCallbackInfo*>(static_cast<uintptr_t>(Ch->Args[1]));
            // Open an inner C++ scope (JS Worker already opened its matching JS callback scope)
            pesapi_scope__ Scope(Ctx, 0, false);
            Callback(&g_pesapi_ffi, reinterpret_cast<pesapi_callback_info>(Info));
            if (!Info->HasThrown && Scope.Caught)
            {
                Info->HasThrown = 1;
                if (Scope.Caught->JsExRefId != 0)
                {
                    Ch->Args[0] = static_cast<uint64_t>(Scope.Caught->JsExRefId);
                    SendJsCommand(Ctx, CMD_RETHROW_REF);
                }
                else
                {
                    const PString& Msg = Scope.Caught->Message;
                    bool bHeap = false;
                    uint8_t* MsgBuf = AllocInArenaOrHeap(Ch, Msg.size() + 1, bHeap);
                    memcpy(MsgBuf, Msg.c_str(), Msg.size() + 1);
                    Ch->Args[0] = reinterpret_cast<uintptr_t>(MsgBuf);
                    Ch->Args[1] = Msg.size();
                    SendJsCommand(Ctx, CMD_THROW_ERROR);
                    if (bHeap)
                    {
                        free(MsgBuf);
                    }
                }
            }
            if (!Info->HasThrown && (Info->ReturnVal.tag == JS_TAG_STRING || Info->ReturnVal.tag == JS_TAG_STRING16))
            {
                // Copy return string into Arena (or malloc if huge) so it stays valid after Scope destructs
                size_t ElemSize = Info->ReturnVal.tag == JS_TAG_STRING16 ? 2 : 1;
                size_t ByteCount = (Info->ReturnVal.u1.len + 1) * ElemSize;
                bool bHeap = false;
                uint8_t* Copy = AllocInArenaOrHeap(Ch, ByteCount, bHeap);
                if (Info->ReturnVal.u1.len > 0 && Info->ReturnVal.u0.ptr)
                {
                    memcpy(Copy, Info->ReturnVal.u0.ptr, ByteCount);
                }
                else
                {
                    memset(Copy, 0, ElemSize);
                }
                Info->ReturnVal.u0.ptr = Copy;
                Info->ReturnVal.flags = bHeap ? JS_VALUE_FLAG_NEED_FREE : JS_VALUE_FLAG_NONE;
            }
            Ch->Status = 1;
            break;
        }
        case CPP_OP_INVOKE_CONSTRUCTOR:
        {
            const auto* Def = reinterpret_cast<const JSClassDefinition*>(static_cast<uintptr_t>(Ch->Args[0]));
            auto* Info = reinterpret_cast<FCallbackInfo*>(static_cast<uintptr_t>(Ch->Args[1]));
            void* Ptr = nullptr;
            if (Def && Def->Initialize)
            {
                pesapi_scope__ Scope(Ctx, 0, false);
                Ptr = Def->Initialize(&g_pesapi_ffi, reinterpret_cast<pesapi_callback_info>(Info));
                if (!Info->HasThrown && Scope.Caught)
                {
                    Info->HasThrown = 1;
                    if (Scope.Caught->JsExRefId != 0)
                    {
                        Ch->Args[0] = static_cast<uint64_t>(Scope.Caught->JsExRefId);
                        SendJsCommand(Ctx, CMD_RETHROW_REF);
                    }
                    else
                    {
                        const PString& Msg = Scope.Caught->Message;
                        bool bHeap = false;
                        uint8_t* MsgBuf = AllocInArenaOrHeap(Ch, Msg.size() + 1, bHeap);
                        memcpy(MsgBuf, Msg.c_str(), Msg.size() + 1);
                        Ch->Args[0] = reinterpret_cast<uintptr_t>(MsgBuf);
                        Ch->Args[1] = Msg.size();
                        SendJsCommand(Ctx, CMD_THROW_ERROR);
                        if (bHeap)
                        {
                            free(MsgBuf);
                        }
                    }
                    Ptr = nullptr;
                }
            }
            Ch->Args[2] = reinterpret_cast<uintptr_t>(Ptr);
            Ch->Status = Ptr ? 1 : 0;
            break;
        }
        case CPP_OP_FIND_CACHED_NATIVE:
        {
            const void* TypeId = reinterpret_cast<const void*>(static_cast<uintptr_t>(Ch->Args[0]));
            void* Ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(Ch->Args[1]));
            int32_t FoundRefId = 0;
            if (Ptr)
            {
                auto Iter = Ctx->NativeCache.find(Ptr);
                if (Iter != Ctx->NativeCache.end())
                {
                    for (const auto& E : Iter->second)
                    {
                        if (E.TypeId == TypeId)
                        {
                            FoundRefId = E.JsRefId;
                            break;
                        }
                    }
                }
            }
            Ch->Status = FoundRefId;
            break;
        }
        case CPP_OP_ON_NATIVE_BOUND:
        {
            const void* TypeId = reinterpret_cast<const void*>(static_cast<uintptr_t>(Ch->Args[0]));
            void* Ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(Ch->Args[1]));
            const auto JsRefId = static_cast<int32_t>(Ch->Args[2]);
            const bool bCallFinalize = Ch->Args[3] != 0;
            FJSValue LocalJsObj = Ch->Val0;

            if (Ptr)
            {
                const JSClassDefinition* Def = FindClassByID(Reg, TypeId);
                if (Def)
                {
                    auto& Vec = Ctx->NativeCache[Ptr];
                    auto Found =
                        std::find_if(Vec.begin(), Vec.end(), [TypeId](const FNativeBindingEntry& E) { return E.TypeId == TypeId; });
                    FNativeBindingEntry* EntryPtr = nullptr;
                    if (Found != Vec.end())
                    {
                        EntryPtr = &(*Found);
                    }
                    else
                    {
                        Vec.push_back({});
                        EntryPtr = &Vec.back();
                    }
                    EntryPtr->TypeId = TypeId;
                    EntryPtr->JsRefId = JsRefId;
                    EntryPtr->CallFinalize = bCallFinalize;
                    EntryPtr->UserData = nullptr;

                    if (Def->OnEnter)
                    {
                        EntryPtr->UserData = Def->OnEnter(&g_pesapi_ffi, ToPesapiEnv(Ctx), ToPesapiValue(&LocalJsObj), Ptr,
                            Def->Data, const_cast<void*>(Ctx->EnvPrivate));
                    }
                }
            }
            Ch->Status = 1;
            break;
        }
        case CPP_OP_FLUSH_FINALIZERS:
        {
            const auto Count = static_cast<size_t>(Ch->Args[0]);
            const auto* Raw = reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(Ch->Args[1]));
            struct FFinalizerItem
            {
                uint64_t Kind;
                uint64_t A;
                uint64_t B;
                uint64_t C;
            };
            std::vector<FFinalizerItem> Items(Count);
            for (size_t i = 0; i < Count; ++i)
            {
                Items[i] = {Raw[i * 4 + 0], Raw[i * 4 + 1], Raw[i * 4 + 2], Raw[i * 4 + 3]};
            }

            for (const auto& Item : Items)
            {
                if (Item.Kind == 1)
                {
                    const void* TypeId = reinterpret_cast<const void*>(static_cast<uintptr_t>(Item.A));
                    void* Ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(Item.B));
                    const auto JsRefId = static_cast<int32_t>(Item.C);
                    auto Iter = Ctx->NativeCache.find(Ptr);
                    if (Iter == Ctx->NativeCache.end())
                    {
                        continue;
                    }
                    auto& Vec = Iter->second;
                    auto Found = std::find_if(Vec.begin(), Vec.end(),
                        [TypeId, JsRefId](const FNativeBindingEntry& E) { return E.TypeId == TypeId && E.JsRefId == JsRefId; });
                    if (Found == Vec.end())
                    {
                        continue;
                    }
                    FNativeBindingEntry Entry = *Found;
                    Vec.erase(Found);
                    if (Vec.empty())
                    {
                        Ctx->NativeCache.erase(Iter);
                    }
                    const JSClassDefinition* Def = FindClassByID(Reg, TypeId);
                    if (Def)
                    {
                        if (Entry.CallFinalize && Def->Finalize)
                        {
                            Def->Finalize(&g_pesapi_ffi, Ptr, Def->Data, const_cast<void*>(Ctx->EnvPrivate));
                        }
                        if (Def->OnExit)
                        {
                            Def->OnExit(Ptr, Def->Data, const_cast<void*>(Ctx->EnvPrivate), Entry.UserData);
                        }
                    }
                }
                else if (Item.Kind == 2)
                {
                    auto* Record = reinterpret_cast<FFuncFinalizeRecord*>(static_cast<uintptr_t>(Item.A));
                    auto Iter = Ctx->FuncFinalizers.find(Record);
                    if (Iter != Ctx->FuncFinalizers.end())
                    {
                        Ctx->FuncFinalizers.erase(Iter);
                        if (Record->Finalize)
                        {
                            Record->Finalize(&g_pesapi_ffi, Record->Data, const_cast<void*>(Ctx->EnvPrivate));
                        }
                        delete Record;
                    }
                }
                else if (Item.Kind == 3)
                {
                    auto* Ref = reinterpret_cast<pesapi_value_ref__*>(static_cast<uintptr_t>(Item.A));
                    if (Ctx->WeakRefs.find(Ref) != Ctx->WeakRefs.end())
                    {
                        Ref->bCollected = true;
                        Ref->JsRefId = 0;
                    }
                }
            }
            Ch->Status = 1;
            break;
        }
        case CPP_OP_HOST_LOAD_FILE:
        {
            const char* PathPtr = reinterpret_cast<const char*>(static_cast<uintptr_t>(Ch->Args[0]));
            const auto PathLen = static_cast<size_t>(Ch->Args[1]);
            PString PathStr(PathPtr, PathLen);
            Ch->Status = 0;
            if (Ctx->LoadFile)
            {
                pesapi_scope__ Scope(Ctx, 0, false);
                PString DebugPath;
                pesapi_value Content = Ctx->LoadFile(ToPesapiEnv(Ctx), PathStr.c_str(), DebugPath);
                if (Content)
                {
                    if (DebugPath.empty())
                    {
                        DebugPath = PathStr;
                    }
                    const FJSValue* Src = FromPesapiValueConst(Content);
                    FJSValue OutContent = *Src;
                    if (OutContent.tag == JS_TAG_STRING || OutContent.tag == JS_TAG_STRING16)
                    {
                        size_t ElemSize = OutContent.tag == JS_TAG_STRING16 ? 2 : 1;
                        size_t ByteCount = (OutContent.u1.len + 1) * ElemSize;
                        bool bHeap = false;
                        uint8_t* Copy = AllocInArenaOrHeap(Ch, ByteCount, bHeap);
                        if (OutContent.u1.len > 0 && OutContent.u0.ptr)
                        {
                            memcpy(Copy, OutContent.u0.ptr, ByteCount);
                        }
                        else
                        {
                            memset(Copy, 0, ElemSize);
                        }
                        OutContent.u0.ptr = Copy;
                        OutContent.flags = bHeap ? JS_VALUE_FLAG_NEED_FREE : JS_VALUE_FLAG_NONE;
                    }
                    bool bDbgHeap = false;
                    uint8_t* DbgCopy = AllocInArenaOrHeap(Ch, DebugPath.size() + 1, bDbgHeap);
                    memcpy(DbgCopy, DebugPath.c_str(), DebugPath.size() + 1);
                    FJSValue OutDbg{};
                    OutDbg.u0.ptr = DbgCopy;
                    OutDbg.u1.len = DebugPath.size();
                    OutDbg.tag = JS_TAG_STRING;
                    OutDbg.flags = bDbgHeap ? JS_VALUE_FLAG_NEED_FREE : JS_VALUE_FLAG_NONE;

                    Ch->Val0 = OutContent;
                    Ch->Val1 = OutDbg;
                    Ch->Status = 1;
                }
            }
            break;
        }
        case CPP_OP_HOST_LOAD_ADDON:
        {
            const char* NamePtr = reinterpret_cast<const char*>(static_cast<uintptr_t>(Ch->Args[0]));
            const auto NameLen = static_cast<size_t>(Ch->Args[1]);
            PString NameStr(NamePtr, NameLen);
            Ch->Status = 0;
            if (Ctx->LoadAddon)
            {
                pesapi_scope__ Scope(Ctx, 0, false);
                Ch->Status = Ctx->LoadAddon(ToPesapiEnv(Ctx), NameStr.c_str()) ? 1 : 0;
            }
            break;
        }
        case CPP_OP_MALLOC:
        {
            const auto Bytes = static_cast<size_t>(Ch->Args[0]);
            Ch->Args[1] = reinterpret_cast<uintptr_t>(malloc(Bytes > 0 ? Bytes : 1));
            Ch->Status = 1;
            break;
        }
        case CPP_OP_FREE:
        {
            void* Ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(Ch->Args[0]));
            if (Ptr)
            {
                free(Ptr);
            }
            Ch->Status = 1;
            break;
        }
        default:
            Ch->Status = 0;
            break;
    }
}

void SendJsCommand(FPapiWasmContext* Ctx, EJsCmd Cmd)
{
    if (!Ctx || !Ctx->Channel)
    {
        return;
    }
    FSharedChannel* Ch = Ctx->Channel;
    const bool bSingleShot = !Ctx->bInWorkerSession;
    const int32_t ExpectedDoneTurn = (bSingleShot || Cmd == CMD_CLOSE_OUTER_SCOPE) ? TURN_IDLE : TURN_CPP;

    Ch->MsgKind = bSingleShot ? MSG_SINGLE_CMD : MSG_SESSION_CMD;
    Ch->OpCode = Cmd;
    AtomicStoreTurnAndWake(Ch, TURN_WORKER);

    while (true)
    {
        WaitWhileTurnEquals(Ch, TURN_WORKER);
        const int32_t CurTurn = AtomicLoadTurn(Ch);
        if (CurTurn == TURN_CPP && Ch->MsgKind == MSG_CALL_CPP)
        {
            HandleCppOpFromWorker(Ctx);
            Ch->MsgKind = MSG_CPP_RETURN;
            AtomicStoreTurnAndWake(Ch, TURN_WORKER);
            continue;
        }
        if (CurTurn == ExpectedDoneTurn || CurTurn == TURN_IDLE)
        {
            break;
        }
        // In case ExpectedDoneTurn was TURN_IDLE while CurTurn returned TURN_CPP on CMD_DONE
        if (Ch->MsgKind == MSG_CMD_DONE)
        {
            break;
        }
    }
}

void CapturePendingExceptionIfAny(FPapiWasmContext* Ctx, pesapi_scope__* Scope)
{
    if (!Ctx || !Ctx->Channel || !Scope)
    {
        return;
    }
    FSharedChannel* Ch = Ctx->Channel;
    if (!Ch->HasPendingException)
    {
        return;
    }
    const uint32_t SavedTop = Ch->ArenaTop;
    SendJsCommand(Ctx, CMD_TAKE_PENDING_EXCEPTION);
    if (Ch->Status)
    {
        const char* Msg = Ch->Val0.tag == JS_TAG_STRING ? static_cast<const char*>(Ch->Val0.u0.ptr) : "";
        const char* Stack = Ch->Val1.tag == JS_TAG_STRING ? static_cast<const char*>(Ch->Val1.u0.ptr) : "";
        Scope->SetCaught(Msg, Stack, Ch->Status);
        FreeJSValueData(Ch->Val0);
        FreeJSValueData(Ch->Val1);
    }
    Ch->ArenaTop = SavedTop;
}

pesapi_scope__::pesapi_scope__(FPapiWasmContext* InCtx, int32_t InJsScopeId, bool InOwnsOuterSession)
    : Context(InCtx), PrevScope(InCtx->CurrentScope), JsScopeId(InJsScopeId), bOwnsOuterSession(InOwnsOuterSession)
{
    InCtx->CurrentScope = this;
}

pesapi_scope__::~pesapi_scope__()
{
    if (Caught)
    {
        if (Caught->JsExRefId != 0 && Context && Context->Channel)
        {
            Context->Channel->Args[0] = static_cast<uint64_t>(Caught->JsExRefId);
            SendJsCommand(Context, CMD_RELEASE_VALUE_REF);
        }
        delete Caught;
        Caught = nullptr;
    }
    for (uint32_t i = 0; i < ValuesUsed; ++i)
    {
        FreeJSValueData(InlineValues[i]);
    }
    if (OverflowValues)
    {
        for (FJSValue* V : *OverflowValues)
        {
            FreeJSValueData(*V);
            free(V);
        }
        delete OverflowValues;
        OverflowValues = nullptr;
    }
    Context->CurrentScope = PrevScope;

    if (Context->Channel)
    {
        if (bOwnsOuterSession)
        {
            Context->Channel->Args[0] = static_cast<uint64_t>(JsScopeId);
            SendJsCommand(Context, CMD_CLOSE_OUTER_SCOPE);
            Context->Channel->ArenaTop = SHARED_CHANNEL_ARENA_OFFSET;
            Context->bInWorkerSession = false;
        }
        else if (JsScopeId != 0)
        {
            Context->Channel->Args[0] = static_cast<uint64_t>(JsScopeId);
            SendJsCommand(Context, CMD_CLOSE_SCOPE);
        }
    }
}

FJSValue* pesapi_scope__::AllocValue()
{
    FJSValue* Ret = nullptr;
    if (ValuesUsed < INLINE_VALUES_CAP)
    {
        Ret = &InlineValues[ValuesUsed++];
    }
    else
    {
        if (!OverflowValues)
        {
            OverflowValues = new std::vector<FJSValue*>();
        }
        Ret = static_cast<FJSValue*>(malloc(sizeof(FJSValue)));
        OverflowValues->push_back(Ret);
    }
    *Ret = LiteralUndefined;
    return Ret;
}

void pesapi_scope__::SetCaught(const char* Msg, const char* Stack, int32_t InExRefId)
{
    if (!Caught)
    {
        Caught = new FCaughtException();
    }
    else if (Caught->JsExRefId != 0 && Caught->JsExRefId != InExRefId && Context && Context->Channel)
    {
        Context->Channel->Args[0] = static_cast<uint64_t>(Caught->JsExRefId);
        SendJsCommand(Context, CMD_RELEASE_VALUE_REF);
    }
    Caught->JsExRefId = InExRefId;
    Caught->Message = Msg ? Msg : "";
    if (Stack && Stack[0] != '\0')
    {
        Caught->MessageWithStack = Stack;
    }
    else
    {
        Caught->MessageWithStack = Caught->Message;
    }
}

static inline FJSValue* AllocInCurrentScope(FPapiWasmContext* Ctx)
{
    return Ctx && Ctx->CurrentScope ? Ctx->CurrentScope->AllocValue() : nullptr;
}

static inline pesapi_value PushValue(FPapiWasmContext* Ctx, const FJSValue& Val)
{
    FJSValue* Slot = AllocInCurrentScope(Ctx);
    if (!Slot)
    {
        FJSValue Copy = Val;
        FreeJSValueData(Copy);
        return nullptr;
    }
    *Slot = Val;
    return ToPesapiValue(Slot);
}

// ---------------------------------------------------------------- pesapi_ffi functions

static pesapi_value pesapi_create_null(pesapi_env env)
{
    return ToPesapiValue(&LiteralNull);
}

static pesapi_value pesapi_create_undefined(pesapi_env env)
{
    return ToPesapiValue(&LiteralUndefined);
}

static pesapi_value pesapi_create_boolean(pesapi_env env, int value)
{
    return ToPesapiValue(value ? &LiteralTrue : &LiteralFalse);
}

static pesapi_value pesapi_create_int32(pesapi_env env, int32_t value)
{
    FJSValue V{};
    V.u0.i32 = value;
    V.tag = JS_TAG_INT;
    return PushValue(FromPesapiEnv(env), V);
}

static pesapi_value pesapi_create_uint32(pesapi_env env, uint32_t value)
{
    FJSValue V{};
    if (value <= 0x7fffffffU)
    {
        V.u0.i32 = static_cast<int32_t>(value);
        V.tag = JS_TAG_INT;
    }
    else
    {
        V.u0.f64 = static_cast<double>(value);
        V.tag = JS_TAG_FLOAT64;
    }
    return PushValue(FromPesapiEnv(env), V);
}

static pesapi_value pesapi_create_int64(pesapi_env env, int64_t value)
{
    FJSValue V{};
    V.u0.i64 = value;
    V.tag = JS_TAG_INT64;
    return PushValue(FromPesapiEnv(env), V);
}

static pesapi_value pesapi_create_uint64(pesapi_env env, uint64_t value)
{
    FJSValue V{};
    V.u0.u64 = value;
    V.tag = JS_TAG_UINT64;
    return PushValue(FromPesapiEnv(env), V);
}

static pesapi_value pesapi_create_double(pesapi_env env, double value)
{
    FJSValue V{};
    V.u0.f64 = value;
    V.tag = JS_TAG_FLOAT64;
    return PushValue(FromPesapiEnv(env), V);
}

static pesapi_value pesapi_create_string_utf8(pesapi_env env, const char* str, size_t length)
{
    FJSValue V{};
    char* Copy = static_cast<char*>(malloc(length + 1));
    if (length > 0 && str)
    {
        memcpy(Copy, str, length);
    }
    Copy[length] = '\0';
    V.u0.ptr = Copy;
    V.u1.len = length;
    V.tag = JS_TAG_STRING;
    V.flags = JS_VALUE_FLAG_NEED_FREE;
    return PushValue(FromPesapiEnv(env), V);
}

static pesapi_value pesapi_create_string_utf16(pesapi_env env, const uint16_t* str, size_t length)
{
    FJSValue V{};
    uint16_t* Copy = static_cast<uint16_t*>(malloc((length + 1) * sizeof(uint16_t)));
    if (length > 0 && str)
    {
        memcpy(Copy, str, length * sizeof(uint16_t));
    }
    Copy[length] = 0;
    V.u0.ptr = Copy;
    V.u1.len = length;
    V.tag = JS_TAG_STRING16;
    V.flags = JS_VALUE_FLAG_NEED_FREE;
    return PushValue(FromPesapiEnv(env), V);
}

static pesapi_value pesapi_create_binary(pesapi_env env, void* bin, size_t length)
{
    auto* Ctx = FromPesapiEnv(env);
    FSharedChannel* Ch = Ctx->Channel;
    Ch->Args[0] = reinterpret_cast<uintptr_t>(bin);
    Ch->Args[1] = length;
    Ch->Args[2] = 1;
    SendJsCommand(Ctx, CMD_CREATE_BINARY);
    if (!Ch->Status || Ch->HasPendingException)
    {
        CapturePendingExceptionIfAny(Ctx, Ctx->CurrentScope);
        return nullptr;
    }
    FJSValue V{};
    V.u0.i32 = Ch->Status;
    V.u1.len = length;
    V.tag = JS_TAG_BUFFER;
    V.flags = JS_VALUE_FLAG_EXTERNAL_BINARY;
    return PushValue(Ctx, V);
}

static pesapi_value pesapi_create_binary_by_value(pesapi_env env, void* bin, size_t length)
{
    auto* Ctx = FromPesapiEnv(env);
    FSharedChannel* Ch = Ctx->Channel;
    Ch->Args[0] = reinterpret_cast<uintptr_t>(bin);
    Ch->Args[1] = length;
    Ch->Args[2] = 0;
    SendJsCommand(Ctx, CMD_CREATE_BINARY);
    if (!Ch->Status || Ch->HasPendingException)
    {
        CapturePendingExceptionIfAny(Ctx, Ctx->CurrentScope);
        return nullptr;
    }
    FJSValue V{};
    V.u0.i32 = Ch->Status;
    V.u1.len = length;
    V.tag = JS_TAG_BUFFER;
    return PushValue(Ctx, V);
}

static pesapi_value pesapi_create_array(pesapi_env env)
{
    auto* Ctx = FromPesapiEnv(env);
    SendJsCommand(Ctx, CMD_CREATE_ARRAY);
    FJSValue V{};
    V.u0.i32 = Ctx->Channel->Status;
    V.tag = JS_TAG_ARRAY;
    return PushValue(Ctx, V);
}

static pesapi_value pesapi_create_object(pesapi_env env)
{
    auto* Ctx = FromPesapiEnv(env);
    SendJsCommand(Ctx, CMD_CREATE_OBJECT);
    FJSValue V{};
    V.u0.i32 = Ctx->Channel->Status;
    V.tag = JS_TAG_OBJECT;
    return PushValue(Ctx, V);
}

static pesapi_value pesapi_create_function(
    pesapi_env env, pesapi_callback native_impl, void* data, pesapi_function_finalize finalize)
{
    auto* Ctx = FromPesapiEnv(env);
    FFuncFinalizeRecord* Record = nullptr;
    if (finalize)
    {
        Record = new FFuncFinalizeRecord{finalize, data};
        Ctx->FuncFinalizers.insert(Record);
    }
    FSharedChannel* Ch = Ctx->Channel;
    Ch->Args[0] = reinterpret_cast<uintptr_t>(native_impl);
    Ch->Args[1] = reinterpret_cast<uintptr_t>(data);
    Ch->Args[2] = reinterpret_cast<uintptr_t>(Record);
    SendJsCommand(Ctx, CMD_CREATE_FUNCTION);
    if (!Ch->Status || Ch->HasPendingException)
    {
        if (Record)
        {
            Ctx->FuncFinalizers.erase(Record);
            delete Record;
        }
        CapturePendingExceptionIfAny(Ctx, Ctx->CurrentScope);
        return nullptr;
    }
    FJSValue V{};
    V.u0.i32 = Ch->Status;
    V.tag = JS_TAG_FUNCTION;
    return PushValue(Ctx, V);
}

static pesapi_value pesapi_create_class(pesapi_env env, const void* type_id)
{
    auto* Ctx = FromPesapiEnv(env);
    FSharedChannel* Ch = Ctx->Channel;
    Ch->Args[0] = reinterpret_cast<uintptr_t>(type_id);
    SendJsCommand(Ctx, CMD_CREATE_CLASS);
    if (!Ch->Status || Ch->HasPendingException)
    {
        CapturePendingExceptionIfAny(Ctx, Ctx->CurrentScope);
        return nullptr;
    }
    FJSValue V{};
    V.u0.i32 = Ch->Status;
    V.tag = JS_TAG_FUNCTION;
    return PushValue(Ctx, V);
}

static int pesapi_get_value_bool(pesapi_env env, pesapi_value pvalue)
{
    if (!pvalue)
    {
        return 0;
    }
    const FJSValue* V = FromPesapiValueConst(pvalue);
    switch (V->tag)
    {
        case JS_TAG_BOOL:
        case JS_TAG_INT:
            return V->u0.i32 != 0;
        case JS_TAG_NULL:
        case JS_TAG_UNDEFINED:
            return 0;
        case JS_TAG_FLOAT64:
            return V->u0.f64 != 0.0 && V->u0.f64 == V->u0.f64;
        case JS_TAG_INT64:
            return V->u0.i64 != 0;
        case JS_TAG_UINT64:
            return V->u0.u64 != 0;
        case JS_TAG_STRING:
        case JS_TAG_STRING16:
            return V->u1.len > 0;
        default:
        {
            auto* Ctx = FromPesapiEnv(env);
            Ctx->Channel->Val0 = *V;
            SendJsCommand(Ctx, CMD_VALUE_TO_BOOL);
            return Ctx->Channel->Status;
        }
    }
}

static int32_t pesapi_get_value_int32(pesapi_env env, pesapi_value pvalue)
{
    if (!pvalue)
    {
        return 0;
    }
    const FJSValue* V = FromPesapiValueConst(pvalue);
    if (V->tag == JS_TAG_INT || V->tag == JS_TAG_BOOL)
    {
        return V->u0.i32;
    }
    if (V->tag == JS_TAG_NULL || V->tag == JS_TAG_UNDEFINED)
    {
        return 0;
    }
    auto* Ctx = FromPesapiEnv(env);
    Ctx->Channel->Val0 = *V;
    SendJsCommand(Ctx, CMD_VALUE_TO_INT32);
    return Ctx->Channel->Status;
}

static uint32_t pesapi_get_value_uint32(pesapi_env env, pesapi_value pvalue)
{
    if (!pvalue)
    {
        return 0;
    }
    const FJSValue* V = FromPesapiValueConst(pvalue);
    if (V->tag == JS_TAG_INT || V->tag == JS_TAG_BOOL)
    {
        return static_cast<uint32_t>(V->u0.i32);
    }
    if (V->tag == JS_TAG_NULL || V->tag == JS_TAG_UNDEFINED)
    {
        return 0;
    }
    auto* Ctx = FromPesapiEnv(env);
    Ctx->Channel->Val0 = *V;
    SendJsCommand(Ctx, CMD_VALUE_TO_UINT32);
    return static_cast<uint32_t>(Ctx->Channel->Status);
}

static int64_t pesapi_get_value_int64(pesapi_env env, pesapi_value pvalue)
{
    if (!pvalue)
    {
        return 0;
    }
    const FJSValue* V = FromPesapiValueConst(pvalue);
    if (V->tag == JS_TAG_INT64)
    {
        return V->u0.i64;
    }
    if (V->tag == JS_TAG_UINT64)
    {
        return static_cast<int64_t>(V->u0.u64);
    }
    auto* Ctx = FromPesapiEnv(env);
    Ctx->Channel->Val0 = *V;
    SendJsCommand(Ctx, CMD_VALUE_TO_INT64);
    return static_cast<int64_t>(Ctx->Channel->Args[0]);
}

static uint64_t pesapi_get_value_uint64(pesapi_env env, pesapi_value pvalue)
{
    if (!pvalue)
    {
        return 0;
    }
    const FJSValue* V = FromPesapiValueConst(pvalue);
    if (V->tag == JS_TAG_UINT64)
    {
        return V->u0.u64;
    }
    if (V->tag == JS_TAG_INT64)
    {
        return static_cast<uint64_t>(V->u0.i64);
    }
    auto* Ctx = FromPesapiEnv(env);
    Ctx->Channel->Val0 = *V;
    SendJsCommand(Ctx, CMD_VALUE_TO_UINT64);
    return Ctx->Channel->Args[0];
}

static double pesapi_get_value_double(pesapi_env env, pesapi_value pvalue)
{
    if (!pvalue)
    {
        return 0.0;
    }
    const FJSValue* V = FromPesapiValueConst(pvalue);
    if (V->tag == JS_TAG_FLOAT64)
    {
        return V->u0.f64;
    }
    if (V->tag == JS_TAG_INT || V->tag == JS_TAG_BOOL)
    {
        return static_cast<double>(V->u0.i32);
    }
    if (V->tag == JS_TAG_NULL)
    {
        return 0.0;
    }
    auto* Ctx = FromPesapiEnv(env);
    Ctx->Channel->Val0 = *V;
    SendJsCommand(Ctx, CMD_VALUE_TO_DOUBLE);
    return Ctx->Channel->FloatArg;
}

static size_t Utf16ToUtf8(const uint16_t* Src, size_t SrcLen, char* Dst, size_t DstCap)
{
    size_t OutLen = 0;
    for (size_t i = 0; i < SrcLen; ++i)
    {
        uint32_t C = Src[i];
        if (C >= 0xD800 && C <= 0xDBFF && i + 1 < SrcLen)
        {
            uint32_t Low = Src[i + 1];
            if (Low >= 0xDC00 && Low <= 0xDFFF)
            {
                C = 0x10000 + (((C - 0xD800) << 10) | (Low - 0xDC00));
                ++i;
            }
        }
        size_t Need = C <= 0x7F ? 1 : (C <= 0x7FF ? 2 : (C <= 0xFFFF ? 3 : 4));
        if (Dst)
        {
            if (OutLen + Need > DstCap)
            {
                break;
            }
            if (Need == 1)
            {
                Dst[OutLen++] = static_cast<char>(C);
            }
            else if (Need == 2)
            {
                Dst[OutLen++] = static_cast<char>(0xC0 | (C >> 6));
                Dst[OutLen++] = static_cast<char>(0x80 | (C & 0x3F));
            }
            else if (Need == 3)
            {
                Dst[OutLen++] = static_cast<char>(0xE0 | (C >> 12));
                Dst[OutLen++] = static_cast<char>(0x80 | ((C >> 6) & 0x3F));
                Dst[OutLen++] = static_cast<char>(0x80 | (C & 0x3F));
            }
            else
            {
                Dst[OutLen++] = static_cast<char>(0xF0 | (C >> 18));
                Dst[OutLen++] = static_cast<char>(0x80 | ((C >> 12) & 0x3F));
                Dst[OutLen++] = static_cast<char>(0x80 | ((C >> 6) & 0x3F));
                Dst[OutLen++] = static_cast<char>(0x80 | (C & 0x3F));
            }
        }
        else
        {
            OutLen += Need;
        }
    }
    if (Dst && OutLen < DstCap)
    {
        Dst[OutLen] = '\0';
    }
    return OutLen;
}

static size_t Utf8ToUtf16(const uint8_t* Src, size_t SrcLen, uint16_t* Dst, size_t DstCap)
{
    size_t OutLen = 0;
    size_t i = 0;
    while (i < SrcLen)
    {
        uint32_t C = Src[i++];
        if (C > 0x7F)
        {
            if ((C & 0xE0) == 0xC0 && i < SrcLen)
            {
                C = ((C & 0x1F) << 6) | (Src[i++] & 0x3F);
            }
            else if ((C & 0xF0) == 0xE0 && i + 1 < SrcLen)
            {
                C = ((C & 0x0F) << 12) | ((Src[i] & 0x3F) << 6) | (Src[i + 1] & 0x3F);
                i += 2;
            }
            else if ((C & 0xF8) == 0xF0 && i + 2 < SrcLen)
            {
                C = ((C & 0x07) << 18) | ((Src[i] & 0x3F) << 12) | ((Src[i + 1] & 0x3F) << 6) | (Src[i + 2] & 0x3F);
                i += 3;
            }
        }
        size_t Need = C <= 0xFFFF ? 1 : 2;
        if (Dst)
        {
            if (OutLen + Need > DstCap)
            {
                break;
            }
            if (Need == 1)
            {
                Dst[OutLen++] = static_cast<uint16_t>(C);
            }
            else
            {
                C -= 0x10000;
                Dst[OutLen++] = static_cast<uint16_t>(0xD800 | (C >> 10));
                Dst[OutLen++] = static_cast<uint16_t>(0xDC00 | (C & 0x3FF));
            }
        }
        else
        {
            OutLen += Need;
        }
    }
    if (Dst && OutLen < DstCap)
    {
        Dst[OutLen] = 0;
    }
    return OutLen;
}

static const char* pesapi_get_value_string_utf8(pesapi_env env, pesapi_value pvalue, char* buf, size_t* bufsize)
{
    if (!pvalue)
    {
        if (bufsize)
        {
            *bufsize = 0;
        }
        return buf;
    }
    const FJSValue* V = FromPesapiValueConst(pvalue);
    if (V->tag == JS_TAG_STRING)
    {
        size_t Len = V->u1.len;
        if (!buf)
        {
            *bufsize = Len;
        }
        else
        {
            size_t N = std::min(Len, *bufsize);
            if (N > 0 && V->u0.ptr)
            {
                memcpy(buf, V->u0.ptr, N);
            }
            if (N < *bufsize)
            {
                buf[N] = '\0';
            }
            *bufsize = N;
        }
        return buf;
    }
    if (V->tag == JS_TAG_STRING16)
    {
        const auto* Ptr16 = static_cast<const uint16_t*>(V->u0.ptr);
        *bufsize = Utf16ToUtf8(Ptr16, V->u1.len, buf, buf ? *bufsize : 0);
        return buf;
    }

    auto* Ctx = FromPesapiEnv(env);
    FSharedChannel* Ch = Ctx->Channel;
    const uint32_t SavedTop = Ch->ArenaTop;
    Ch->Val0 = *V;
    SendJsCommand(Ctx, CMD_VALUE_TO_STRING);
    if (Ch->Status && Ch->Val1.tag == JS_TAG_STRING16)
    {
        const auto* Ptr16 = static_cast<const uint16_t*>(Ch->Val1.u0.ptr);
        *bufsize = Utf16ToUtf8(Ptr16, Ch->Val1.u1.len, buf, buf ? *bufsize : 0);
        FreeJSValueData(Ch->Val1);
    }
    else
    {
        *bufsize = 0;
    }
    Ch->ArenaTop = SavedTop;
    return buf;
}

static const uint16_t* pesapi_get_value_string_utf16(pesapi_env env, pesapi_value pvalue, uint16_t* buf, size_t* bufsize)
{
    if (!pvalue)
    {
        if (bufsize)
        {
            *bufsize = 0;
        }
        return buf;
    }
    const FJSValue* V = FromPesapiValueConst(pvalue);
    if (V->tag == JS_TAG_STRING16)
    {
        size_t Len = V->u1.len;
        if (!buf)
        {
            *bufsize = Len;
        }
        else
        {
            size_t N = std::min(Len, *bufsize);
            if (N > 0 && V->u0.ptr)
            {
                memcpy(buf, V->u0.ptr, N * sizeof(uint16_t));
            }
            if (N < *bufsize)
            {
                buf[N] = 0;
            }
            *bufsize = N;
        }
        return buf;
    }
    if (V->tag == JS_TAG_STRING)
    {
        const auto* Ptr8 = static_cast<const uint8_t*>(V->u0.ptr);
        *bufsize = Utf8ToUtf16(Ptr8, V->u1.len, buf, buf ? *bufsize : 0);
        return buf;
    }

    auto* Ctx = FromPesapiEnv(env);
    FSharedChannel* Ch = Ctx->Channel;
    const uint32_t SavedTop = Ch->ArenaTop;
    Ch->Val0 = *V;
    SendJsCommand(Ctx, CMD_VALUE_TO_STRING);
    if (Ch->Status && Ch->Val1.tag == JS_TAG_STRING16)
    {
        size_t Len = Ch->Val1.u1.len;
        if (!buf)
        {
            *bufsize = Len;
        }
        else
        {
            size_t N = std::min(Len, *bufsize);
            if (N > 0 && Ch->Val1.u0.ptr)
            {
                memcpy(buf, Ch->Val1.u0.ptr, N * sizeof(uint16_t));
            }
            if (N < *bufsize)
            {
                buf[N] = 0;
            }
            *bufsize = N;
        }
        FreeJSValueData(Ch->Val1);
    }
    else
    {
        *bufsize = 0;
    }
    Ch->ArenaTop = SavedTop;
    return buf;
}

static void* pesapi_get_value_binary(pesapi_env env, pesapi_value pvalue, size_t* bufsize)
{
    if (!pvalue)
    {
        if (bufsize)
        {
            *bufsize = 0;
        }
        return nullptr;
    }
    FJSValue* V = FromPesapiValue(pvalue);
    if (V->tag != JS_TAG_BUFFER)
    {
        if (bufsize)
        {
            *bufsize = 0;
        }
        return nullptr;
    }
    if (V->flags & JS_VALUE_FLAG_NEED_FREE)
    {
        if (bufsize)
        {
            *bufsize = V->u1.len;
        }
        return V->u0.ptr;
    }
    auto* Ctx = FromPesapiEnv(env);
    FSharedChannel* Ch = Ctx->Channel;
    Ch->Val0 = *V;
    SendJsCommand(Ctx, CMD_GET_BINARY_INFO);
    void* Ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(Ch->Args[0]));
    size_t Len = static_cast<size_t>(Ch->Args[1]);
    if (Ch->Status == 2 && Ptr)
    {
        // Zero-length temporary 1-byte allocation owned by V
        V->u0.ptr = Ptr;
        V->u1.len = 0;
        V->flags |= JS_VALUE_FLAG_NEED_FREE;
    }
    if (bufsize)
    {
        *bufsize = Len;
    }
    return Ptr;
}

static uint32_t pesapi_get_array_length(pesapi_env env, pesapi_value pvalue)
{
    if (!pvalue)
    {
        return 0;
    }
    const FJSValue* V = FromPesapiValueConst(pvalue);
    if (V->tag != JS_TAG_ARRAY)
    {
        return 0;
    }
    auto* Ctx = FromPesapiEnv(env);
    Ctx->Channel->Val0 = *V;
    SendJsCommand(Ctx, CMD_GET_ARRAY_LENGTH);
    return static_cast<uint32_t>(Ctx->Channel->Status);
}

static int pesapi_is_null(pesapi_env env, pesapi_value pvalue)
{
    return pvalue && FromPesapiValueConst(pvalue)->tag == JS_TAG_NULL;
}

static int pesapi_is_undefined(pesapi_env env, pesapi_value pvalue)
{
    return !pvalue || FromPesapiValueConst(pvalue)->tag == JS_TAG_UNDEFINED;
}

static int pesapi_is_boolean(pesapi_env env, pesapi_value pvalue)
{
    return pvalue && FromPesapiValueConst(pvalue)->tag == JS_TAG_BOOL;
}

static int pesapi_is_int32(pesapi_env env, pesapi_value pvalue)
{
    if (!pvalue)
    {
        return 0;
    }
    const FJSValue* V = FromPesapiValueConst(pvalue);
    if (V->tag == JS_TAG_INT)
    {
        return 1;
    }
    if (V->tag == JS_TAG_FLOAT64)
    {
        double D = V->u0.f64;
        return D >= -2147483648.0 && D <= 2147483647.0 && D == static_cast<double>(static_cast<int32_t>(D));
    }
    return 0;
}

static int pesapi_is_uint32(pesapi_env env, pesapi_value pvalue)
{
    if (!pvalue)
    {
        return 0;
    }
    const FJSValue* V = FromPesapiValueConst(pvalue);
    if (V->tag == JS_TAG_INT)
    {
        return V->u0.i32 >= 0;
    }
    if (V->tag == JS_TAG_FLOAT64)
    {
        double D = V->u0.f64;
        return D >= 0.0 && D <= 4294967295.0 && D == static_cast<double>(static_cast<uint32_t>(D));
    }
    return 0;
}

static int pesapi_is_int64(pesapi_env env, pesapi_value pvalue)
{
    if (!pvalue)
    {
        return 0;
    }
    int32_t Tag = FromPesapiValueConst(pvalue)->tag;
    return Tag == JS_TAG_INT64 || Tag == JS_TAG_UINT64;
}

static int pesapi_is_uint64(pesapi_env env, pesapi_value pvalue)
{
    return pesapi_is_int64(env, pvalue);
}

static int pesapi_is_double(pesapi_env env, pesapi_value pvalue)
{
    if (!pvalue)
    {
        return 0;
    }
    int32_t Tag = FromPesapiValueConst(pvalue)->tag;
    return Tag == JS_TAG_INT || Tag == JS_TAG_FLOAT64;
}

static int pesapi_is_string(pesapi_env env, pesapi_value pvalue)
{
    if (!pvalue)
    {
        return 0;
    }
    int32_t Tag = FromPesapiValueConst(pvalue)->tag;
    return Tag == JS_TAG_STRING || Tag == JS_TAG_STRING16;
}

static int pesapi_is_object(pesapi_env env, pesapi_value pvalue)
{
    if (!pvalue)
    {
        return 0;
    }
    int32_t Tag = FromPesapiValueConst(pvalue)->tag;
    return Tag == JS_TAG_OBJECT || Tag == JS_TAG_ARRAY || Tag == JS_TAG_FUNCTION || Tag == JS_TAG_NATIVE_OBJECT ||
           Tag == JS_TAG_BUFFER;
}

static int pesapi_is_function(pesapi_env env, pesapi_value pvalue)
{
    return pvalue && FromPesapiValueConst(pvalue)->tag == JS_TAG_FUNCTION;
}

static int pesapi_is_binary(pesapi_env env, pesapi_value pvalue)
{
    return pvalue && FromPesapiValueConst(pvalue)->tag == JS_TAG_BUFFER;
}

static int pesapi_is_array(pesapi_env env, pesapi_value pvalue)
{
    return pvalue && FromPesapiValueConst(pvalue)->tag == JS_TAG_ARRAY;
}

static pesapi_value pesapi_native_object_to_value(pesapi_env env, const void* type_id, void* object_ptr, int call_finalize)
{
    auto* Ctx = FromPesapiEnv(env);
    if (!object_ptr)
    {
        return ToPesapiValue(&LiteralNull);
    }
    FSharedChannel* Ch = Ctx->Channel;
    const uint32_t SavedTop = Ch->ArenaTop;
    Ch->Args[0] = reinterpret_cast<uintptr_t>(type_id);
    Ch->Args[1] = reinterpret_cast<uintptr_t>(object_ptr);
    Ch->Args[2] = call_finalize ? 1 : 0;
    SendJsCommand(Ctx, CMD_NATIVE_OBJECT_TO_VALUE);
    if (Ch->HasPendingException)
    {
        Ch->ArenaTop = SavedTop;
        CapturePendingExceptionIfAny(Ctx, Ctx->CurrentScope);
        return nullptr;
    }
    FJSValue Out = Ch->Val0;
    MaterializeOwnedJSValue(Out);
    Ch->ArenaTop = SavedTop;
    return PushValue(Ctx, Out);
}

static void* pesapi_get_native_object_ptr(pesapi_env env, pesapi_value pvalue)
{
    if (!pvalue)
    {
        return nullptr;
    }
    const FJSValue* V = FromPesapiValueConst(pvalue);
    return V->tag == JS_TAG_NATIVE_OBJECT ? V->u0.ptr : nullptr;
}

static const void* pesapi_get_native_object_typeid(pesapi_env env, pesapi_value pvalue)
{
    if (!pvalue)
    {
        return nullptr;
    }
    const FJSValue* V = FromPesapiValueConst(pvalue);
    return V->tag == JS_TAG_NATIVE_OBJECT ? V->u1.type_id : nullptr;
}

static int pesapi_is_instance_of(pesapi_env env, const void* type_id, pesapi_value pvalue)
{
    if (!pvalue || !pesapi_is_object(env, pvalue))
    {
        return 0;
    }
    const FJSValue* V = FromPesapiValueConst(pvalue);
    if (V->tag == JS_TAG_NATIVE_OBJECT && V->u1.type_id == type_id)
    {
        return 1;
    }
    auto* Ctx = FromPesapiEnv(env);
    FSharedChannel* Ch = Ctx->Channel;
    Ch->Args[0] = reinterpret_cast<uintptr_t>(type_id);
    Ch->Val0 = *V;
    SendJsCommand(Ctx, CMD_IS_INSTANCE_OF);
    return Ch->Status;
}

static pesapi_value pesapi_boxing(pesapi_env env, pesapi_value pvalue)
{
    auto* Ctx = FromPesapiEnv(env);
    FSharedChannel* Ch = Ctx->Channel;
    Ch->Val0 = pvalue ? *FromPesapiValueConst(pvalue) : LiteralUndefined;
    SendJsCommand(Ctx, CMD_BOXING);
    FJSValue Out{};
    Out.u0.i32 = Ch->Status;
    Out.tag = JS_TAG_ARRAY;
    return PushValue(Ctx, Out);
}

static pesapi_value pesapi_unboxing(pesapi_env env, pesapi_value p_boxed_value)
{
    auto* Ctx = FromPesapiEnv(env);
    if (!p_boxed_value || !pesapi_is_object(env, p_boxed_value))
    {
        return ToPesapiValue(&LiteralUndefined);
    }
    FSharedChannel* Ch = Ctx->Channel;
    const uint32_t SavedTop = Ch->ArenaTop;
    Ch->Val0 = *FromPesapiValueConst(p_boxed_value);
    SendJsCommand(Ctx, CMD_UNBOXING);
    if (Ch->HasPendingException)
    {
        Ch->ArenaTop = SavedTop;
        CapturePendingExceptionIfAny(Ctx, Ctx->CurrentScope);
        return ToPesapiValue(&LiteralUndefined);
    }
    FJSValue Out = Ch->Val1;
    MaterializeOwnedJSValue(Out);
    Ch->ArenaTop = SavedTop;
    return PushValue(Ctx, Out);
}

static void pesapi_update_boxed_value(pesapi_env env, pesapi_value p_boxed_value, pesapi_value pvalue)
{
    auto* Ctx = FromPesapiEnv(env);
    if (!p_boxed_value || !pesapi_is_object(env, p_boxed_value))
    {
        return;
    }
    FSharedChannel* Ch = Ctx->Channel;
    Ch->Val0 = *FromPesapiValueConst(p_boxed_value);
    Ch->Val1 = pvalue ? *FromPesapiValueConst(pvalue) : LiteralUndefined;
    SendJsCommand(Ctx, CMD_UPDATE_BOXED);
    if (Ch->HasPendingException)
    {
        CapturePendingExceptionIfAny(Ctx, Ctx->CurrentScope);
    }
}

static int pesapi_is_boxed_value(pesapi_env env, pesapi_value value)
{
    if (!value || !pesapi_is_object(env, value))
    {
        return 0;
    }
    const FJSValue* V = FromPesapiValueConst(value);
    if (V->tag == JS_TAG_ARRAY)
    {
        return 1;
    }
    auto* Ctx = FromPesapiEnv(env);
    Ctx->Channel->Val0 = *V;
    SendJsCommand(Ctx, CMD_IS_BOXED);
    return Ctx->Channel->Status;
}

static int pesapi_get_args_len(pesapi_callback_info pinfo)
{
    return FromPesapiInfo(pinfo)->Argc;
}

static pesapi_value pesapi_get_arg(pesapi_callback_info pinfo, int index)
{
    FCallbackInfo* Info = FromPesapiInfo(pinfo);
    if (index >= 0 && index < Info->Argc)
    {
        return ToPesapiValue(&Info->Args[index]);
    }
    return ToPesapiValue(&LiteralUndefined);
}

static pesapi_env pesapi_get_env(pesapi_callback_info pinfo)
{
    return ToPesapiEnv(FromPesapiInfo(pinfo)->Context);
}

static void* pesapi_get_native_holder_ptr(pesapi_callback_info pinfo)
{
    return FromPesapiInfo(pinfo)->HolderPtr;
}

static const void* pesapi_get_native_holder_typeid(pesapi_callback_info pinfo)
{
    return FromPesapiInfo(pinfo)->HolderTypeId;
}

static void* pesapi_get_userdata(pesapi_callback_info pinfo)
{
    return FromPesapiInfo(pinfo)->UserData;
}

static void pesapi_add_return(pesapi_callback_info pinfo, pesapi_value value)
{
    FCallbackInfo* Info = FromPesapiInfo(pinfo);
    FreeJSValueData(Info->ReturnVal);
    if (!value)
    {
        Info->ReturnVal = LiteralUndefined;
        return;
    }
    const FJSValue* Src = FromPesapiValueConst(value);
    Info->ReturnVal = *Src;
    Info->ReturnVal.flags &= ~JS_VALUE_FLAG_NEED_FREE;
}

static void pesapi_throw_by_string(pesapi_callback_info pinfo, const char* msg)
{
    FCallbackInfo* Info = FromPesapiInfo(pinfo);
    Info->HasThrown = 1;
    FPapiWasmContext* Ctx = Info->Context;
    FSharedChannel* Ch = Ctx->Channel;
    const char* SafeMsg = msg ? msg : "";
    const size_t Len = strlen(SafeMsg);
    const uint32_t SavedTop = Ch->ArenaTop;
    bool bHeap = false;
    uint8_t* Buf = AllocInArenaOrHeap(Ch, Len + 1, bHeap);
    memcpy(Buf, SafeMsg, Len + 1);
    Ch->Args[0] = reinterpret_cast<uintptr_t>(Buf);
    Ch->Args[1] = Len;
    SendJsCommand(Ctx, CMD_THROW_ERROR);
    if (bHeap)
    {
        free(Buf);
    }
    Ch->ArenaTop = SavedTop;
}

static pesapi_env_ref pesapi_create_env_ref(pesapi_env env)
{
    return reinterpret_cast<pesapi_env_ref>(new pesapi_env_ref__(FromPesapiEnv(env)));
}

static int pesapi_env_ref_is_valid(pesapi_env_ref penv_ref)
{
    auto* Ref = FromPesapiEnvRef(penv_ref);
    return Ref && !Ref->LifeCycleTracker.expired();
}

static pesapi_env pesapi_get_env_from_ref(pesapi_env_ref penv_ref)
{
    auto* Ref = FromPesapiEnvRef(penv_ref);
    if (!Ref || Ref->LifeCycleTracker.expired())
    {
        return nullptr;
    }
    return ToPesapiEnv(Ref->Context);
}

static pesapi_env_ref pesapi_duplicate_env_ref(pesapi_env_ref penv_ref)
{
    if (auto* Ref = FromPesapiEnvRef(penv_ref))
    {
        ++Ref->RefCount;
    }
    return penv_ref;
}

static void pesapi_release_env_ref(pesapi_env_ref penv_ref)
{
    auto* Ref = FromPesapiEnvRef(penv_ref);
    if (Ref && --Ref->RefCount == 0)
    {
        delete Ref;
    }
}

static pesapi_scope OpenScopeInternal(pesapi_env_ref penv_ref, void* PlacementMem)
{
    auto* Ref = FromPesapiEnvRef(penv_ref);
    if (!Ref || Ref->LifeCycleTracker.expired())
    {
        return nullptr;
    }
    FPapiWasmContext* Ctx = Ref->Context;
    const bool bOwnsSession = !Ctx->bInWorkerSession;
    if (bOwnsSession)
    {
        Ctx->bInWorkerSession = true;
    }
    SendJsCommand(Ctx, CMD_OPEN_SCOPE);
    const int32_t JsScopeId = Ctx->Channel->Status;
    void* Mem = PlacementMem ? PlacementMem : malloc(sizeof(pesapi_scope__));
    return reinterpret_cast<pesapi_scope>(new (Mem) pesapi_scope__(Ctx, JsScopeId, bOwnsSession));
}

static pesapi_scope pesapi_open_scope(pesapi_env_ref penv_ref)
{
    return OpenScopeInternal(penv_ref, nullptr);
}

static pesapi_scope pesapi_open_scope_placement(pesapi_env_ref penv_ref, struct pesapi_scope_memory* memory)
{
    memset(memory, 0, sizeof(struct pesapi_scope_memory));
    return OpenScopeInternal(penv_ref, memory);
}

static int pesapi_has_caught(pesapi_scope pscope)
{
    auto* Scope = FromPesapiScope(pscope);
    if (!Scope)
    {
        return 0;
    }
    if (!Scope->Caught)
    {
        CapturePendingExceptionIfAny(Scope->Context, Scope);
    }
    return Scope->Caught != nullptr;
}

static const char* pesapi_get_exception_as_string(pesapi_scope pscope, int with_stack)
{
    auto* Scope = FromPesapiScope(pscope);
    if (!Scope)
    {
        return nullptr;
    }
    if (!Scope->Caught)
    {
        CapturePendingExceptionIfAny(Scope->Context, Scope);
    }
    if (!Scope->Caught)
    {
        return nullptr;
    }
    return with_stack ? Scope->Caught->MessageWithStack.c_str() : Scope->Caught->Message.c_str();
}

static void pesapi_close_scope(pesapi_scope pscope)
{
    auto* Scope = FromPesapiScope(pscope);
    if (!Scope)
    {
        return;
    }
    Scope->~pesapi_scope__();
    free(Scope);
}

static void pesapi_close_scope_placement(pesapi_scope pscope)
{
    auto* Scope = FromPesapiScope(pscope);
    if (!Scope)
    {
        return;
    }
    Scope->~pesapi_scope__();
}

static pesapi_value_ref pesapi_create_value_ref(pesapi_env env, pesapi_value pvalue, uint32_t internal_field_count)
{
    auto* Ctx = FromPesapiEnv(env);
    Ctx->Channel->Val0 = pvalue ? *FromPesapiValueConst(pvalue) : LiteralUndefined;
    SendJsCommand(Ctx, CMD_CREATE_VALUE_REF);
    const int32_t JsRefId = Ctx->Channel->Status;
    size_t Size = ValueRefAllocSize(internal_field_count);
    void* Mem = malloc(Size);
    memset(Mem, 0, Size);
    return reinterpret_cast<pesapi_value_ref>(new (Mem) pesapi_value_ref__(Ctx, JsRefId, internal_field_count));
}

static pesapi_value_ref pesapi_duplicate_value_ref(pesapi_value_ref pvalue_ref)
{
    if (auto* Ref = FromPesapiValueRef(pvalue_ref))
    {
        ++Ref->RefCount;
    }
    return pvalue_ref;
}

static void pesapi_release_value_ref(pesapi_value_ref pvalue_ref)
{
    auto* Ref = FromPesapiValueRef(pvalue_ref);
    if (!Ref)
    {
        return;
    }
    if (--Ref->RefCount == 0)
    {
        if (!Ref->LifeCycleTracker.expired() && Ref->Context && Ref->Context->Channel)
        {
            if (Ref->bWeak)
            {
                Ref->Context->WeakRefs.erase(Ref);
            }
            if (Ref->JsRefId != 0)
            {
                Ref->Context->Channel->Args[0] = static_cast<uint64_t>(Ref->JsRefId);
                SendJsCommand(Ref->Context, CMD_RELEASE_VALUE_REF);
            }
        }
        Ref->~pesapi_value_ref__();
        free(Ref);
    }
}

static pesapi_value pesapi_get_value_from_ref(pesapi_env env, pesapi_value_ref pvalue_ref)
{
    auto* Ref = FromPesapiValueRef(pvalue_ref);
    auto* Ctx = FromPesapiEnv(env);
    if (!Ref || Ref->LifeCycleTracker.expired() || Ref->bCollected || Ref->JsRefId == 0)
    {
        return nullptr;
    }
    FSharedChannel* Ch = Ctx->Channel;
    const uint32_t SavedTop = Ch->ArenaTop;
    Ch->Args[0] = static_cast<uint64_t>(Ref->JsRefId);
    SendJsCommand(Ctx, CMD_GET_VALUE_FROM_REF);
    if (Ch->Val0.tag == JS_TAG_UNINITIALIZED)
    {
        Ch->ArenaTop = SavedTop;
        Ref->bCollected = true;
        return nullptr;
    }
    FJSValue Out = Ch->Val0;
    MaterializeOwnedJSValue(Out);
    Ch->ArenaTop = SavedTop;
    return PushValue(Ctx, Out);
}

static void pesapi_set_ref_weak(pesapi_env env, pesapi_value_ref pvalue_ref)
{
    auto* Ref = FromPesapiValueRef(pvalue_ref);
    auto* Ctx = FromPesapiEnv(env);
    if (!Ref || Ref->bWeak || Ref->LifeCycleTracker.expired() || Ref->JsRefId == 0)
    {
        return;
    }
    Ref->bWeak = true;
    Ctx->WeakRefs.insert(Ref);
    FSharedChannel* Ch = Ctx->Channel;
    Ch->Args[0] = static_cast<uint64_t>(Ref->JsRefId);
    Ch->Args[1] = reinterpret_cast<uintptr_t>(Ref);
    SendJsCommand(Ctx, CMD_SET_REF_WEAK);
}

static int pesapi_set_owner(pesapi_env env, pesapi_value pvalue, pesapi_value powner)
{
    if (!pvalue || !powner || !pesapi_is_object(env, powner))
    {
        return 0;
    }
    auto* Ctx = FromPesapiEnv(env);
    FSharedChannel* Ch = Ctx->Channel;
    Ch->Val0 = *FromPesapiValueConst(pvalue);
    Ch->Val1 = *FromPesapiValueConst(powner);
    SendJsCommand(Ctx, CMD_SET_OWNER);
    return Ch->Status;
}

static pesapi_env_ref pesapi_get_ref_associated_env(pesapi_value_ref value_ref)
{
    return reinterpret_cast<pesapi_env_ref>(static_cast<pesapi_env_ref__*>(FromPesapiValueRef(value_ref)));
}

static void** pesapi_get_ref_internal_fields(pesapi_value_ref pvalue_ref, uint32_t* pinternal_field_count)
{
    auto* Ref = FromPesapiValueRef(pvalue_ref);
    *pinternal_field_count = Ref->InternalFieldCount;
    return &Ref->InternalFields[0];
}

static pesapi_value pesapi_get_property(pesapi_env env, pesapi_value pobject, const char* key)
{
    auto* Ctx = FromPesapiEnv(env);
    if (!pobject || !pesapi_is_object(env, pobject))
    {
        return ToPesapiValue(&LiteralUndefined);
    }
    FSharedChannel* Ch = Ctx->Channel;
    const uint32_t SavedTop = Ch->ArenaTop;
    const char* SafeKey = key ? key : "";
    const size_t KeyLen = strlen(SafeKey);
    bool bHeap = false;
    uint8_t* KeyBuf = AllocInArenaOrHeap(Ch, KeyLen + 1, bHeap);
    memcpy(KeyBuf, SafeKey, KeyLen + 1);
    Ch->Val0 = *FromPesapiValueConst(pobject);
    Ch->Args[0] = reinterpret_cast<uintptr_t>(KeyBuf);
    Ch->Args[1] = KeyLen;
    SendJsCommand(Ctx, CMD_GET_PROPERTY);
    if (bHeap)
    {
        free(KeyBuf);
    }
    if (Ch->HasPendingException)
    {
        Ch->ArenaTop = SavedTop;
        CapturePendingExceptionIfAny(Ctx, Ctx->CurrentScope);
        return ToPesapiValue(&LiteralUndefined);
    }
    FJSValue Out = Ch->Val1;
    MaterializeOwnedJSValue(Out);
    Ch->ArenaTop = SavedTop;
    return PushValue(Ctx, Out);
}

static int pesapi_set_property(pesapi_env env, pesapi_value pobject, const char* key, pesapi_value pvalue)
{
    auto* Ctx = FromPesapiEnv(env);
    if (!pobject || !pesapi_is_object(env, pobject))
    {
        return 0;
    }
    FSharedChannel* Ch = Ctx->Channel;
    const uint32_t SavedTop = Ch->ArenaTop;
    const char* SafeKey = key ? key : "";
    const size_t KeyLen = strlen(SafeKey);
    bool bHeap = false;
    uint8_t* KeyBuf = AllocInArenaOrHeap(Ch, KeyLen + 1, bHeap);
    memcpy(KeyBuf, SafeKey, KeyLen + 1);
    Ch->Val0 = *FromPesapiValueConst(pobject);
    Ch->Val1 = pvalue ? *FromPesapiValueConst(pvalue) : LiteralUndefined;
    Ch->Args[0] = reinterpret_cast<uintptr_t>(KeyBuf);
    Ch->Args[1] = KeyLen;
    SendJsCommand(Ctx, CMD_SET_PROPERTY);
    if (bHeap)
    {
        free(KeyBuf);
    }
    Ch->ArenaTop = SavedTop;
    if (!Ch->Status || Ch->HasPendingException)
    {
        CapturePendingExceptionIfAny(Ctx, Ctx->CurrentScope);
        return 0;
    }
    return 1;
}

static int pesapi_get_private(pesapi_env env, pesapi_value pobject, void** out_ptr)
{
    *out_ptr = nullptr;
    if (!pobject || !pesapi_is_object(env, pobject))
    {
        return 0;
    }
    auto* Ctx = FromPesapiEnv(env);
    FSharedChannel* Ch = Ctx->Channel;
    Ch->Val0 = *FromPesapiValueConst(pobject);
    SendJsCommand(Ctx, CMD_GET_PRIVATE);
    if (Ch->Status)
    {
        *out_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(Ch->Args[0]));
    }
    return Ch->Status;
}

static int pesapi_set_private(pesapi_env env, pesapi_value pobject, void* ptr)
{
    if (!pobject || !pesapi_is_object(env, pobject))
    {
        return 0;
    }
    auto* Ctx = FromPesapiEnv(env);
    FSharedChannel* Ch = Ctx->Channel;
    Ch->Val0 = *FromPesapiValueConst(pobject);
    Ch->Args[0] = reinterpret_cast<uintptr_t>(ptr);
    SendJsCommand(Ctx, CMD_SET_PRIVATE);
    return Ch->Status;
}

static pesapi_value pesapi_get_property_uint32(pesapi_env env, pesapi_value pobject, uint32_t key)
{
    auto* Ctx = FromPesapiEnv(env);
    if (!pobject || !pesapi_is_object(env, pobject))
    {
        return ToPesapiValue(&LiteralUndefined);
    }
    FSharedChannel* Ch = Ctx->Channel;
    const uint32_t SavedTop = Ch->ArenaTop;
    Ch->Val0 = *FromPesapiValueConst(pobject);
    Ch->Args[0] = key;
    SendJsCommand(Ctx, CMD_GET_PROPERTY_UINT32);
    if (Ch->HasPendingException)
    {
        Ch->ArenaTop = SavedTop;
        CapturePendingExceptionIfAny(Ctx, Ctx->CurrentScope);
        return ToPesapiValue(&LiteralUndefined);
    }
    FJSValue Out = Ch->Val1;
    MaterializeOwnedJSValue(Out);
    Ch->ArenaTop = SavedTop;
    return PushValue(Ctx, Out);
}

static int pesapi_set_property_uint32(pesapi_env env, pesapi_value pobject, uint32_t key, pesapi_value pvalue)
{
    auto* Ctx = FromPesapiEnv(env);
    if (!pobject || !pesapi_is_object(env, pobject))
    {
        return 0;
    }
    FSharedChannel* Ch = Ctx->Channel;
    Ch->Val0 = *FromPesapiValueConst(pobject);
    Ch->Val1 = pvalue ? *FromPesapiValueConst(pvalue) : LiteralUndefined;
    Ch->Args[0] = key;
    SendJsCommand(Ctx, CMD_SET_PROPERTY_UINT32);
    if (!Ch->Status || Ch->HasPendingException)
    {
        CapturePendingExceptionIfAny(Ctx, Ctx->CurrentScope);
        return 0;
    }
    return 1;
}

static pesapi_value pesapi_call_function(
    pesapi_env env, pesapi_value pfunc, pesapi_value this_object, int argc, const pesapi_value argv[])
{
    auto* Ctx = FromPesapiEnv(env);
    FSharedChannel* Ch = Ctx->Channel;
    if (!pfunc)
    {
        const uint32_t SavedTop = Ch->ArenaTop;
        const char* Msg = "call a non-function object!";
        bool bHeap = false;
        uint8_t* Buf = AllocInArenaOrHeap(Ch, strlen(Msg) + 1, bHeap);
        memcpy(Buf, Msg, strlen(Msg) + 1);
        Ch->Args[0] = reinterpret_cast<uintptr_t>(Buf);
        Ch->Args[1] = strlen(Msg);
        SendJsCommand(Ctx, CMD_THROW_ERROR);
        if (bHeap)
        {
            free(Buf);
        }
        Ch->ArenaTop = SavedTop;
        CapturePendingExceptionIfAny(Ctx, Ctx->CurrentScope);
        return nullptr;
    }

    const uint32_t SavedTop = Ch->ArenaTop;
    bool bArgvHeap = false;
    FJSValue* ArgArray = nullptr;
    if (argc > 0)
    {
        ArgArray = reinterpret_cast<FJSValue*>(AllocInArenaOrHeap(Ch, size_t(argc) * sizeof(FJSValue), bArgvHeap));
        for (int i = 0; i < argc; ++i)
        {
            ArgArray[i] = argv[i] ? *FromPesapiValueConst(argv[i]) : LiteralUndefined;
        }
    }
    Ch->Val0 = *FromPesapiValueConst(pfunc);
    Ch->Val1 = this_object ? *FromPesapiValueConst(this_object) : LiteralUndefined;
    Ch->Args[0] = static_cast<uint64_t>(argc > 0 ? argc : 0);
    Ch->Args[1] = reinterpret_cast<uintptr_t>(ArgArray);
    SendJsCommand(Ctx, CMD_CALL_FUNCTION);
    if (bArgvHeap)
    {
        free(ArgArray);
    }
    if (Ch->HasPendingException)
    {
        Ch->ArenaTop = SavedTop;
        CapturePendingExceptionIfAny(Ctx, Ctx->CurrentScope);
        return nullptr;
    }
    FJSValue Out = Ch->Val2;
    MaterializeOwnedJSValue(Out);
    Ch->ArenaTop = SavedTop;
    return PushValue(Ctx, Out);
}

static pesapi_value pesapi_eval(pesapi_env env, const uint8_t* code, size_t code_size, const char* path)
{
    auto* Ctx = FromPesapiEnv(env);
    FSharedChannel* Ch = Ctx->Channel;
    const uint32_t SavedTop = Ch->ArenaTop;
    const char* SafePath = path ? path : "<eval>";
    const size_t PathLen = strlen(SafePath);
    bool bPathHeap = false;
    uint8_t* PathBuf = AllocInArenaOrHeap(Ch, PathLen + 1, bPathHeap);
    memcpy(PathBuf, SafePath, PathLen + 1);

    Ch->Args[0] = reinterpret_cast<uintptr_t>(code);
    Ch->Args[1] = code_size;
    Ch->Args[2] = reinterpret_cast<uintptr_t>(PathBuf);
    Ch->Args[3] = PathLen;
    SendJsCommand(Ctx, CMD_EVAL);
    if (bPathHeap)
    {
        free(PathBuf);
    }
    if (Ch->HasPendingException)
    {
        Ch->ArenaTop = SavedTop;
        CapturePendingExceptionIfAny(Ctx, Ctx->CurrentScope);
        return nullptr;
    }
    FJSValue Out = Ch->Val0;
    MaterializeOwnedJSValue(Out);
    Ch->ArenaTop = SavedTop;
    return PushValue(Ctx, Out);
}

static pesapi_value pesapi_global(pesapi_env env)
{
    auto* Ctx = FromPesapiEnv(env);
    SendJsCommand(Ctx, CMD_GLOBAL);
    FJSValue Out{};
    Out.u0.i32 = Ctx->Channel->Status;
    Out.tag = JS_TAG_OBJECT;
    return PushValue(Ctx, Out);
}

static const void* pesapi_get_env_private(pesapi_env env)
{
    return FromPesapiEnv(env)->EnvPrivate;
}

static void pesapi_set_env_private(pesapi_env env, const void* ptr)
{
    FromPesapiEnv(env)->EnvPrivate = ptr;
}

static void pesapi_set_registry(pesapi_env env, pesapi_registry registry)
{
    FromPesapiEnv(env)->Registry = registry ? reinterpret_cast<ScriptClassRegistry*>(registry) : GetDefaultClassRegistry();
}

static pesapi_value pesapi_get_this(pesapi_callback_info pinfo)
{
    return ToPesapiValue(&FromPesapiInfo(pinfo)->ThisVal);
}

static int pesapi_unbind_native_object(pesapi_env env, const void* type_id, void* ptr)
{
    auto* Ctx = FromPesapiEnv(env);
    if (!ptr)
    {
        return 0;
    }
    if (!type_id)
    {
        bool bUnboundAny = false;
        while (true)
        {
            auto Iter = Ctx->NativeCache.find(ptr);
            if (Iter == Ctx->NativeCache.end() || Iter->second.empty())
            {
                break;
            }
            const void* FirstType = Iter->second.front().TypeId;
            if (!pesapi_unbind_native_object(env, FirstType, ptr))
            {
                break;
            }
            bUnboundAny = true;
        }
        return bUnboundAny ? 1 : 0;
    }

    auto Iter = Ctx->NativeCache.find(ptr);
    if (Iter == Ctx->NativeCache.end())
    {
        return 0;
    }
    auto& Vec = Iter->second;
    auto Found = std::find_if(Vec.begin(), Vec.end(), [type_id](const FNativeBindingEntry& E) { return E.TypeId == type_id; });
    if (Found == Vec.end())
    {
        return 0;
    }
    FNativeBindingEntry Entry = *Found;
    Vec.erase(Found);
    if (Vec.empty())
    {
        Ctx->NativeCache.erase(Iter);
    }

    if (Entry.JsRefId != 0 && Ctx->Channel)
    {
        Ctx->Channel->Args[0] = static_cast<uint64_t>(Entry.JsRefId);
        SendJsCommand(Ctx, CMD_DETACH_NATIVE_OBJECT);
    }

    ScriptClassRegistry* Reg = Ctx->Registry ? Ctx->Registry : GetDefaultClassRegistry();
    const JSClassDefinition* ClassDef = FindClassByID(Reg, type_id);
    if (ClassDef && ClassDef->OnExit)
    {
        ClassDef->OnExit(ptr, ClassDef->Data, const_cast<void*>(Ctx->EnvPrivate), Entry.UserData);
    }
    return 1;
}

pesapi_ffi g_pesapi_ffi{
    &pesapi_create_null,
    &pesapi_create_undefined,
    &pesapi_create_boolean,
    &pesapi_create_int32,
    &pesapi_create_uint32,
    &pesapi_create_int64,
    &pesapi_create_uint64,
    &pesapi_create_double,
    &pesapi_create_string_utf8,
    &pesapi_create_string_utf16,
    &pesapi_create_binary,
    &pesapi_create_binary_by_value,
    &pesapi_create_array,
    &pesapi_create_object,
    &pesapi_create_function,
    &pesapi_create_class,
    &pesapi_get_value_bool,
    &pesapi_get_value_int32,
    &pesapi_get_value_uint32,
    &pesapi_get_value_int64,
    &pesapi_get_value_uint64,
    &pesapi_get_value_double,
    &pesapi_get_value_string_utf8,
    &pesapi_get_value_string_utf16,
    &pesapi_get_value_binary,
    &pesapi_get_array_length,
    &pesapi_is_null,
    &pesapi_is_undefined,
    &pesapi_is_boolean,
    &pesapi_is_int32,
    &pesapi_is_uint32,
    &pesapi_is_int64,
    &pesapi_is_uint64,
    &pesapi_is_double,
    &pesapi_is_string,
    &pesapi_is_object,
    &pesapi_is_function,
    &pesapi_is_binary,
    &pesapi_is_array,
    &pesapi_native_object_to_value,
    &pesapi_get_native_object_ptr,
    &pesapi_get_native_object_typeid,
    &pesapi_is_instance_of,
    &pesapi_boxing,
    &pesapi_unboxing,
    &pesapi_update_boxed_value,
    &pesapi_is_boxed_value,
    &pesapi_get_args_len,
    &pesapi_get_arg,
    &pesapi_get_env,
    &pesapi_get_native_holder_ptr,
    &pesapi_get_native_holder_typeid,
    &pesapi_get_userdata,
    &pesapi_add_return,
    &pesapi_throw_by_string,
    &pesapi_create_env_ref,
    &pesapi_env_ref_is_valid,
    &pesapi_get_env_from_ref,
    &pesapi_duplicate_env_ref,
    &pesapi_release_env_ref,
    &pesapi_open_scope,
    &pesapi_open_scope_placement,
    &pesapi_has_caught,
    &pesapi_get_exception_as_string,
    &pesapi_close_scope,
    &pesapi_close_scope_placement,
    &pesapi_create_value_ref,
    &pesapi_duplicate_value_ref,
    &pesapi_release_value_ref,
    &pesapi_get_value_from_ref,
    &pesapi_set_ref_weak,
    &pesapi_set_owner,
    &pesapi_get_ref_associated_env,
    &pesapi_get_ref_internal_fields,
    &pesapi_get_property,
    &pesapi_set_property,
    &pesapi_get_private,
    &pesapi_set_private,
    &pesapi_get_property_uint32,
    &pesapi_set_property_uint32,
    &pesapi_call_function,
    &pesapi_eval,
    &pesapi_global,
    &pesapi_get_env_private,
    &pesapi_set_env_private,
    &pesapi_set_registry,
    &pesapi_get_this,
    &pesapi_unbind_native_object,
};

}    // namespace wasmimpl
}    // namespace PUERTS_NAMESPACE
