/*
 * Tencent is pleased to support the open source community by making Puerts available.
 * Copyright (C) 2020 Tencent.  All rights reserved.
 * Puerts is licensed under the BSD 3-Clause License, except for the third-party components listed in the file 'LICENSE' which may
 * be subject to their corresponding license terms. This file is subject to the terms and conditions defined in file 'LICENSE',
 * which is part of this source code package.
 */

// Host JavaScript implementation of pesapi (v15) for UE 5.9+ Wasm.
// Each FScriptEnv runs in its own dedicated Web Worker (spawned on the browser main thread), communicating with the UE
// GameThread pthread Worker over a SharedArrayBuffer channel in wasmMemory. This gives each FScriptEnv:
//   - Full V8/JSC/SpiderMonkey native JIT execution
//   - An isolated globalThis / console / module realm (never colliding with Emscripten's pthread Worker)
//   - A non-blocked Worker event loop between outer pesapi scopes so Promises, async/await, dynamic import(),
//     unhandledrejection/rejectionhandled, WeakRef ClearKeptObjects, and FinalizationRegistry all execute natively.

addToLibrary({
  $PapiWasm: {
    workers: new Map(),
    workerBlobUrl: null,

    getWorkerBlobUrl() {
      if (!this.workerBlobUrl) {
        const src = `(${this.workerEntry.toString()})();\n//# sourceURL=puerts://papi_wasm_worker.js`;
        const blob = new Blob([src], { type: 'text/javascript' });
        this.workerBlobUrl = URL.createObjectURL(blob);
      }
      return this.workerBlobUrl;
    },

    spawnWorker(envId, ctxPtr, channelPtr) {
      const url = this.getWorkerBlobUrl();
      const worker = new Worker(url, { name: `PuerTS-PapiWasm-${envId}` });
      worker.onerror = (ev) => {
        console.error(`[PapiWasm#${envId}] Uncaught worker error:`, ev.message || ev);
      };
      this.workers.set(envId, worker);
      worker.postMessage({
        wasmMemory,
        envId,
        ctxPtr: Number(ctxPtr),
        channelPtr: Number(channelPtr),
      });
    },

    terminateWorker(envId) {
      const worker = this.workers.get(envId);
      if (worker) {
        this.workers.delete(envId);
        worker.terminate();
      }
    },

    // Runs inside the dedicated PuerTS-PapiWasm Web Worker (completely independent of Emscripten's runtime).
    workerEntry: function() {
      'use strict';

      const rawSetTimeout = self.setTimeout.bind(self);
      const utf8Decoder = new TextDecoder('utf-8');
      const utf8Encoder = new TextEncoder();

      // EJSTag constants (must match WasmPapiData.h)
      const JS_TAG_STRING = -9;
      const JS_TAG_STRING16 = -8;
      const JS_TAG_BUFFER = -7;
      const JS_TAG_NATIVE_OBJECT = -4;
      const JS_TAG_ARRAY = -3;
      const JS_TAG_FUNCTION = -2;
      const JS_TAG_OBJECT = -1;
      const JS_TAG_INT = 0;
      const JS_TAG_BOOL = 1;
      const JS_TAG_NULL = 2;
      const JS_TAG_UNDEFINED = 3;
      const JS_TAG_UNINITIALIZED = 4;
      const JS_TAG_FLOAT64 = 5;
      const JS_TAG_INT64 = 6;
      const JS_TAG_UINT64 = 7;

      const JS_VALUE_FLAG_NONE = 0;
      const JS_VALUE_FLAG_NEED_FREE = 1;

      // Channel Turn & MsgKind constants
      const TURN_IDLE = 0;
      const TURN_WORKER = 1;
      const TURN_CPP = 2;

      const MSG_SESSION_CMD = 1;
      const MSG_SINGLE_CMD = 2;
      const MSG_CMD_DONE = 3;
      const MSG_CALL_CPP = 4;
      const MSG_CPP_RETURN = 5;

      // EJsCmd constants
      const CMD_OPEN_SCOPE = 1;
      const CMD_CLOSE_SCOPE = 2;
      const CMD_CLOSE_OUTER_SCOPE = 3;
      const CMD_TAKE_PENDING_EXCEPTION = 4;
      const CMD_CREATE_ARRAY = 5;
      const CMD_CREATE_OBJECT = 6;
      const CMD_CREATE_BINARY = 7;
      const CMD_CREATE_FUNCTION = 8;
      const CMD_CREATE_CLASS = 9;
      const CMD_GLOBAL = 10;
      const CMD_GET_BINARY_INFO = 11;
      const CMD_GET_ARRAY_LENGTH = 12;
      const CMD_VALUE_TO_BOOL = 13;
      const CMD_VALUE_TO_INT32 = 14;
      const CMD_VALUE_TO_UINT32 = 15;
      const CMD_VALUE_TO_DOUBLE = 16;
      const CMD_VALUE_TO_INT64 = 17;
      const CMD_VALUE_TO_UINT64 = 18;
      const CMD_VALUE_TO_STRING = 19;
      const CMD_IS_INSTANCE_OF = 20;
      const CMD_NATIVE_OBJECT_TO_VALUE = 21;
      const CMD_DETACH_NATIVE_OBJECT = 22;
      const CMD_BOXING = 23;
      const CMD_UNBOXING = 24;
      const CMD_UPDATE_BOXED = 25;
      const CMD_IS_BOXED = 26;
      const CMD_THROW_ERROR = 27;
      const CMD_CREATE_VALUE_REF = 28;
      const CMD_RELEASE_VALUE_REF = 29;
      const CMD_GET_VALUE_FROM_REF = 30;
      const CMD_SET_REF_WEAK = 31;
      const CMD_SET_OWNER = 32;
      const CMD_GET_PROPERTY = 33;
      const CMD_SET_PROPERTY = 34;
      const CMD_GET_PROPERTY_UINT32 = 35;
      const CMD_SET_PROPERTY_UINT32 = 36;
      const CMD_GET_PRIVATE = 37;
      const CMD_SET_PRIVATE = 38;
      const CMD_CALL_FUNCTION = 39;
      const CMD_EVAL = 40;
      const CMD_START_RUNTIME = 41;
      const CMD_STOP_RUNTIME = 42;
      const CMD_REGISTER_BUILTIN_MODULE = 43;
      const CMD_GET_BUILTIN_MODULE = 44;
      const CMD_SET_MODULE_HOOKS = 45;
      const CMD_COMPILE_CJS = 46;
      const CMD_IMPORT_MODULE = 47;
      const CMD_SET_PROMISE_REJECT_HANDLER = 48;
      const CMD_LOW_MEMORY_GC = 49;
      const CMD_GET_STATS = 50;
      const CMD_GET_STACK_TRACE = 51;
      const CMD_RETHROW_REF = 52;

      // ECppOp constants
      const CPP_OP_LOAD_CLASS = 1;
      const CPP_OP_INVOKE_CALLBACK = 2;
      const CPP_OP_INVOKE_CONSTRUCTOR = 3;
      const CPP_OP_FIND_CACHED_NATIVE = 4;
      const CPP_OP_ON_NATIVE_BOUND = 5;
      const CPP_OP_FLUSH_FINALIZERS = 6;
      const CPP_OP_HOST_LOAD_FILE = 7;
      const CPP_OP_HOST_LOAD_ADDON = 8;
      const CPP_OP_MALLOC = 9;
      const CPP_OP_FREE = 10;

      const SHARED_CHANNEL_TOTAL_BYTES = 262144;

      const SYM_PTR = Symbol('papi_ptr');
      const SYM_TYPE = Symbol('papi_type');
      const SYM_PRIVATE = Symbol('papi_private');
      const SYM_HAS_PRIVATE = Symbol('papi_has_private');
      const SYM_OWNER = Symbol('papi_owner');
      const SYM_BOXED = Symbol('papi_boxed');

      let sharedMem = null;
      let cachedBuf = null;
      let viewU8 = null;
      let viewU16 = null;
      let viewI32 = null;
      let viewU32 = null;
      let viewF64 = null;
      let viewI64 = null;
      let viewU64 = null;

      let envId = 0;
      let chPtr = 0;
      let turnIdx = 0;

      function ensureViews() {
        const b = sharedMem.buffer;
        if (b !== cachedBuf) {
          cachedBuf = b;
          viewU8 = new origTypedArrays.Uint8Array(b);
          viewU16 = new origTypedArrays.Uint16Array(b);
          viewI32 = new origTypedArrays.Int32Array(b);
          viewU32 = new origTypedArrays.Uint32Array(b);
          viewF64 = new origTypedArrays.Float64Array(b);
          viewI64 = new origTypedArrays.BigInt64Array(b);
          viewU64 = new origTypedArrays.BigUint64Array(b);
        }
      }

      function u8() { ensureViews(); return viewU8; }
      function u16() { ensureViews(); return viewU16; }
      function i32() { ensureViews(); return viewI32; }
      function u32() { ensureViews(); return viewU32; }
      function f64() { ensureViews(); return viewF64; }
      function i64() { ensureViews(); return viewI64; }
      function u64() { ensureViews(); return viewU64; }

      function readI32(addr) { return i32()[addr / 4]; }
      function writeI32(addr, v) { i32()[addr / 4] = v | 0; }
      function readU32(addr) { return u32()[addr / 4]; }
      function writeU32(addr, v) { u32()[addr / 4] = v >>> 0; }
      function readF64(addr) { return f64()[addr / 8]; }
      function writeF64(addr, v) { f64()[addr / 8] = +v; }
      function readI64(addr) { return i64()[addr / 8]; }
      function writeI64(addr, v) { i64()[addr / 8] = typeof v === 'bigint' ? v : BigInt(Math.trunc(v)); }
      function readU64(addr) { return u64()[addr / 8]; }
      function writeU64(addr, v) { u64()[addr / 8] = typeof v === 'bigint' ? v : BigInt(Math.trunc(v)); }
      function readPtr(addr) { return Number(u64()[addr / 8]); }
      function writePtr(addr, v) { u64()[addr / 8] = BigInt(Math.trunc(Number(v) || 0)); }

      function readCString(ptr, maxLen) {
        if (!ptr) return '';
        const mem = u8();
        let end = ptr;
        if (typeof maxLen === 'number') {
          end = ptr + maxLen;
        } else {
          while (mem[end] !== 0) ++end;
        }
        if (end <= ptr) return '';
        // TextDecoder.decode rejects SharedArrayBuffer views directly, so slice into a local Uint8Array
        return utf8Decoder.decode(mem.slice(ptr, end));
      }

      function readUtf16(ptr, charLen) {
        if (!ptr || charLen <= 0) return '';
        const mem16 = u16();
        const start = ptr / 2;
        let out = '';
        for (let i = 0; i < charLen; i += 4096) {
          const end = Math.min(i + 4096, charLen);
          const chunk = new Array(end - i);
          for (let j = i; j < end; ++j) chunk[j - i] = mem16[start + j];
          out += String.fromCharCode.apply(null, chunk);
        }
        return out;
      }

      // Internal WeakMaps/WeakSets (equivalent to V8 internal fields; never trigger Proxy traps or cyclic prototype walks)
      const nativeInfoMap = new WeakMap();
      const privateDataMap = new WeakMap();
      const boxedSet = new WeakSet();
      const pinnedRanges = []; // { basePtr, len, weakAb }

      const abByteLengthGetter = Object.getOwnPropertyDescriptor(ArrayBuffer.prototype, 'byteLength').get;
      function isArrayBuffer(v) {
        if (!v || typeof v !== 'object') return false;
        try {
          abByteLengthGetter.call(v);
          return true;
        } catch (_e) {
          return false;
        }
      }

      function getBinaryByteLength(v) {
        if (ArrayBuffer.isView(v)) return v.byteLength;
        return abByteLengthGetter.call(v);
      }

      function safeInstanceOf(obj, ctor) {
        if (!obj || (typeof obj !== 'object' && typeof obj !== 'function') || typeof ctor !== 'function') {
          return false;
        }
        const targetProto = ctor.prototype;
        if (!targetProto || (typeof targetProto !== 'object' && typeof targetProto !== 'function')) {
          return false;
        }
        let cur = obj;
        for (let depth = 0; depth < 64; ++depth) {
          let next;
          try {
            next = Object.getPrototypeOf(cur);
          } catch (_e) {
            return false;
          }
          if (!next) return false;
          if (next === targetProto) return true;
          if (next === cur || next === obj) return false;
          cur = next;
        }
        return false;
      }

      function safeIsError(v) {
        return safeInstanceOf(v, Error) || Object.prototype.toString.call(v) === '[object Error]';
      }

      // External ArrayBuffers mapped to C++ memory { ptr, len, sourceWeakAb, sourceByteOffset }
      const externalBuffers = new WeakMap();
      const origTypedArrays = {};
      {
        const taNames = [
          'Uint8Array', 'Int8Array', 'Uint8ClampedArray',
          'Int16Array', 'Uint16Array', 'Int32Array', 'Uint32Array',
          'Float32Array', 'Float64Array', 'BigInt64Array', 'BigUint64Array'
        ];
        function syncExternalToTarget(targetBuffer, extInfo) {
          const srcAb = extInfo.sourceWeakAb ? extInfo.sourceWeakAb.deref() : undefined;
          if (srcAb) {
            const slice = new origTypedArrays.Uint8Array(srcAb, extInfo.sourceByteOffset, extInfo.len);
            u8().set(slice, extInfo.ptr);
            new origTypedArrays.Uint8Array(targetBuffer).set(slice);
          } else {
            const cur = u8().subarray(extInfo.ptr, extInfo.ptr + extInfo.len);
            new origTypedArrays.Uint8Array(targetBuffer).set(cur);
          }
        }
        function syncTargetToExternal(targetBuffer, extInfo) {
          const updated = new origTypedArrays.Uint8Array(targetBuffer, 0, extInfo.len);
          u8().set(updated, extInfo.ptr);
          const srcAb = extInfo.sourceWeakAb ? extInfo.sourceWeakAb.deref() : undefined;
          if (srcAb) {
            new origTypedArrays.Uint8Array(srcAb, extInfo.sourceByteOffset, extInfo.len).set(updated);
          }
        }
        function wrapExternalView(view, extInfo) {
          return new Proxy(view, {
            get(target, prop, receiver) {
              syncExternalToTarget(target.buffer, extInfo);
              const val = Reflect.get(target, prop, target);
              if (typeof val === 'function') {
                if (prop === 'subarray') {
                  return function(...args) {
                    return wrapExternalView(target.subarray(...args), extInfo);
                  };
                }
                if (prop === 'set' || prop === 'fill' || prop === 'copyWithin' || prop === 'reverse' || prop === 'sort') {
                  return function(...args) {
                    const res = val.apply(target, args);
                    syncTargetToExternal(target.buffer, extInfo);
                    return res === target ? receiver : res;
                  };
                }
                return val.bind(target);
              }
              return val;
            },
            set(target, prop, value) {
              syncExternalToTarget(target.buffer, extInfo);
              const ok = Reflect.set(target, prop, value, target);
              if (ok) {
                syncTargetToExternal(target.buffer, extInfo);
              }
              return ok;
            }
          });
        }
        for (const name of taNames) {
          const Orig = globalThis[name];
          origTypedArrays[name] = Orig;
          globalThis[name] = new Proxy(Orig, {
            construct(target, args, newTarget) {
              const inst = Reflect.construct(target, args, newTarget);
              if (args.length > 0 && args[0] && typeof args[0] === 'object') {
                const extInfo = externalBuffers.get(args[0]);
                if (extInfo) return wrapExternalView(inst, extInfo);
              }
              return inst;
            }
          });
        }
      }

      // Wrap Promise to match V8's kPromiseRejectAfterResolved (2) and kPromiseResolveAfterResolved (3), and tag sync Promise.resolve
      const OrigPromise = globalThis.Promise;
      const WrappedPromise = new Proxy(OrigPromise, {
        construct(target, args, newTarget) {
          const exec = args[0];
          if (typeof exec !== 'function') {
            return Reflect.construct(target, args, newTarget === WrappedPromise ? target : newTarget);
          }
          let settled = false;
          let pRef;
          const p = Reflect.construct(target, [(res, rej) => {
            exec(
              (v) => {
                if (settled) {
                  if (env.promiseRejectHandler) {
                    try { env.promiseRejectHandler(3, pRef, v); } catch (_e) {}
                  }
                  return;
                }
                settled = true;
                res(v);
              },
              (e) => {
                if (settled) {
                  if (env.promiseRejectHandler) {
                    try { env.promiseRejectHandler(2, pRef, e); } catch (_e) {}
                  }
                  return;
                }
                settled = true;
                rej(e);
              }
            );
          }], newTarget === WrappedPromise ? target : newTarget);
          pRef = p;
          return p;
        }
      });
      const origPromiseResolve = OrigPromise.resolve.bind(OrigPromise);
      OrigPromise.resolve = function(v) {
        const p = origPromiseResolve(v);
        if (!(v && (typeof v === 'object' || typeof v === 'function') && typeof v.then === 'function')) {
          try {
            Object.defineProperty(p, '__papiSyncResolved', { value: true, configurable: true });
            Object.defineProperty(p, '__papiSyncValue', { value: v, configurable: true });
          } catch (_e) {}
        }
        return p;
      };
      globalThis.Promise = WrappedPromise;

      self.addEventListener('unhandledrejection', (ev) => {
        if (env.promiseRejectHandler) {
          ev.preventDefault();
          try { env.promiseRejectHandler(0, ev.promise, ev.reason); } catch (_e) {}
        }
      });
      self.addEventListener('rejectionhandled', (ev) => {
        if (env.promiseRejectHandler) {
          ev.preventDefault();
          try { env.promiseRejectHandler(1, ev.promise, undefined); } catch (_e) {}
        }
      });

      globalThis.__papiWasmDynamicImport = function(specifier, referrer) {
        return env.importModuleAsync(String(specifier), referrer ? String(referrer) : '');
      };

      // Arena & C++ heap helpers
      function allocInArenaOrCppHeap(byteLen) {
        const aligned = Math.max(8, (byteLen + 7) & ~7);
        const curTop = readU32(chPtr + 20);
        if (curTop + aligned <= SHARED_CHANNEL_TOTAL_BYTES) {
          writeU32(chPtr + 20, curTop + aligned);
          return { ptr: chPtr + curTop, heap: false };
        }
        const heapPtr = cppMalloc(aligned);
        return { ptr: heapPtr, heap: true };
      }

      function writeUtf8ToChannel(str) {
        const bytes = utf8Encoder.encode(String(str));
        const alloc = allocInArenaOrCppHeap(bytes.byteLength + 1);
        u8().set(bytes, alloc.ptr);
        u8()[alloc.ptr + bytes.byteLength] = 0;
        return { ptr: alloc.ptr, len: bytes.byteLength, heap: alloc.heap };
      }

      function writeUtf16ToChannel(str) {
        const s = String(str);
        const len = s.length;
        const alloc = allocInArenaOrCppHeap((len + 1) * 2);
        const mem16 = u16();
        const base = alloc.ptr / 2;
        for (let i = 0; i < len; ++i) {
          mem16[base + i] = s.charCodeAt(i);
        }
        mem16[base + len] = 0;
        return { ptr: alloc.ptr, len, heap: alloc.heap };
      }

      // Synchronous Worker -> C++ call (handles nested C++ -> JS commands seamlessly)
      function callCpp(cppOp, a0 = 0, a1 = 0, a2 = 0, a3 = 0) {
        writeI32(chPtr + 4, MSG_CALL_CPP);
        writeI32(chPtr + 8, cppOp);
        writePtr(chPtr + 24, a0);
        writePtr(chPtr + 32, a1);
        writePtr(chPtr + 40, a2);
        writePtr(chPtr + 48, a3);

        Atomics.store(i32(), turnIdx, TURN_CPP);
        Atomics.notify(i32(), turnIdx, 1);

        while (true) {
          let spin = 0;
          while (Atomics.load(i32(), turnIdx) === TURN_CPP && ++spin < 2000) {}
          while (Atomics.load(i32(), turnIdx) === TURN_CPP) {
            Atomics.wait(i32(), turnIdx, TURN_CPP, 50);
          }
          const msgKind = readI32(chPtr + 4);
          if (msgKind === MSG_CPP_RETURN) {
            return readI32(chPtr + 12);
          }
          if (msgKind === MSG_SESSION_CMD || msgKind === MSG_SINGLE_CMD) {
            // Re-entrant C++ -> JS command inside callback!
            const nestedCmd = readI32(chPtr + 8);
            executeSyncCommand(nestedCmd);
            writeI32(chPtr + 4, MSG_CMD_DONE);
            Atomics.store(i32(), turnIdx, TURN_CPP);
            Atomics.notify(i32(), turnIdx, 1);
          }
        }
      }

      function cppMalloc(bytes) {
        callCpp(CPP_OP_MALLOC, bytes);
        return readPtr(chPtr + 32);
      }

      function cppFree(ptr) {
        if (ptr) callCpp(CPP_OP_FREE, ptr);
      }

      // Dynamic import() rewriter & ESM (.mjs) transformer
      function rewriteDynamicImports(source, referrerPath) {
        if (source.indexOf('import') === -1) return source;
        const refJson = JSON.stringify(referrerPath || '');
        let out = '';
        let i = 0;
        const n = source.length;
        while (i < n) {
          const ch = source[i];
          if (ch === "'" || ch === '"' || ch === '`') {
            const quote = ch;
            out += ch;
            ++i;
            while (i < n) {
              const c = source[i];
              out += c;
              ++i;
              if (c === '\\' && i < n) out += source[i++];
              else if (c === quote) break;
            }
            continue;
          }
          if (ch === '/' && i + 1 < n && source[i + 1] === '/') {
            while (i < n && source[i] !== '\n') out += source[i++];
            continue;
          }
          if (ch === '/' && i + 1 < n && source[i + 1] === '*') {
            out += '/*';
            i += 2;
            while (i < n && !(source[i] === '*' && source[i + 1] === '/')) out += source[i++];
            if (i < n) { out += '*/'; i += 2; }
            continue;
          }
          if (ch === 'i' && source.startsWith('import', i)) {
            const prev = i > 0 ? source[i - 1] : '';
            const next = i + 6 < n ? source[i + 6] : '';
            const prevIsIdent = /[A-Za-z0-9_$]/.test(prev) || prev === '.';
            const nextIsIdent = /[A-Za-z0-9_$]/.test(next);
            if (!prevIsIdent && !nextIsIdent) {
              let j = i + 6;
              while (j < n && /\s/.test(source[j])) ++j;
              if (j < n && source[j] === '(') {
                let depth = 1;
                let k = j + 1;
                while (k < n && depth > 0) {
                  const c = source[k];
                  if (c === "'" || c === '"' || c === '`') {
                    const q = c;
                    ++k;
                    while (k < n) {
                      if (source[k] === '\\') { k += 2; continue; }
                      if (source[k++] === q) break;
                    }
                    continue;
                  }
                  if (c === '(') ++depth;
                  else if (c === ')') --depth;
                  ++k;
                }
                if (depth === 0) {
                  const argExpr = source.slice(j + 1, k - 1);
                  const rewrittenArg = rewriteDynamicImports(argExpr, referrerPath);
                  out += `__papiWasmDynamicImport((${rewrittenArg}), ${refJson})`;
                  i = k;
                  continue;
                }
              }
            }
          }
          out += ch;
          ++i;
        }
        return out;
      }

      function transformEsm(source, url) {
        let code = source;
        if (code.charCodeAt(0) === 0xFEFF) code = code.slice(1);
        const imports = [];
        const liveGetters = new Map();
        const lines = code.split(/\r?\n/);
        const bodyLines = [];
        let hasTopLevelAwait = false;

        for (let idx = 0; idx < lines.length; ++idx) {
          const rawLine = lines[idx];
          const trimmed = rawLine.trim();
          if (trimmed.startsWith('//') || trimmed === '') {
            bodyLines.push(rawLine);
            continue;
          }
          let m;
          if ((m = /^import\s+\*\s+as\s+([A-Za-z_$][\w$]*)\s+from\s+(['"][^'"]+['"])\s*;?$/.exec(trimmed))) {
            imports.push({ spec: m[2].slice(1, -1), code: `const ${m[1]} = __esmImport(${m[2]});` });
            bodyLines.push('');
            continue;
          }
          if ((m = /^import\s+([A-Za-z_$][\w$]*)\s*,\s*\{([^}]*)\}\s*from\s+(['"][^'"]+['"])\s*;?$/.exec(trimmed))) {
            const defLocal = m[1];
            const named = m[2].split(',').map(s => s.trim()).filter(Boolean).map(s => {
              const parts = s.split(/\s+as\s+/);
              return parts.length === 2 ? `${parts[0].trim()}: ${parts[1].trim()}` : parts[0].trim();
            }).join(', ');
            const tmp = `__imp_${idx}`;
            imports.push({
              spec: m[3].slice(1, -1),
              code: `const ${tmp} = __esmImport(${m[3]}); const ${defLocal} = ${tmp}.default; const { ${named} } = ${tmp};`
            });
            bodyLines.push('');
            continue;
          }
          if ((m = /^import\s+\{([^}]*)\}\s*from\s+(['"][^'"]+['"])\s*;?$/.exec(trimmed))) {
            const named = m[1].split(',').map(s => s.trim()).filter(Boolean).map(s => {
              const parts = s.split(/\s+as\s+/);
              return parts.length === 2 ? `${parts[0].trim()}: ${parts[1].trim()}` : parts[0].trim();
            }).join(', ');
            imports.push({ spec: m[2].slice(1, -1), code: `const { ${named} } = __esmImport(${m[2]});` });
            bodyLines.push('');
            continue;
          }
          if ((m = /^import\s+([A-Za-z_$][\w$]*)\s+from\s+(['"][^'"]+['"])\s*;?$/.exec(trimmed))) {
            imports.push({ spec: m[2].slice(1, -1), code: `const ${m[1]} = __esmImport(${m[2]}).default;` });
            bodyLines.push('');
            continue;
          }
          if ((m = /^import\s+(['"][^'"]+['"])\s*;?$/.exec(trimmed))) {
            imports.push({ spec: m[1].slice(1, -1), code: `__esmImport(${m[1]});` });
            bodyLines.push('');
            continue;
          }
          if ((m = /^export\s+\{([^}]*)\}\s*from\s+(['"][^'"]+['"])\s*;?$/.exec(trimmed))) {
            const tmp = `__reexp_${idx}`;
            imports.push({ spec: m[2].slice(1, -1), code: `const ${tmp} = __esmImport(${m[2]});` });
            const specs = m[1].split(',').map(s => s.trim()).filter(Boolean);
            for (const sp of specs) {
              const parts = sp.split(/\s+as\s+/);
              liveGetters.set((parts[1] || parts[0]).trim(), `${tmp}[${JSON.stringify(parts[0].trim())}]`);
            }
            bodyLines.push('');
            continue;
          }
          if ((m = /^export\s+\*\s+from\s+(['"][^'"]+['"])\s*;?$/.exec(trimmed))) {
            const tmp = `__star_${idx}`;
            imports.push({ spec: m[1].slice(1, -1), code: `const ${tmp} = __esmImport(${m[1]}); __esmExportStar(${tmp});` });
            bodyLines.push('');
            continue;
          }
          if ((m = /^export\s+\{([^}]*)\}\s*;?$/.exec(trimmed))) {
            const specs = m[1].split(',').map(s => s.trim()).filter(Boolean);
            for (const sp of specs) {
              const parts = sp.split(/\s+as\s+/);
              liveGetters.set((parts[1] || parts[0]).trim(), parts[0].trim());
            }
            bodyLines.push('');
            continue;
          }
          if ((m = /^export\s+default\s+function\s+([A-Za-z_$][\w$]*)\s*\(/.exec(trimmed))) {
            liveGetters.set('default', m[1]);
            bodyLines.push(rawLine.replace(/^\s*export\s+default\s+/, ''));
            continue;
          }
          if ((m = /^export\s+default\s+class\s+([A-Za-z_$][\w$]*)/.exec(trimmed))) {
            liveGetters.set('default', m[1]);
            bodyLines.push(rawLine.replace(/^\s*export\s+default\s+/, ''));
            continue;
          }
          if (/^export\s+default\s+/.test(trimmed)) {
            liveGetters.set('default', '__esm_default');
            bodyLines.push(rawLine.replace(/^\s*export\s+default\s+/, 'const __esm_default = '));
            continue;
          }
          if ((m = /^export\s+(const|let|var)\s+([A-Za-z_$][\w$]*)(\s*=.*)$/.exec(trimmed))) {
            liveGetters.set(m[2], m[2]);
            bodyLines.push(rawLine.replace(/^\s*export\s+/, ''));
            if (/\bawait\b/.test(m[3])) hasTopLevelAwait = true;
            continue;
          }
          if ((m = /^export\s+(?:async\s+)?function\s+([A-Za-z_$][\w$]*)/.exec(trimmed))) {
            liveGetters.set(m[1], m[1]);
            bodyLines.push(rawLine.replace(/^\s*export\s+/, ''));
            continue;
          }
          if ((m = /^export\s+class\s+([A-Za-z_$][\w$]*)/.exec(trimmed))) {
            liveGetters.set(m[1], m[1]);
            bodyLines.push(rawLine.replace(/^\s*export\s+/, ''));
            continue;
          }
          if (/^export\b/.test(trimmed)) {
            bodyLines.push(rawLine.replace(/^\s*export\s+/, ''));
            continue;
          }
          if (/\bawait\b/.test(trimmed) && !/\basync\b/.test(trimmed)) {
            hasTopLevelAwait = true;
          }
          bodyLines.push(rawLine);
        }

        let transformedBody = bodyLines.join('\n').replace(/\bimport\.meta\b/g, '__import_meta');
        transformedBody = rewriteDynamicImports(transformedBody, url);

        const header = imports.map(x => x.code).join('\n');
        const defineGetters = [];
        for (const expKey of Array.from(liveGetters.keys()).sort()) {
          const expr = liveGetters.get(expKey);
          defineGetters.push(
            `Object.defineProperty(__esmNs, ${JSON.stringify(expKey)}, { enumerable: true, configurable: false, get: () => ${expr} });`
          );
        }
        const fullCode = `'use strict';\n${header}\n${transformedBody}\n${defineGetters.join('\n')}\n//# sourceURL=${url}`;
        return { imports: imports.map(x => x.spec), hasTopLevelAwait, fullCode };
      }

      class HandleTable {
        constructor() {
          this.items = [undefined];
          this.freeList = [];
        }
        add(val) {
          if (this.freeList.length > 0) {
            const idx = this.freeList.pop();
            this.items[idx] = val;
            return idx;
          }
          this.items.push(val);
          return this.items.length - 1;
        }
        get(idx) { return this.items[idx]; }
        remove(idx) {
          if (idx > 0 && idx < this.items.length) {
            this.items[idx] = undefined;
            this.freeList.push(idx);
          }
        }
      }

      const env = {
        ctxPtr: 0,
        scopes: [],
        nextScopeId: 1,
        scopeMap: new Map(),
        refs: new HandleTable(),
        nativeWeakMap: new Map(),
        nextNativeRefId: 1,
        finalizerQueue: [],
        pendingError: null,
        hasPendingError: false,

        typeIdToCtor: new Map(),
        ptrClassCtor: null,

        builtinModules: new Map(),
        esmCache: new Map(),
        requireHook: null,
        resolveHook: null,
        promiseRejectHandler: null,

        gcProbeDone: false,
        nativeFinalizerRegistry: null,
        funcFinalizerRegistry: null,
        weakRefFinalizerRegistry: null,
        abFinalizerRegistry: null,

        init(inCtxPtr) {
          this.ctxPtr = inCtxPtr;
          const sharedRegistry = new FinalizationRegistry((held) => {
            if (typeof held === 'number') {
              this.finalizerQueue.push({ kind: 4, ptr: held });
            } else if (held && held.kind === 0) {
              this.gcProbeDone = true;
            } else if (held) {
              this.finalizerQueue.push(held);
            }
          });
          this.nativeFinalizerRegistry = sharedRegistry;
          this.funcFinalizerRegistry = sharedRegistry;
          this.weakRefFinalizerRegistry = sharedRegistry;
          this.abFinalizerRegistry = sharedRegistry;
        },

        openScope() {
          const id = this.nextScopeId++;
          const sc = { id, values: [undefined] };
          this.scopes.push(sc);
          this.scopeMap.set(id, sc);
          return id;
        },

        closeScope(id) {
          const sc = this.scopeMap.get(id);
          if (!sc) return;
          this.scopeMap.delete(id);
          sc.values.length = 0;
          if (this.scopes.length > 0 && this.scopes[this.scopes.length - 1] === sc) {
            this.scopes.pop();
          } else {
            const idx = this.scopes.indexOf(sc);
            if (idx >= 0) this.scopes.splice(idx, 1);
          }
        },

        pushScoped(val) {
          if (this.scopes.length === 0) this.openScope();
          const sIdx = this.scopes.length - 1;
          const arr = this.scopes[sIdx].values;
          const vIdx = arr.length;
          arr.push(val);
          return ((sIdx + 1) << 20) | vIdx;
        },

        getScoped(encoded) {
          const sIdx = (encoded >>> 20) - 1;
          const vIdx = encoded & 0xFFFFF;
          if (sIdx >= 0 && sIdx < this.scopes.length) {
            return this.scopes[sIdx].values[vIdx];
          }
          return undefined;
        },

        setException(errObj) {
          this.hasPendingError = true;
          this.pendingError = errObj;
          writeI32(chPtr + 16, 1);
        },

        clearAndTakeException() {
          const e = this.pendingError;
          this.hasPendingError = false;
          this.pendingError = null;
          writeI32(chPtr + 16, 0);
          return e;
        },

        flushFinalizersToCpp() {
          if (this.finalizerQueue.length === 0) return;
          const items = this.finalizerQueue.splice(0, this.finalizerQueue.length);
          const cppItems = [];
          for (const item of items) {
            if (item.kind === 1) {
              this.nativeWeakMap.delete(item.jsRefId);
              cppItems.push(item);
            } else if (item.kind === 2) {
              cppItems.push(item);
            } else if (item.kind === 3) {
              this.refs.remove(item.refId);
              cppItems.push(item);
            } else if (item.kind === 4) {
              for (let idx = pinnedRanges.length - 1; idx >= 0; --idx) {
                if (pinnedRanges[idx].basePtr === item.ptr) pinnedRanges.splice(idx, 1);
              }
              cppFree(item.ptr);
            }
          }
          if (cppItems.length === 0) return;
          const savedTop = readU32(chPtr + 20);
          const alloc = allocInArenaOrCppHeap(cppItems.length * 32);
          const base = alloc.ptr;
          for (let i = 0; i < cppItems.length; ++i) {
            const it = cppItems[i];
            const off = base + i * 32;
            writePtr(off + 0, it.kind);
            writePtr(off + 8, it.a || 0);
            writePtr(off + 16, it.b || 0);
            writePtr(off + 24, it.c || 0);
          }
          callCpp(CPP_OP_FLUSH_FINALIZERS, cppItems.length, base);
          if (alloc.heap) cppFree(base);
          writeU32(chPtr + 20, savedTop);
        },

        readJSValue(valAddr) {
          if (!valAddr) return undefined;
          const tag = readI32(valAddr + 16);
          switch (tag) {
            case JS_TAG_UNDEFINED:
            case JS_TAG_UNINITIALIZED:
              return undefined;
            case JS_TAG_NULL:
              return null;
            case JS_TAG_BOOL:
              return readI32(valAddr) !== 0;
            case JS_TAG_INT:
              return readI32(valAddr);
            case JS_TAG_FLOAT64:
              return readF64(valAddr);
            case JS_TAG_INT64:
              return readI64(valAddr);
            case JS_TAG_UINT64:
              return readU64(valAddr);
            case JS_TAG_STRING: {
              const p = readPtr(valAddr);
              const len = readPtr(valAddr + 8);
              return len === 0 ? '' : readCString(p, len);
            }
            case JS_TAG_STRING16: {
              const p = readPtr(valAddr);
              const charLen = readPtr(valAddr + 8);
              return readUtf16(p, charLen);
            }
            case JS_TAG_OBJECT:
            case JS_TAG_ARRAY:
            case JS_TAG_FUNCTION:
            case JS_TAG_BUFFER:
              return this.getScoped(readI32(valAddr));
            case JS_TAG_NATIVE_OBJECT: {
              const flags = readI32(valAddr + 20);
              const h = flags >>> 2;
              if (h !== 0) return this.getScoped(h);
              const ptr = readPtr(valAddr);
              const typeId = readPtr(valAddr + 8);
              const refId = callCpp(CPP_OP_FIND_CACHED_NATIVE, typeId, ptr);
              if (refId) {
                const wr = this.nativeWeakMap.get(refId);
                if (wr) return wr.deref();
              }
              return undefined;
            }
            default:
              return undefined;
          }
        },

        writeJSValue(jsVal, valAddr) {
          writeU64(valAddr, 0n);
          writeU64(valAddr + 8, 0n);
          writeI32(valAddr + 20, 0);

          if (jsVal === undefined) {
            writeI32(valAddr + 16, JS_TAG_UNDEFINED);
            return;
          }
          if (jsVal === null) {
            writeI32(valAddr + 16, JS_TAG_NULL);
            return;
          }
          const t = typeof jsVal;
          if (t === 'boolean') {
            writeI32(valAddr, jsVal ? 1 : 0);
            writeI32(valAddr + 16, JS_TAG_BOOL);
            return;
          }
          if (t === 'number') {
            if (Number.isInteger(jsVal) && !Object.is(jsVal, -0) && jsVal >= -2147483648 && jsVal <= 2147483647) {
              writeI32(valAddr, jsVal);
              writeI32(valAddr + 16, JS_TAG_INT);
            } else {
              writeF64(valAddr, jsVal);
              writeI32(valAddr + 16, JS_TAG_FLOAT64);
            }
            return;
          }
          if (t === 'bigint') {
            if (jsVal >= 0n && jsVal > 9223372036854775807n) {
              writeU64(valAddr, BigInt.asUintN(64, jsVal));
              writeI32(valAddr + 16, JS_TAG_UINT64);
            } else {
              writeI64(valAddr, BigInt.asIntN(64, jsVal));
              writeI32(valAddr + 16, JS_TAG_INT64);
            }
            return;
          }
          if (t === 'string') {
            const w = writeUtf16ToChannel(jsVal);
            writePtr(valAddr, w.ptr);
            writePtr(valAddr + 8, w.len);
            writeI32(valAddr + 16, JS_TAG_STRING16);
            writeI32(valAddr + 20, w.heap ? JS_VALUE_FLAG_NEED_FREE : JS_VALUE_FLAG_NONE);
            return;
          }
          if (t === 'function') {
            const h = this.pushScoped(jsVal);
            writeI32(valAddr, h);
            writeI32(valAddr + 16, JS_TAG_FUNCTION);
            return;
          }
          if (t === 'object') {
            const nativeInfo = nativeInfoMap.get(jsVal);
            if (nativeInfo !== undefined) {
              const h = this.pushScoped(jsVal);
              writePtr(valAddr, nativeInfo.ptr);
              writePtr(valAddr + 8, nativeInfo.typeId);
              writeI32(valAddr + 16, JS_TAG_NATIVE_OBJECT);
              writeI32(valAddr + 20, h << 2);
              return;
            }
            if (Array.isArray(jsVal)) {
              const h = this.pushScoped(jsVal);
              writeI32(valAddr, h);
              writeI32(valAddr + 16, JS_TAG_ARRAY);
              return;
            }
            if (ArrayBuffer.isView(jsVal) || isArrayBuffer(jsVal)) {
              const h = this.pushScoped(jsVal);
              writeI32(valAddr, h);
              writePtr(valAddr + 8, getBinaryByteLength(jsVal));
              writeI32(valAddr + 16, JS_TAG_BUFFER);
              return;
            }
            const h = this.pushScoped(jsVal);
            writeI32(valAddr, h);
            writeI32(valAddr + 16, JS_TAG_OBJECT);
            return;
          }
          const h = this.pushScoped(Object(jsVal));
          writeI32(valAddr, h);
          writeI32(valAddr + 16, JS_TAG_OBJECT);
        },

        freeHeapStringInSlot(slotAddr) {
          const flags = readI32(slotAddr + 20);
          if (flags & JS_VALUE_FLAG_NEED_FREE) {
            const p = readPtr(slotAddr);
            if (p) cppFree(p);
            writeI32(slotAddr + 20, 0);
          }
        },

        makeNativeCallback(callbackPtr, dataPtr, methodName) {
          const envRef = this;
          const fn = function(...args) {
            if (new.target) {
              throw new TypeError(`${methodName || 'function'} is not a constructor`);
            }
            const scopeId = envRef.openScope();
            const savedTop = readU32(chPtr + 20);
            const argc = args.length;
            const infoAlloc = allocInArenaOrCppHeap(88 + argc * 24);
            const infoPtr = infoAlloc.ptr;
            try {
              writePtr(infoPtr + 0, envRef.ctxPtr);
              let holderPtr = 0;
              let holderTypeId = 0;
              if (this !== null && this !== undefined && (typeof this === 'object' || typeof this === 'function')) {
                const holderInfo = nativeInfoMap.get(this);
                if (holderInfo !== undefined) {
                  holderPtr = holderInfo.ptr;
                  holderTypeId = holderInfo.typeId;
                }
              }
              writePtr(infoPtr + 8, holderPtr);
              writePtr(infoPtr + 16, holderTypeId);
              writePtr(infoPtr + 24, dataPtr);
              writeI32(infoPtr + 32, argc);
              writeI32(infoPtr + 36, 0);
              envRef.writeJSValue(this, infoPtr + 40);
              writeU64(infoPtr + 64, 0n);
              writeU64(infoPtr + 72, 0n);
              writeI32(infoPtr + 80, JS_TAG_UNDEFINED);
              writeI32(infoPtr + 84, 0);

              for (let i = 0; i < argc; ++i) {
                envRef.writeJSValue(args[i], infoPtr + 88 + i * 24);
              }

              callCpp(CPP_OP_INVOKE_CALLBACK, callbackPtr, infoPtr);

              if (readI32(infoPtr + 36) !== 0 || envRef.hasPendingError) {
                const errObj = envRef.clearAndTakeException() || new Error('Native callback error');
                throw errObj;
              }
              return envRef.readJSValue(infoPtr + 64);
            } finally {
              envRef.freeHeapStringInSlot(infoPtr + 40);
              envRef.freeHeapStringInSlot(infoPtr + 64);
              for (let i = 0; i < argc; ++i) {
                envRef.freeHeapStringInSlot(infoPtr + 88 + i * 24);
              }
              if (infoAlloc.heap) cppFree(infoPtr);
              writeU32(chPtr + 20, savedTop);
              envRef.closeScope(scopeId);
            }
          };
          Object.defineProperty(fn, 'name', { value: methodName || '', configurable: true });
          return fn;
        },

        getPtrClass() {
          if (!this.ptrClassCtor) {
            const PtrCtor = function() {};
            Object.defineProperty(PtrCtor, 'name', { value: '', configurable: true });
            this.ptrClassCtor = PtrCtor;
          }
          return this.ptrClassCtor;
        },

        loadOrCreateClass(typeId) {
          const tid = Number(typeId);
          if (this.typeIdToCtor.has(tid)) {
            return this.typeIdToCtor.get(tid);
          }

          const savedTop = readU32(chPtr + 20);
          const found = callCpp(CPP_OP_LOAD_CLASS, tid);
          if (!found) {
            writeU32(chPtr + 20, savedTop);
            return undefined;
          }

          const bufPtr = readPtr(chPtr + 32);
          const bufHeap = readPtr(chPtr + 40) !== 0;

          // Parse serialized JSClassDefinition before recursive SuperTypeId loading reuses Arena
          const defPtr = readPtr(bufPtr + 0);
          const superTypeId = readPtr(bufPtr + 8);
          const clsDataPtr = readPtr(bufPtr + 16);
          const scriptNamePtr = readPtr(bufPtr + 24);
          const hasInit = readU32(bufPtr + 32) !== 0;
          const methodCnt = readU32(bufPtr + 36);
          const funcCnt = readU32(bufPtr + 40);
          const propCnt = readU32(bufPtr + 44);
          const varCnt = readU32(bufPtr + 48);
          const scriptName = scriptNamePtr ? readCString(scriptNamePtr) : '';

          const methods = [];
          const funcs = [];
          const props = [];
          const vars = [];

          let cur = bufPtr + 56;
          for (let i = 0; i < methodCnt; ++i, cur += 24) {
            methods.push({ name: readCString(readPtr(cur)), cb: readPtr(cur + 8), data: readPtr(cur + 16) });
          }
          for (let i = 0; i < funcCnt; ++i, cur += 24) {
            funcs.push({ name: readCString(readPtr(cur)), cb: readPtr(cur + 8), data: readPtr(cur + 16) });
          }
          for (let i = 0; i < propCnt; ++i, cur += 40) {
            props.push({
              name: readCString(readPtr(cur)),
              getter: readPtr(cur + 8), getterData: readPtr(cur + 16),
              setter: readPtr(cur + 24), setterData: readPtr(cur + 32)
            });
          }
          for (let i = 0; i < varCnt; ++i, cur += 40) {
            vars.push({
              name: readCString(readPtr(cur)),
              getter: readPtr(cur + 8), getterData: readPtr(cur + 16),
              setter: readPtr(cur + 24), setterData: readPtr(cur + 32)
            });
          }

          if (bufHeap) cppFree(bufPtr);
          writeU32(chPtr + 20, savedTop);

          const envRef = this;
          const Ctor = function(...args) {
            const selfObj = this;
            const newTarget = new.target;
            if (!newTarget) {
              throw new Error('only call as Construct is supported!');
            }
            if (hasInit) {
              const scopeId = envRef.openScope();
              const ctorSavedTop = readU32(chPtr + 20);
              const argc = args.length;
              const infoAlloc = allocInArenaOrCppHeap(88 + argc * 24);
              const infoPtr = infoAlloc.ptr;
              try {
                writePtr(infoPtr + 0, envRef.ctxPtr);
                writePtr(infoPtr + 8, 0);
                writePtr(infoPtr + 16, 0);
                writePtr(infoPtr + 24, clsDataPtr);
                writeI32(infoPtr + 32, argc);
                writeI32(infoPtr + 36, 0);
                envRef.writeJSValue(selfObj, infoPtr + 40);
                writeU64(infoPtr + 64, 0n);
                writeU64(infoPtr + 72, 0n);
                writeI32(infoPtr + 80, JS_TAG_UNDEFINED);
                writeI32(infoPtr + 84, 0);
                for (let i = 0; i < argc; ++i) {
                  envRef.writeJSValue(args[i], infoPtr + 88 + i * 24);
                }

                callCpp(CPP_OP_INVOKE_CONSTRUCTOR, defPtr, infoPtr);
                const nativePtr = readPtr(chPtr + 40);

                if (readI32(infoPtr + 36) !== 0 || envRef.hasPendingError) {
                  const errObj = envRef.clearAndTakeException() || new Error('Constructor failed');
                  throw errObj;
                }
                if (nativePtr) {
                  envRef.bindNativeInstance(selfObj, tid, nativePtr, true);
                }
              } finally {
                envRef.freeHeapStringInSlot(infoPtr + 40);
                for (let i = 0; i < argc; ++i) {
                  envRef.freeHeapStringInSlot(infoPtr + 88 + i * 24);
                }
                if (infoAlloc.heap) cppFree(infoPtr);
                writeU32(chPtr + 20, ctorSavedTop);
                envRef.closeScope(scopeId);
              }
            }
            return selfObj;
          };

          Object.defineProperty(Ctor, 'name', { value: scriptName, configurable: true });
          this.typeIdToCtor.set(tid, Ctor);

          for (const p of props) {
            Object.defineProperty(Ctor.prototype, p.name, {
              get: p.getter ? this.makeNativeCallback(p.getter, p.getterData, `get ${p.name}`) : undefined,
              set: p.setter ? this.makeNativeCallback(p.setter, p.setterData, `set ${p.name}`) : undefined,
              enumerable: true,
              configurable: false,
            });
          }
          for (const v of vars) {
            Object.defineProperty(Ctor, v.name, {
              get: v.getter ? this.makeNativeCallback(v.getter, v.getterData, `get ${v.name}`) : undefined,
              set: v.setter ? this.makeNativeCallback(v.setter, v.setterData, `set ${v.name}`) : undefined,
              enumerable: true,
              configurable: false,
            });
          }
          for (const m of methods) {
            Object.defineProperty(Ctor.prototype, m.name, {
              value: this.makeNativeCallback(m.cb, m.data, m.name),
              writable: true,
              enumerable: true,
              configurable: true,
            });
          }
          for (const f of funcs) {
            Object.defineProperty(Ctor, f.name, {
              value: this.makeNativeCallback(f.cb, f.data, f.name),
              writable: true,
              enumerable: true,
              configurable: true,
            });
          }

          if (superTypeId) {
            const SuperCtor = this.loadOrCreateClass(superTypeId);
            if (SuperCtor) {
              Object.setPrototypeOf(Ctor.prototype, SuperCtor.prototype);
            }
          }

          return Ctor;
        },

        bindNativeInstance(jsObj, typeId, ptr, callFinalize) {
          nativeInfoMap.set(jsObj, { ptr: Number(ptr), typeId: Number(typeId) });

          const jsRefId = this.nextNativeRefId++;
          this.nativeWeakMap.set(jsRefId, new WeakRef(jsObj));
          this.nativeFinalizerRegistry.register(jsObj, {
            kind: 1,
            a: Number(typeId),
            b: Number(ptr),
            c: jsRefId,
            jsRefId,
          }, jsObj);

          this.writeJSValue(jsObj, chPtr + 80);
          callCpp(CPP_OP_ON_NATIVE_BOUND, Number(typeId), Number(ptr), jsRefId, callFinalize ? 1 : 0);
        },

        detachNativeInstance(jsRefId) {
          const wr = this.nativeWeakMap.get(jsRefId);
          this.nativeWeakMap.delete(jsRefId);
          if (!wr) return;
          const jsObj = wr.deref();
          if (jsObj) {
            this.nativeFinalizerRegistry.unregister(jsObj);
            const info = nativeInfoMap.get(jsObj);
            if (info) info.ptr = 0;
          }
        },

        // Module resolution & ESM loader
        normalizePath(p) {
          const parts = String(p).replace(/\\/g, '/').split('/');
          const stack = [];
          for (const seg of parts) {
            if (!seg || seg === '.') continue;
            if (seg === '..') {
              if (stack.length > 0 && stack[stack.length - 1] !== '..') stack.pop();
              else stack.push('..');
            } else {
              stack.push(seg);
            }
          }
          return stack.join('/');
        },

        dirName(p) {
          const s = String(p).replace(/\\/g, '/');
          const idx = s.lastIndexOf('/');
          return idx < 0 ? '' : s.slice(0, idx);
        },

        resolveModuleSpecifier(specifier, referrer) {
          const refDir = referrer ? this.dirName(referrer) : '';
          if (!specifier.startsWith('./') && !specifier.startsWith('../') && !specifier.startsWith('/')) {
            if (this.builtinModules.has(specifier)) {
              return { kind: 'builtin', url: specifier };
            }
            const savedTop = readU32(chPtr + 20);
            const w = writeUtf8ToChannel(specifier);
            const loaded = callCpp(CPP_OP_HOST_LOAD_ADDON, w.ptr, w.len);
            if (w.heap) cppFree(w.ptr);
            writeU32(chPtr + 20, savedTop);
            if (loaded && this.builtinModules.has(specifier)) {
              return { kind: 'builtin', url: specifier };
            }
          }
          if (typeof this.resolveHook === 'function') {
            const resolved = this.resolveHook(specifier, refDir);
            if (typeof resolved === 'string') {
              return { kind: 'file', url: this.normalizePath(resolved) };
            }
          }
          if (specifier.startsWith('./') || specifier.startsWith('../')) {
            const joined = refDir ? `${refDir}/${specifier}` : specifier;
            return { kind: 'file', url: this.normalizePath(joined) };
          }
          return { kind: 'file', url: this.normalizePath(specifier) };
        },

        hostLoadFile(url) {
          const savedTop = readU32(chPtr + 20);
          const w = writeUtf8ToChannel(url);
          try {
            const ok = callCpp(CPP_OP_HOST_LOAD_FILE, w.ptr, w.len);
            if (!ok) return null;
            const content = this.readJSValue(chPtr + 80);
            const debugPath = this.readJSValue(chPtr + 104) || url;
            this.freeHeapStringInSlot(chPtr + 80);
            this.freeHeapStringInSlot(chPtr + 104);
            return { content, debugPath };
          } finally {
            if (w.heap) cppFree(w.ptr);
            writeU32(chPtr + 20, savedTop);
          }
        },

        makeSyntheticNamespace(exportsVal) {
          const ns = Object.create(null);
          Object.defineProperty(ns, Symbol.toStringTag, { value: 'Module' });
          const keys = [];
          if ((typeof exportsVal === 'object' && exportsVal !== null) || typeof exportsVal === 'function') {
            for (const k of Object.keys(exportsVal)) {
              if (k !== 'default') keys.push(k);
            }
          }
          for (const k of ['default', ...keys].sort()) {
            if (k === 'default') {
              Object.defineProperty(ns, 'default', { enumerable: true, configurable: false, get: () => exportsVal });
            } else {
              Object.defineProperty(ns, k, { enumerable: true, configurable: false, get: () => exportsVal[k] });
            }
          }
          return ns;
        },

        makeImportMeta(url, debugPath) {
          const envRef = this;
          return {
            url: debugPath || url,
            resolve(spec) {
              return envRef.resolveModuleSpecifier(String(spec), url).url;
            }
          };
        },

        importModuleSync(specifier, referrer) {
          const resolved = this.resolveModuleSpecifier(specifier, referrer);
          if (resolved.kind === 'builtin') {
            return this.makeSyntheticNamespace(this.builtinModules.get(resolved.url));
          }
          const url = resolved.url;
          if (!url.endsWith('.mjs') && !url.endsWith('.mbc')) {
            if (typeof this.requireHook !== 'function') {
              throw new Error(`[Puer002] can not find module ${url}${referrer ? ` imported by ${referrer}` : ''}`);
            }
            let cjsExports;
            try {
              cjsExports = this.requireHook(url);
            } catch (e) {
              if (e && e.message && e.message.indexOf(`load ${url} fail!`) !== -1) {
                throw new Error(`[Puer002] can not find module ${url}${referrer ? ` imported by ${referrer}` : ''}`);
              }
              throw e;
            }
            return this.makeSyntheticNamespace(cjsExports);
          }

          const cached = this.esmCache.get(url);
          if (cached) {
            if (cached.state === 'evaluated' || cached.state === 'evaluating') return cached.ns;
            if (cached.state === 'async_pending') {
              throw new Error(`[Puer004] top-level await of ${url} can not be settled synchronously`);
            }
          }

          const loaded = this.hostLoadFile(url);
          if (!loaded || typeof loaded.content !== 'string') {
            throw new Error(`[Puer002] can not find module ${url}${referrer ? ` imported by ${referrer}` : ''}`);
          }

          const parsed = transformEsm(loaded.content, url);
          for (const depSpec of parsed.imports) {
            this.importModuleSync(depSpec, url);
          }

          if (parsed.hasTopLevelAwait) {
            return this.evaluateTlaSyncIfPossible(url, loaded, parsed);
          }

          const fn = new Function('__esmNs', '__esmImport', '__esmExportStar', '__import_meta', parsed.fullCode);
          const ns = Object.create(null);
          Object.defineProperty(ns, Symbol.toStringTag, { value: 'Module' });
          const record = { state: 'evaluating', ns };
          this.esmCache.set(url, record);
          try {
            fn(
              ns,
              (dep) => this.importModuleSync(dep, url),
              (depNs) => {
                for (const k of Object.keys(depNs)) {
                  if (k !== 'default' && !(k in ns)) {
                    Object.defineProperty(ns, k, { enumerable: true, configurable: false, get: () => depNs[k] });
                  }
                }
              },
              this.makeImportMeta(url, loaded.debugPath)
            );
            record.state = 'evaluated';
            return ns;
          } catch (e) {
            this.esmCache.delete(url);
            throw e;
          }
        },

        evaluateTlaSyncIfPossible(url, loaded, parsed) {
          const AsyncFn = Object.getPrototypeOf(async function(){}).constructor;
          new AsyncFn('__esmNs', '__esmImport', '__esmExportStar', '__import_meta', parsed.fullCode);

          const ns = Object.create(null);
          Object.defineProperty(ns, Symbol.toStringTag, { value: 'Module' });
          const syncAwaitHelper = (val) => {
            if (val && (typeof val === 'object' || typeof val === 'function') && typeof val.then === 'function') {
              if (Object.prototype.hasOwnProperty.call(val, '__papiSyncResolved')) {
                return val.__papiSyncValue;
              }
              val.then(() => {}, () => {});
              throw new Error(`[Puer004] top-level await of ${url} can not be settled synchronously`);
            }
            return val;
          };
          const rewritten = parsed.fullCode.replace(/\bawait\s+([^\n;]+)/g, '__syncAwait($1)');
          const syncFn = new Function('__esmNs', '__esmImport', '__esmExportStar', '__import_meta', '__syncAwait', rewritten);
          const record = { state: 'evaluating', ns };
          this.esmCache.set(url, record);
          try {
            syncFn(
              ns,
              (dep) => this.importModuleSync(dep, url),
              (depNs) => {
                for (const k of Object.keys(depNs)) {
                  if (k !== 'default' && !(k in ns)) {
                    Object.defineProperty(ns, k, { enumerable: true, configurable: false, get: () => depNs[k] });
                  }
                }
              },
              this.makeImportMeta(url, loaded.debugPath),
              syncAwaitHelper
            );
            record.state = 'evaluated';
            return ns;
          } catch (e) {
            this.esmCache.delete(url);
            throw e;
          }
        },

        async importModuleAsync(specifier, referrer) {
          const resolved = this.resolveModuleSpecifier(specifier, referrer);
          if (resolved.kind === 'builtin') {
            return this.makeSyntheticNamespace(this.builtinModules.get(resolved.url));
          }
          const url = resolved.url;
          if (!url.endsWith('.mjs') && !url.endsWith('.mbc')) {
            return this.importModuleSync(specifier, referrer);
          }
          const cached = this.esmCache.get(url);
          if (cached) {
            if (cached.state === 'evaluated') return cached.ns;
            if (cached.promise) return await cached.promise;
          }
          const loaded = this.hostLoadFile(url);
          if (!loaded || typeof loaded.content !== 'string') {
            throw new Error(`[Puer002] can not find module ${url}${referrer ? ` imported by ${referrer}` : ''}`);
          }
          const parsed = transformEsm(loaded.content, url);
          const depMap = new Map();
          for (const depSpec of parsed.imports) {
            depMap.set(depSpec, await this.importModuleAsync(depSpec, url));
          }
          if (!parsed.hasTopLevelAwait) {
            return this.importModuleSync(specifier, referrer);
          }
          const AsyncFn = Object.getPrototypeOf(async function(){}).constructor;
          const fn = new AsyncFn('__esmNs', '__esmImport', '__esmExportStar', '__import_meta', parsed.fullCode);
          const ns = Object.create(null);
          Object.defineProperty(ns, Symbol.toStringTag, { value: 'Module' });
          const record = { state: 'async_pending', ns, promise: null };
          this.esmCache.set(url, record);
          const p = (async () => {
            try {
              await fn(
                ns,
                (dep) => depMap.get(dep) || this.importModuleSync(dep, url),
                (depNs) => {
                  for (const k of Object.keys(depNs)) {
                    if (k !== 'default' && !(k in ns)) {
                      Object.defineProperty(ns, k, { enumerable: true, configurable: false, get: () => depNs[k] });
                    }
                  }
                },
                this.makeImportMeta(url, loaded.debugPath)
              );
              record.state = 'evaluated';
              return ns;
            } catch (e) {
              this.esmCache.delete(url);
              throw e;
            }
          })();
          record.promise = p;
          return await p;
        },
      };

      // Executes any synchronous command (everything except CMD_CLOSE_OUTER_SCOPE and CMD_LOW_MEMORY_GC)
      function executeSyncCommand(cmd) {
        switch (cmd) {
          case CMD_OPEN_SCOPE: {
            writeI32(chPtr + 12, env.openScope());
            break;
          }
          case CMD_CLOSE_SCOPE: {
            env.closeScope(readPtr(chPtr + 24));
            writeI32(chPtr + 12, 1);
            break;
          }
          case CMD_TAKE_PENDING_EXCEPTION: {
            if (!env.hasPendingError) {
              writeI32(chPtr + 12, 0);
              break;
            }
            const errObj = env.clearAndTakeException();
            let msg = '';
            let stack = '';
            if (safeIsError(errObj)) {
              msg = `${errObj.name || 'Error'}: ${errObj.message}`;
              stack = errObj.stack ? String(errObj.stack) : msg;
            } else {
              msg = String(errObj);
              stack = errObj && errObj.stack ? `${msg}\n${errObj.stack}` : msg;
            }
            const wMsg = writeUtf8ToChannel(msg);
            const wStack = writeUtf8ToChannel(stack);
            writePtr(chPtr + 80, wMsg.ptr);
            writePtr(chPtr + 88, wMsg.len);
            writeI32(chPtr + 96, JS_TAG_STRING);
            writeI32(chPtr + 100, wMsg.heap ? JS_VALUE_FLAG_NEED_FREE : JS_VALUE_FLAG_NONE);
            writePtr(chPtr + 104, wStack.ptr);
            writePtr(chPtr + 112, wStack.len);
            writeI32(chPtr + 120, JS_TAG_STRING);
            writeI32(chPtr + 124, wStack.heap ? JS_VALUE_FLAG_NEED_FREE : JS_VALUE_FLAG_NONE);
            const exRefId = env.refs.add({ weak: false, value: errObj });
            writeI32(chPtr + 12, exRefId);
            break;
          }
          case CMD_CREATE_ARRAY: {
            writeI32(chPtr + 12, env.pushScoped([]));
            break;
          }
          case CMD_CREATE_OBJECT: {
            writeI32(chPtr + 12, env.pushScoped({}));
            break;
          }
          case CMD_CREATE_BINARY: {
            const ptr = readPtr(chPtr + 24);
            const byteLen = readPtr(chPtr + 32);
            const isExternal = readPtr(chPtr + 40) !== 0;
            const ab = new ArrayBuffer(byteLen);
            if (byteLen > 0 && ptr) {
              new origTypedArrays.Uint8Array(ab).set(u8().subarray(ptr, ptr + byteLen));
            }
            if (isExternal) {
              let sourceWeakAb = null;
              let sourceByteOffset = 0;
              for (let idx = pinnedRanges.length - 1; idx >= 0; --idx) {
                const r = pinnedRanges[idx];
                if (ptr >= r.basePtr && ptr + byteLen <= r.basePtr + r.len && r.weakAb.deref()) {
                  sourceWeakAb = r.weakAb;
                  sourceByteOffset = ptr - r.basePtr;
                  break;
                }
              }
              externalBuffers.set(ab, { ptr, len: byteLen, sourceWeakAb, sourceByteOffset });
            }
            writeI32(chPtr + 12, env.pushScoped(ab));
            break;
          }
          case CMD_CREATE_FUNCTION: {
            const cbPtr = readPtr(chPtr + 24);
            const dataPtr = readPtr(chPtr + 32);
            const finalizeRecPtr = readPtr(chPtr + 40);
            const fn = env.makeNativeCallback(cbPtr, dataPtr, '');
            if (finalizeRecPtr) {
              env.funcFinalizerRegistry.register(fn, { kind: 2, a: finalizeRecPtr });
            }
            writeI32(chPtr + 12, env.pushScoped(fn));
            break;
          }
          case CMD_CREATE_CLASS: {
            try {
              const ctor = env.loadOrCreateClass(readPtr(chPtr + 24));
              writeI32(chPtr + 12, ctor ? env.pushScoped(ctor) : 0);
            } catch (e) {
              env.setException(e);
              writeI32(chPtr + 12, 0);
            }
            break;
          }
          case CMD_GLOBAL: {
            writeI32(chPtr + 12, env.pushScoped(globalThis));
            break;
          }
          case CMD_GET_BINARY_INFO: {
            const val = env.readJSValue(chPtr + 80);
            let ab = null;
            let byteOffset = 0;
            let byteLength = 0;
            if (ArrayBuffer.isView(val)) {
              ab = val.buffer;
              byteOffset = val.byteOffset;
              byteLength = val.byteLength;
            } else if (isArrayBuffer(val)) {
              ab = val;
              byteLength = getBinaryByteLength(val);
            } else {
              writePtr(chPtr + 24, 0);
              writePtr(chPtr + 32, 0);
              writeI32(chPtr + 12, 0);
              break;
            }
            const extInfo = externalBuffers.get(ab);
            if (extInfo) {
              // Sync latest JS mutations into wasmMemory before C++ reads the buffer
              const srcAb = extInfo.sourceWeakAb ? extInfo.sourceWeakAb.deref() : undefined;
              if (srcAb) {
                u8().set(new origTypedArrays.Uint8Array(srcAb, extInfo.sourceByteOffset, extInfo.len), extInfo.ptr);
              }
              writePtr(chPtr + 24, extInfo.ptr + byteOffset);
              writePtr(chPtr + 32, byteLength);
              writeI32(chPtr + 12, 1);
              break;
            }
            if (byteLength === 0) {
              const p = cppMalloc(1);
              writePtr(chPtr + 24, p);
              writePtr(chPtr + 32, 0);
              writeI32(chPtr + 12, 2);
              break;
            }
            const backingLen = getBinaryByteLength(ab);
            const backingPtr = cppMalloc(backingLen);
            u8().set(new origTypedArrays.Uint8Array(ab), backingPtr);
            const weakAb = new WeakRef(ab);
            externalBuffers.set(ab, { ptr: backingPtr, len: backingLen, sourceWeakAb: weakAb, sourceByteOffset: 0 });
            pinnedRanges.push({ basePtr: backingPtr, len: backingLen, weakAb });
            env.abFinalizerRegistry.register(ab, backingPtr);
            writePtr(chPtr + 24, backingPtr + byteOffset);
            writePtr(chPtr + 32, byteLength);
            writeI32(chPtr + 12, 1);
            break;
          }
          case CMD_GET_ARRAY_LENGTH: {
            const arr = env.readJSValue(chPtr + 80);
            writeI32(chPtr + 12, Array.isArray(arr) ? (arr.length >>> 0) : 0);
            break;
          }
          case CMD_VALUE_TO_BOOL: {
            writeI32(chPtr + 12, Boolean(env.readJSValue(chPtr + 80)) ? 1 : 0);
            break;
          }
          case CMD_VALUE_TO_INT32: {
            try { writeI32(chPtr + 12, Number(env.readJSValue(chPtr + 80)) | 0); } catch (_e) { writeI32(chPtr + 12, 0); }
            break;
          }
          case CMD_VALUE_TO_UINT32: {
            try { writeI32(chPtr + 12, Number(env.readJSValue(chPtr + 80)) >>> 0); } catch (_e) { writeI32(chPtr + 12, 0); }
            break;
          }
          case CMD_VALUE_TO_DOUBLE: {
            let n = 0.0;
            try {
              n = Number(env.readJSValue(chPtr + 80));
              if (Number.isNaN(n)) n = 0.0;
            } catch (_e) { n = 0.0; }
            writeF64(chPtr + 72, n);
            break;
          }
          case CMD_VALUE_TO_INT64: {
            let bi = 0n;
            try {
              const v = env.readJSValue(chPtr + 80);
              if (typeof v === 'bigint') bi = BigInt.asIntN(64, v);
              else if (typeof v === 'number' && Number.isFinite(v)) bi = BigInt.asIntN(64, BigInt(Math.trunc(v)));
            } catch (_e) {}
            writeI64(chPtr + 24, bi);
            break;
          }
          case CMD_VALUE_TO_UINT64: {
            let bi = 0n;
            try {
              const v = env.readJSValue(chPtr + 80);
              if (typeof v === 'bigint') bi = BigInt.asUintN(64, v);
              else if (typeof v === 'number' && Number.isFinite(v)) bi = BigInt.asUintN(64, BigInt(Math.trunc(v)));
            } catch (_e) {}
            writeU64(chPtr + 24, bi);
            break;
          }
          case CMD_VALUE_TO_STRING: {
            try {
              const s = String(env.readJSValue(chPtr + 80));
              const w = writeUtf16ToChannel(s);
              writePtr(chPtr + 104, w.ptr);
              writePtr(chPtr + 112, w.len);
              writeI32(chPtr + 120, JS_TAG_STRING16);
              writeI32(chPtr + 124, w.heap ? JS_VALUE_FLAG_NEED_FREE : JS_VALUE_FLAG_NONE);
              writeI32(chPtr + 12, 1);
            } catch (_e) {
              writeI32(chPtr + 12, 0);
            }
            break;
          }
          case CMD_IS_INSTANCE_OF: {
            const tid = readPtr(chPtr + 24);
            const obj = env.readJSValue(chPtr + 80);
            let ok = 0;
            if (obj && (typeof obj === 'object' || typeof obj === 'function')) {
              const info = nativeInfoMap.get(obj);
              if (info !== undefined && info.typeId === tid) {
                ok = 1;
              } else {
                const ctor = env.loadOrCreateClass(tid);
                if (ctor && safeInstanceOf(obj, ctor)) {
                  ok = 1;
                }
              }
            }
            writeI32(chPtr + 12, ok);
            break;
          }
          case CMD_NATIVE_OBJECT_TO_VALUE: {
            const tid = readPtr(chPtr + 24);
            const ptr = readPtr(chPtr + 32);
            const callFinalize = readPtr(chPtr + 40) !== 0;
            try {
              if (!ptr) {
                env.writeJSValue(null, chPtr + 80);
                break;
              }
              if (!callFinalize) {
                const cachedRefId = callCpp(CPP_OP_FIND_CACHED_NATIVE, tid, ptr);
                if (cachedRefId) {
                  const wr = env.nativeWeakMap.get(cachedRefId);
                  const existing = wr ? wr.deref() : undefined;
                  if (existing) {
                    env.writeJSValue(existing, chPtr + 80);
                    break;
                  }
                }
              }
              const ctor = env.loadOrCreateClass(tid);
              if (ctor) {
                const obj = Object.create(ctor.prototype);
                env.bindNativeInstance(obj, tid, ptr, callFinalize);
                env.writeJSValue(obj, chPtr + 80);
              } else {
                const PtrCtor = env.getPtrClass();
                const rawObj = Object.create(PtrCtor.prototype);
                nativeInfoMap.set(rawObj, { ptr, typeId: tid });
                env.writeJSValue(rawObj, chPtr + 80);
              }
            } catch (e) {
              env.setException(e);
            }
            break;
          }
          case CMD_DETACH_NATIVE_OBJECT: {
            env.detachNativeInstance(readPtr(chPtr + 24));
            break;
          }
          case CMD_BOXING: {
            const inner = env.readJSValue(chPtr + 80);
            const box = [inner];
            boxedSet.add(box);
            writeI32(chPtr + 12, env.pushScoped(box));
            break;
          }
          case CMD_UNBOXING: {
            try {
              const box = env.readJSValue(chPtr + 80);
              const inner = box && (typeof box === 'object' || typeof box === 'function') ? box[0] : undefined;
              env.writeJSValue(inner, chPtr + 104);
            } catch (e) {
              env.setException(e);
            }
            break;
          }
          case CMD_UPDATE_BOXED: {
            try {
              const box = env.readJSValue(chPtr + 80);
              if (box && (typeof box === 'object' || typeof box === 'function')) {
                box[0] = env.readJSValue(chPtr + 104);
              }
            } catch (e) {
              env.setException(e);
            }
            break;
          }
          case CMD_IS_BOXED: {
            const box = env.readJSValue(chPtr + 80);
            writeI32(chPtr + 12, Array.isArray(box) || (box && typeof box === 'object' && boxedSet.has(box)) ? 1 : 0);
            break;
          }
          case CMD_THROW_ERROR: {
            const msg = readCString(readPtr(chPtr + 24), readPtr(chPtr + 32));
            env.setException(new Error(msg));
            break;
          }
          case CMD_CREATE_VALUE_REF: {
            const val = env.readJSValue(chPtr + 80);
            writeI32(chPtr + 12, env.refs.add({ weak: false, value: val }));
            break;
          }
          case CMD_RELEASE_VALUE_REF: {
            const refId = readPtr(chPtr + 24);
            const entry = env.refs.get(refId);
            if (entry && entry.weak && entry.token) {
              env.weakRefFinalizerRegistry.unregister(entry.token);
            }
            env.refs.remove(refId);
            break;
          }
          case CMD_GET_VALUE_FROM_REF: {
            const refId = readPtr(chPtr + 24);
            const entry = env.refs.get(refId);
            if (!entry) {
              writeI32(chPtr + 96, JS_TAG_UNINITIALIZED);
              break;
            }
            if (entry.weak) {
              const target = entry.ref.deref();
              if (target === undefined) {
                env.refs.remove(refId);
                writeI32(chPtr + 96, JS_TAG_UNINITIALIZED);
                break;
              }
              env.writeJSValue(target, chPtr + 80);
            } else {
              env.writeJSValue(entry.value, chPtr + 80);
            }
            break;
          }
          case CMD_SET_REF_WEAK: {
            const refId = readPtr(chPtr + 24);
            const cppValueRefPtr = readPtr(chPtr + 32);
            const entry = env.refs.get(refId);
            if (entry && !entry.weak) {
              const v = entry.value;
              if ((typeof v === 'object' && v !== null) || typeof v === 'function') {
                const token = {};
                entry.weak = true;
                entry.ref = new WeakRef(v);
                entry.token = token;
                entry.value = undefined;
                env.weakRefFinalizerRegistry.register(v, {
                  kind: 3,
                  a: cppValueRefPtr,
                  refId,
                }, token);
              }
            }
            break;
          }
          case CMD_SET_OWNER: {
            const val = env.readJSValue(chPtr + 80);
            const owner = env.readJSValue(chPtr + 104);
            let ok = 0;
            if (owner && (typeof owner === 'object' || typeof owner === 'function')) {
              try {
                Object.defineProperty(owner, SYM_OWNER, { value: val, writable: true, enumerable: false, configurable: true });
                ok = 1;
              } catch (_e) { ok = 0; }
            }
            writeI32(chPtr + 12, ok);
            break;
          }
          case CMD_GET_PROPERTY: {
            try {
              const obj = env.readJSValue(chPtr + 80);
              const key = readCString(readPtr(chPtr + 24), readPtr(chPtr + 32));
              env.writeJSValue(obj !== null && obj !== undefined ? obj[key] : undefined, chPtr + 104);
            } catch (e) {
              env.setException(e);
            }
            break;
          }
          case CMD_SET_PROPERTY: {
            try {
              const obj = env.readJSValue(chPtr + 80);
              if (obj === null || obj === undefined) {
                writeI32(chPtr + 12, 0);
                break;
              }
              const key = readCString(readPtr(chPtr + 24), readPtr(chPtr + 32));
              obj[key] = env.readJSValue(chPtr + 104);
              writeI32(chPtr + 12, 1);
            } catch (e) {
              env.setException(e);
              writeI32(chPtr + 12, 0);
            }
            break;
          }
          case CMD_GET_PROPERTY_UINT32: {
            try {
              const obj = env.readJSValue(chPtr + 80);
              const idx = readPtr(chPtr + 24) >>> 0;
              env.writeJSValue(obj !== null && obj !== undefined ? obj[idx] : undefined, chPtr + 104);
            } catch (e) {
              env.setException(e);
            }
            break;
          }
          case CMD_SET_PROPERTY_UINT32: {
            try {
              const obj = env.readJSValue(chPtr + 80);
              if (obj === null || obj === undefined) {
                writeI32(chPtr + 12, 0);
                break;
              }
              const idx = readPtr(chPtr + 24) >>> 0;
              obj[idx] = env.readJSValue(chPtr + 104);
              writeI32(chPtr + 12, 1);
            } catch (e) {
              env.setException(e);
              writeI32(chPtr + 12, 0);
            }
            break;
          }
          case CMD_GET_PRIVATE: {
            const obj = env.readJSValue(chPtr + 80);
            writePtr(chPtr + 24, 0);
            if (!obj || (typeof obj !== 'object' && typeof obj !== 'function')) {
              writeI32(chPtr + 12, 0);
              break;
            }
            if (privateDataMap.has(obj)) {
              writePtr(chPtr + 24, privateDataMap.get(obj) || 0);
            }
            writeI32(chPtr + 12, 1);
            break;
          }
          case CMD_SET_PRIVATE: {
            const obj = env.readJSValue(chPtr + 80);
            const ptr = readPtr(chPtr + 24);
            let ok = 0;
            if (obj && (typeof obj === 'object' || typeof obj === 'function')) {
              privateDataMap.set(obj, ptr);
              ok = 1;
            }
            writeI32(chPtr + 12, ok);
            break;
          }
          case CMD_CALL_FUNCTION: {
            try {
              const fn = env.readJSValue(chPtr + 80);
              if (typeof fn !== 'function') {
                throw new TypeError('call a non-function object!');
              }
              const recv = env.readJSValue(chPtr + 104);
              const argc = readPtr(chPtr + 24);
              const argvBase = readPtr(chPtr + 32);
              const args = new Array(argc);
              for (let i = 0; i < argc; ++i) {
                args[i] = env.readJSValue(argvBase + i * 24);
              }
              const res = fn.apply(recv, args);
              env.writeJSValue(res, chPtr + 128);
            } catch (e) {
              env.setException(e);
            }
            break;
          }
          case CMD_EVAL: {
            try {
              let code = readCString(readPtr(chPtr + 24), readPtr(chPtr + 32));
              if (code.charCodeAt(0) === 0xFEFF) code = code.slice(1);
              const path = readCString(readPtr(chPtr + 40), readPtr(chPtr + 48)) || '<eval>';
              const rewritten = rewriteDynamicImports(code, path);
              const indirectEval = globalThis.eval;
              const res = indirectEval(`${rewritten}\n//# sourceURL=${path}`);
              env.writeJSValue(res, chPtr + 80);
            } catch (e) {
              env.setException(e);
            }
            break;
          }
          case CMD_START_RUNTIME: {
            writeI32(chPtr + 12, 1);
            break;
          }
          case CMD_STOP_RUNTIME: {
            env.promiseRejectHandler = null;
            env.requireHook = null;
            env.resolveHook = null;
            writeI32(chPtr + 12, 1);
            break;
          }
          case CMD_REGISTER_BUILTIN_MODULE: {
            const name = readCString(readPtr(chPtr + 24), readPtr(chPtr + 32));
            env.builtinModules.set(name, env.readJSValue(chPtr + 80));
            writeI32(chPtr + 12, 1);
            break;
          }
          case CMD_GET_BUILTIN_MODULE: {
            const name = readCString(readPtr(chPtr + 24), readPtr(chPtr + 32));
            if (!env.builtinModules.has(name)) {
              writeI32(chPtr + 96, JS_TAG_UNINITIALIZED);
            } else {
              env.writeJSValue(env.builtinModules.get(name), chPtr + 80);
            }
            break;
          }
          case CMD_SET_MODULE_HOOKS: {
            const req = env.readJSValue(chPtr + 80);
            const res = env.readJSValue(chPtr + 104);
            env.requireHook = typeof req === 'function' ? req : null;
            env.resolveHook = typeof res === 'function' ? res : null;
            break;
          }
          case CMD_COMPILE_CJS: {
            try {
              const content = env.readJSValue(chPtr + 80);
              if (typeof content !== 'string') {
                throw new Error('PapiWasm CompileCjs expects source string');
              }
              let src = content;
              if (src.charCodeAt(0) === 0xFEFF) src = src.slice(1);
              if (src.startsWith('#!')) {
                const nl = src.indexOf('\n');
                src = nl >= 0 ? src.slice(nl) : '';
              }
              const dbg = readCString(readPtr(chPtr + 24), readPtr(chPtr + 32));
              const modPath = readCString(readPtr(chPtr + 40), readPtr(chPtr + 48)) || dbg;
              const rewritten = rewriteDynamicImports(src, modPath);
              const fn = new Function(
                'exports', 'require', 'module', '__filename', '__dirname',
                `${rewritten}\n//# sourceURL=${dbg || modPath}`
              );
              env.writeJSValue(fn, chPtr + 104);
            } catch (e) {
              env.setException(e);
            }
            break;
          }
          case CMD_IMPORT_MODULE: {
            try {
              const spec = readCString(readPtr(chPtr + 24), readPtr(chPtr + 32));
              const ref = readCString(readPtr(chPtr + 40), readPtr(chPtr + 48));
              const ns = env.importModuleSync(spec, ref);
              env.writeJSValue(ns, chPtr + 80);
            } catch (e) {
              env.setException(e);
            }
            break;
          }
          case CMD_SET_PROMISE_REJECT_HANDLER: {
            const h = env.readJSValue(chPtr + 80);
            env.promiseRejectHandler = typeof h === 'function' ? h : null;
            break;
          }
          case CMD_GET_STATS: {
            const text = [
              '------------------------',
              'Dump Statistics of PapiWasm (Browser Host JS Worker):',
              `env_id: ${envId}`,
              `registered_classes: ${env.typeIdToCtor.size}`,
              `cached_native_objects: ${env.nativeWeakMap.size}`,
              `esm_modules: ${env.esmCache.size}`,
              '------------------------',
              ''
            ].join('\n');
            const w = writeUtf8ToChannel(text);
            writePtr(chPtr + 80, w.ptr);
            writePtr(chPtr + 88, w.len);
            writeI32(chPtr + 96, JS_TAG_STRING);
            writeI32(chPtr + 100, w.heap ? JS_VALUE_FLAG_NEED_FREE : JS_VALUE_FLAG_NONE);
            break;
          }
          case CMD_GET_STACK_TRACE: {
            const w = writeUtf8ToChannel(new Error().stack || '');
            writePtr(chPtr + 80, w.ptr);
            writePtr(chPtr + 88, w.len);
            writeI32(chPtr + 96, JS_TAG_STRING);
            writeI32(chPtr + 100, w.heap ? JS_VALUE_FLAG_NEED_FREE : JS_VALUE_FLAG_NONE);
            break;
          }
          case CMD_RETHROW_REF: {
            const refId = readPtr(chPtr + 24);
            const entry = env.refs.get(refId);
            env.setException(entry ? entry.value : new Error('Uncaught exception'));
            break;
          }
          default:
            break;
        }
      }

      // Completes a command back to TURN_IDLE and re-arms non-blocking Atomics.waitAsync
      function finishToIdle() {
        writeI32(chPtr + 4, MSG_CMD_DONE);
        Atomics.store(i32(), turnIdx, TURN_IDLE);
        Atomics.notify(i32(), turnIdx, 1);
        armIdleWait();
      }

      function armIdleWait() {
        while (true) {
          const w = Atomics.waitAsync(i32(), turnIdx, TURN_IDLE);
          if (w.async) {
            w.value.then(onIdleWake);
            return;
          }
          if (Atomics.load(i32(), turnIdx) === TURN_WORKER) {
            onIdleWake();
            return;
          }
        }
      }

      // Runs all commands inside an active outer pesapi_scope session using fast spin+wait until CMD_CLOSE_OUTER_SCOPE
      function serveSessionLoop() {
        while (true) {
          const msgKind = readI32(chPtr + 4);
          const cmd = readI32(chPtr + 8);

          if (cmd === CMD_CLOSE_OUTER_SCOPE) {
            env.closeScope(readPtr(chPtr + 24));
            // Unwind the JS stack completely via rawSetTimeout(0) so V8 drains all microtasks, fires
            // unhandledrejection/rejectionhandled tasks, runs ClearKeptObjects(), and runs queued FinalizationRegistry tasks
            // while C++ stays in SendJsCommand servicing any MSG_CALL_CPP!
            rawSetTimeout(() => {
              env.flushFinalizersToCpp();
              finishToIdle();
            }, 0);
            return;
          }

          executeSyncCommand(cmd);
          writeI32(chPtr + 4, MSG_CMD_DONE);
          if (msgKind === MSG_SINGLE_CMD) {
            finishToIdle();
            return;
          }

          Atomics.store(i32(), turnIdx, TURN_CPP);
          Atomics.notify(i32(), turnIdx, 1);

          let spin = 0;
          while (Atomics.load(i32(), turnIdx) === TURN_CPP && ++spin < 2000) {}
          while (Atomics.load(i32(), turnIdx) === TURN_CPP) {
            Atomics.wait(i32(), turnIdx, TURN_CPP, 50);
          }
        }
      }

      function yieldMacrotask(ms = 0) {
        if (ms > 0 || typeof MessageChannel === 'undefined') {
          return new OrigPromise((r) => rawSetTimeout(r, ms));
        }
        return new OrigPromise((r) => {
          const ch = new MessageChannel();
          ch.port1.onmessage = () => {
            ch.port1.close();
            r();
          };
          ch.port2.postMessage(0);
        });
      }

      async function performLowMemoryGC() {
        // Yield a clean macrotask turn first so Blink's EndOfTaskRunner clears KeptObjects from any prior WeakRef.deref()
        await yieldMacrotask(0);
        if (typeof globalThis.gc === 'function') {
          globalThis.gc();
          await yieldMacrotask(4);
          env.flushFinalizersToCpp();
          finishToIdle();
          return;
        }
        env.gcProbeDone = false;
        // Promote probe across Young-Gen Scavenges into OldSpace and register in the unified FinalizationRegistry so
        // gcProbeDone ONLY fires inside the exact same CleanupFinalizationRegistry batch as all dead native wrappers!
        (() => {
          let probe = { x: 1 };
          for (let k = 0; k < 6; ++k) {
            const young = new Array(100000);
            for (let i = 0; i < 100000; ++i) young[i] = { i };
          }
          env.nativeFinalizerRegistry.register(probe, { kind: 0 });
          probe = null;
        })();
        for (let round = 0; round < 40 && !env.gcProbeDone; ++round) {
          (() => {
            const pressure = [];
            for (let j = 0; j < 32; ++j) {
              pressure.push(new ArrayBuffer(2 * 1024 * 1024), new origTypedArrays.Float64Array(65536));
            }
          })();
          await yieldMacrotask(2);
        }
        await yieldMacrotask(2);
        env.flushFinalizersToCpp();
        finishToIdle();
      }

      function onIdleWake() {
        if (Atomics.load(i32(), turnIdx) !== TURN_WORKER) {
          armIdleWait();
          return;
        }
        const msgKind = readI32(chPtr + 4);
        const cmd = readI32(chPtr + 8);
        if (cmd === CMD_LOW_MEMORY_GC) {
          rawSetTimeout(() => {
            performLowMemoryGC();
          }, 0);
          return;
        }
        if (msgKind === MSG_SINGLE_CMD) {
          executeSyncCommand(cmd);
          env.flushFinalizersToCpp();
          finishToIdle();
          return;
        }
        serveSessionLoop();
      }

      self.onmessage = (ev) => {
        const data = ev.data;
        if (!data || !data.wasmMemory) return;
        sharedMem = data.wasmMemory;
        envId = data.envId;
        chPtr = data.channelPtr;
        turnIdx = chPtr / 4;
        ensureViews();
        env.init(data.ctxPtr);

        // Signal C++ SpawnJsWorkerSync that the dedicated JS Worker is ready and parked on TURN_IDLE
        Atomics.store(i32(), turnIdx, TURN_IDLE);
        Atomics.notify(i32(), turnIdx, 1);
        armIdleWait();
      };
    }
  },

  papi_wasm_main_spawn_worker__deps: ['$PapiWasm'],
  papi_wasm_main_spawn_worker__sig: 'vipp',
  papi_wasm_main_spawn_worker: function(envId, ctxPtr, channelPtr) {
    PapiWasm.spawnWorker(envId, ctxPtr, channelPtr);
  },

  papi_wasm_main_terminate_worker__deps: ['$PapiWasm'],
  papi_wasm_main_terminate_worker__sig: 'vi',
  papi_wasm_main_terminate_worker: function(envId) {
    PapiWasm.terminateWorker(envId);
  }
});
