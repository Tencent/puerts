/*
 * Tencent is pleased to support the open source community by making Puerts available.
 * Copyright (C) 2020 Tencent.  All rights reserved.
 * Puerts is licensed under the BSD 3-Clause License, except for the third-party components listed in the file 'LICENSE' which may
 * be subject to their corresponding license terms. This file is subject to the terms and conditions defined in file 'LICENSE',
 * which is part of this source code package.
 */

#pragma once

#include "NamespaceDef.h"
#include "pesapi.h"
#include "PString.h"
#include "JSClassRegister.h"
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <new>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace PUERTS_NAMESPACE
{
namespace wasmimpl
{
enum EJSTag : int32_t
{
    JS_TAG_STRING = -9,
    JS_TAG_STRING16 = -8,
    JS_TAG_BUFFER = -7,
    JS_TAG_EXCEPTION = -6,
    JS_TAG_NATIVE_OBJECT = -4,
    JS_TAG_ARRAY = -3,
    JS_TAG_FUNCTION = -2,
    JS_TAG_OBJECT = -1,

    JS_TAG_INT = 0,
    JS_TAG_BOOL = 1,
    JS_TAG_NULL = 2,
    JS_TAG_UNDEFINED = 3,
    JS_TAG_UNINITIALIZED = 4,
    JS_TAG_FLOAT64 = 5,
    JS_TAG_INT64 = 6,
    JS_TAG_UINT64 = 7,
};

enum EJSValueFlags : int32_t
{
    JS_VALUE_FLAG_NONE = 0,
    JS_VALUE_FLAG_NEED_FREE = 1,
    JS_VALUE_FLAG_EXTERNAL_BINARY = 2,
};

// 24-byte 64-bit aligned wire value shared between C++ (wasm64) and JS Worker:
//   offset 0:  u0 (int64 / uint64 / double / ptr / js handle id / int32)
//   offset 8:  u1 (byte/char length or native type_id)
//   offset 16: tag (EJSTag)
//   offset 20: flags (bit 0: need_free for malloc'd buffer; bits 2..31: scoped JS handle for native object)
struct alignas(8) FJSValue
{
    union
    {
        uint64_t u64;
        int64_t i64;
        double f64;
        int32_t i32;
        uint32_t u32;
        void* ptr;
    } u0;
    union
    {
        uint64_t u64;
        size_t len;
        const void* type_id;
    } u1;
    int32_t tag;
    int32_t flags;
};

static_assert(sizeof(FJSValue) == 24, "FJSValue must be 24 bytes");
static_assert(offsetof(FJSValue, u0) == 0, "FJSValue::u0 offset mismatch");
static_assert(offsetof(FJSValue, u1) == 8, "FJSValue::u1 offset mismatch");
static_assert(offsetof(FJSValue, tag) == 16, "FJSValue::tag offset mismatch");
static_assert(offsetof(FJSValue, flags) == 20, "FJSValue::flags offset mismatch");

inline FJSValue MakeTagValue(EJSTag Tag, int32_t Val = 0)
{
    FJSValue V{};
    V.u0.i32 = Val;
    V.tag = Tag;
    return V;
}

inline void FreeJSValueData(FJSValue& V)
{
    if ((V.flags & JS_VALUE_FLAG_NEED_FREE) && V.u0.ptr)
    {
        free(V.u0.ptr);
        V.u0.ptr = nullptr;
    }
    V.flags &= ~JS_VALUE_FLAG_NEED_FREE;
}

// Channel turn owner states
enum EChannelTurn : int32_t
{
    TURN_BOOTING = -1,
    TURN_IDLE = 0,
    TURN_WORKER = 1,
    TURN_CPP = 2,
};

// Message envelope kinds
enum EChannelMsgKind : int32_t
{
    MSG_NONE = 0,
    MSG_SESSION_CMD = 1,    // C++ -> Worker (inside an open outer pesapi_scope session)
    MSG_SINGLE_CMD = 2,     // C++ -> Worker (one-shot outside any pesapi_scope)
    MSG_CMD_DONE = 3,       // Worker -> C++ (command completed)
    MSG_CALL_CPP = 4,       // Worker -> C++ (synchronous JS -> C++ callback/request)
    MSG_CPP_RETURN = 5,     // C++ -> Worker (synchronous JS -> C++ callback completed)
};

// C++ -> Worker commands
enum EJsCmd : int32_t
{
    CMD_NONE = 0,
    CMD_OPEN_SCOPE = 1,
    CMD_CLOSE_SCOPE = 2,
    CMD_CLOSE_OUTER_SCOPE = 3,
    CMD_TAKE_PENDING_EXCEPTION = 4,
    CMD_CREATE_ARRAY = 5,
    CMD_CREATE_OBJECT = 6,
    CMD_CREATE_BINARY = 7,
    CMD_CREATE_FUNCTION = 8,
    CMD_CREATE_CLASS = 9,
    CMD_GLOBAL = 10,
    CMD_GET_BINARY_INFO = 11,
    CMD_GET_ARRAY_LENGTH = 12,
    CMD_VALUE_TO_BOOL = 13,
    CMD_VALUE_TO_INT32 = 14,
    CMD_VALUE_TO_UINT32 = 15,
    CMD_VALUE_TO_DOUBLE = 16,
    CMD_VALUE_TO_INT64 = 17,
    CMD_VALUE_TO_UINT64 = 18,
    CMD_VALUE_TO_STRING = 19,
    CMD_IS_INSTANCE_OF = 20,
    CMD_NATIVE_OBJECT_TO_VALUE = 21,
    CMD_DETACH_NATIVE_OBJECT = 22,
    CMD_BOXING = 23,
    CMD_UNBOXING = 24,
    CMD_UPDATE_BOXED = 25,
    CMD_IS_BOXED = 26,
    CMD_THROW_ERROR = 27,
    CMD_CREATE_VALUE_REF = 28,
    CMD_RELEASE_VALUE_REF = 29,
    CMD_GET_VALUE_FROM_REF = 30,
    CMD_SET_REF_WEAK = 31,
    CMD_SET_OWNER = 32,
    CMD_GET_PROPERTY = 33,
    CMD_SET_PROPERTY = 34,
    CMD_GET_PROPERTY_UINT32 = 35,
    CMD_SET_PROPERTY_UINT32 = 36,
    CMD_GET_PRIVATE = 37,
    CMD_SET_PRIVATE = 38,
    CMD_CALL_FUNCTION = 39,
    CMD_EVAL = 40,
    CMD_START_RUNTIME = 41,
    CMD_STOP_RUNTIME = 42,
    CMD_REGISTER_BUILTIN_MODULE = 43,
    CMD_GET_BUILTIN_MODULE = 44,
    CMD_SET_MODULE_HOOKS = 45,
    CMD_COMPILE_CJS = 46,
    CMD_IMPORT_MODULE = 47,
    CMD_SET_PROMISE_REJECT_HANDLER = 48,
    CMD_LOW_MEMORY_GC = 49,
    CMD_GET_STATS = 50,
    CMD_GET_STACK_TRACE = 51,
    CMD_RETHROW_REF = 52,
};

// Worker -> C++ callbacks/requests
enum ECppOp : int32_t
{
    CPP_OP_NONE = 0,
    CPP_OP_LOAD_CLASS = 1,
    CPP_OP_INVOKE_CALLBACK = 2,
    CPP_OP_INVOKE_CONSTRUCTOR = 3,
    CPP_OP_FIND_CACHED_NATIVE = 4,
    CPP_OP_ON_NATIVE_BOUND = 5,
    CPP_OP_FLUSH_FINALIZERS = 6,
    CPP_OP_HOST_LOAD_FILE = 7,
    CPP_OP_HOST_LOAD_ADDON = 8,
    CPP_OP_MALLOC = 9,
    CPP_OP_FREE = 10,
};

static constexpr uint32_t SHARED_CHANNEL_TOTAL_BYTES = 262144;
static constexpr uint32_t SHARED_CHANNEL_ARENA_OFFSET = 512;

// Shared memory IPC block in wasmMemory (SharedArrayBuffer) shared between UE GameThread and the env's JS Worker:
//   offset 0:   Turn (int32 atomic)
//   offset 4:   MsgKind (int32)
//   offset 8:   OpCode (int32)
//   offset 12:  Status (int32)
//   offset 16:  HasPendingException (int32)
//   offset 20:  ArenaTop (uint32)
//   offset 24:  Args[6] (uint64 * 6 = 48 bytes)
//   offset 72:  FloatArg (double)
//   offset 80:  Val0 (FJSValue, 24 bytes)
//   offset 104: Val1 (FJSValue, 24 bytes)
//   offset 128: Val2 (FJSValue, 24 bytes)
//   offset 512: Arena[SHARED_CHANNEL_TOTAL_BYTES - 512]
struct alignas(8) FSharedChannel
{
    int32_t Turn;
    int32_t MsgKind;
    int32_t OpCode;
    int32_t Status;
    int32_t HasPendingException;
    uint32_t ArenaTop;
    uint64_t Args[6];
    double FloatArg;
    FJSValue Val0;
    FJSValue Val1;
    FJSValue Val2;
    uint8_t Padding[SHARED_CHANNEL_ARENA_OFFSET - 152];
    uint8_t Arena[SHARED_CHANNEL_TOTAL_BYTES - SHARED_CHANNEL_ARENA_OFFSET];
};

static_assert(offsetof(FSharedChannel, Turn) == 0, "FSharedChannel::Turn offset");
static_assert(offsetof(FSharedChannel, MsgKind) == 4, "FSharedChannel::MsgKind offset");
static_assert(offsetof(FSharedChannel, OpCode) == 8, "FSharedChannel::OpCode offset");
static_assert(offsetof(FSharedChannel, Status) == 12, "FSharedChannel::Status offset");
static_assert(offsetof(FSharedChannel, HasPendingException) == 16, "FSharedChannel::HasPendingException offset");
static_assert(offsetof(FSharedChannel, ArenaTop) == 20, "FSharedChannel::ArenaTop offset");
static_assert(offsetof(FSharedChannel, Args) == 24, "FSharedChannel::Args offset");
static_assert(offsetof(FSharedChannel, FloatArg) == 72, "FSharedChannel::FloatArg offset");
static_assert(offsetof(FSharedChannel, Val0) == 80, "FSharedChannel::Val0 offset");
static_assert(offsetof(FSharedChannel, Val1) == 104, "FSharedChannel::Val1 offset");
static_assert(offsetof(FSharedChannel, Val2) == 128, "FSharedChannel::Val2 offset");
static_assert(offsetof(FSharedChannel, Arena) == SHARED_CHANNEL_ARENA_OFFSET, "FSharedChannel::Arena offset");
static_assert(sizeof(FSharedChannel) == SHARED_CHANNEL_TOTAL_BYTES, "FSharedChannel total size");

struct FFuncFinalizeRecord
{
    pesapi_function_finalize Finalize = nullptr;
    void* Data = nullptr;
};

struct FNativeBindingEntry
{
    const void* TypeId = nullptr;
    int32_t JsRefId = 0;
    bool CallFinalize = false;
    void* UserData = nullptr;
};

struct pesapi_scope__;
struct pesapi_value_ref__;

struct FPapiWasmContext
{
    int32_t EnvId = 0;
    FSharedChannel* Channel = nullptr;
    bool bInWorkerSession = false;
    const void* EnvPrivate = nullptr;
    ScriptClassRegistry* Registry = GetDefaultClassRegistry();
    pesapi_scope__* CurrentScope = nullptr;
    std::shared_ptr<int> LifeCycle = std::make_shared<int>(1);

    std::function<pesapi_value(pesapi_env Env, const char* Path, PString& OutDebugPath)> LoadFile;
    std::function<bool(pesapi_env Env, const char* Name)> LoadAddon;

    std::unordered_map<void*, std::vector<FNativeBindingEntry>> NativeCache;
    std::unordered_set<FFuncFinalizeRecord*> FuncFinalizers;
    std::unordered_set<pesapi_value_ref__*> WeakRefs;
};

struct pesapi_env_ref__
{
    explicit pesapi_env_ref__(FPapiWasmContext* InCtx) : Context(InCtx), RefCount(1), LifeCycleTracker(InCtx->LifeCycle)
    {
    }

    FPapiWasmContext* Context;
    int RefCount;
    std::weak_ptr<int> LifeCycleTracker;
};

struct pesapi_value_ref__ : pesapi_env_ref__
{
    pesapi_value_ref__(FPapiWasmContext* InCtx, int32_t InRefId, uint32_t InFieldCount)
        : pesapi_env_ref__(InCtx), JsRefId(InRefId), InternalFieldCount(InFieldCount)
    {
        for (uint32_t i = 0; i < InFieldCount; ++i)
        {
            InternalFields[i] = nullptr;
        }
    }

    int32_t JsRefId = 0;
    bool bWeak = false;
    bool bCollected = false;
    uint32_t InternalFieldCount = 0;
    void* InternalFields[1];
};

inline size_t ValueRefAllocSize(uint32_t FieldCount)
{
    size_t Size = offsetof(pesapi_value_ref__, InternalFields) + sizeof(void*) * FieldCount;
    return Size < sizeof(pesapi_value_ref__) ? sizeof(pesapi_value_ref__) : Size;
}

struct FCaughtException
{
    PString Message;
    PString MessageWithStack;
    int32_t JsExRefId = 0;
};

struct pesapi_scope__
{
    static constexpr size_t INLINE_VALUES_CAP = 3;

    explicit pesapi_scope__(FPapiWasmContext* InCtx, int32_t InJsScopeId, bool InOwnsOuterSession);

    ~pesapi_scope__();

    FJSValue* AllocValue();

    void SetCaught(const char* Msg, const char* Stack, int32_t InExRefId = 0);

    FPapiWasmContext* Context;
    pesapi_scope__* PrevScope;
    int32_t JsScopeId;
    uint32_t ValuesUsed = 0;
    FCaughtException* Caught = nullptr;
    std::vector<FJSValue*>* OverflowValues = nullptr;
    FJSValue InlineValues[INLINE_VALUES_CAP];
    bool bOwnsOuterSession = false;
};

static_assert(sizeof(pesapi_scope_memory) >= sizeof(pesapi_scope__), "sizeof(pesapi_scope__) exceeds pesapi_scope_memory");

// Callback frame written by JS Worker in Arena when invoking C++ callbacks / constructors:
//   offset 0:  FPapiWasmContext* Context
//   offset 8:  void* HolderPtr
//   offset 16: const void* HolderTypeId
//   offset 24: void* UserData
//   offset 32: int32_t Argc
//   offset 36: int32_t HasThrown
//   offset 40: FJSValue ThisVal (24 bytes)
//   offset 64: FJSValue ReturnVal (24 bytes)
//   offset 88: FJSValue Args[Argc] (24 bytes each)
struct alignas(8) FCallbackInfo
{
    FPapiWasmContext* Context;
    void* HolderPtr;
    const void* HolderTypeId;
    void* UserData;
    int32_t Argc;
    int32_t HasThrown;
    FJSValue ThisVal;
    FJSValue ReturnVal;
    FJSValue Args[1];
};

static_assert(offsetof(FCallbackInfo, Context) == 0, "FCallbackInfo::Context offset mismatch");
static_assert(offsetof(FCallbackInfo, HolderPtr) == 8, "FCallbackInfo::HolderPtr offset mismatch");
static_assert(offsetof(FCallbackInfo, HolderTypeId) == 16, "FCallbackInfo::HolderTypeId offset mismatch");
static_assert(offsetof(FCallbackInfo, UserData) == 24, "FCallbackInfo::UserData offset mismatch");
static_assert(offsetof(FCallbackInfo, Argc) == 32, "FCallbackInfo::Argc offset mismatch");
static_assert(offsetof(FCallbackInfo, HasThrown) == 36, "FCallbackInfo::HasThrown offset mismatch");
static_assert(offsetof(FCallbackInfo, ThisVal) == 40, "FCallbackInfo::ThisVal offset mismatch");
static_assert(offsetof(FCallbackInfo, ReturnVal) == 64, "FCallbackInfo::ReturnVal offset mismatch");
static_assert(offsetof(FCallbackInfo, Args) == 88, "FCallbackInfo::Args offset mismatch");

// Helper functions shared between PesapiWasmImpl.cpp and PapiBackendWasm.cpp
void SendJsCommand(FPapiWasmContext* Ctx, EJsCmd Cmd);
void CapturePendingExceptionIfAny(FPapiWasmContext* Ctx, pesapi_scope__* Scope);
uint8_t* AllocInArenaOrHeap(FSharedChannel* Ch, size_t Bytes, bool& OutHeapAllocated);
void MaterializeOwnedJSValue(FJSValue& Val);

}    // namespace wasmimpl
}    // namespace PUERTS_NAMESPACE
