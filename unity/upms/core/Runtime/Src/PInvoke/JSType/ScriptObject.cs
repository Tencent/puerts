/*
* Tencent is pleased to support the open source community by making Puerts available.
* Copyright (C) 2020 Tencent.  All rights reserved.
* Puerts is licensed under the BSD 3-Clause License, except for the third-party components listed in the file 'LICENSE' which may be subject to their corresponding license terms. 
* This file is subject to the terms and conditions defined in file 'LICENSE', which is part of this source code package.
*/

#if PUERTS_DISABLE_IL2CPP_OPTIMIZATION || !ENABLE_IL2CPP

using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;

namespace Puerts
{
    public class ScriptObject : IDisposable
    {
        public IntPtr apis;
        public IntPtr objRef;
        internal Dictionary<Type, Delegate> delegateCache = new Dictionary<Type, Delegate>();
        private ScriptEnv scripEnv;

        internal ScriptObject(ScriptEnv env, IntPtr apis, IntPtr valueRef)
        {
            this.scripEnv = env;
            this.apis = apis;
            this.objRef = valueRef;
            env.addAllocedScriptObject(this);
        }

        public T Get<T>(string key) 
        {
            this.scripEnv.CheckLiveness();
            var envRef = PuertsNative.pesapi_get_ref_associated_env(apis, objRef);
            if (!PuertsNative.pesapi_env_ref_is_valid(apis, envRef))
            {
                throw new InvalidOperationException("associated script env has disposed!");
            }
            var scope = PuertsNative.pesapi_open_scope(apis, envRef);
            var env = PuertsNative.pesapi_get_env_from_ref(apis, envRef);
            var obj = PuertsNative.pesapi_get_value_from_ref(apis, env, objRef);
            var value = PuertsNative.pesapi_get_property(apis, env, obj, key);
            try
            {
                return ExpressionsWrap.GetNativeTranlator<T>()(apis, env, value);
            }
            finally
            {
                PuertsNative.pesapi_close_scope(apis, scope);
            }
        }

        public void Dispose()
        {
            Dispose(true);
        }

        private bool disposed = false;

        // objRef 的引用计数语义：每个 ScriptObject 各持有一份（重绑时 duplicate），各自终结/Dispose 时释放一份；
        // internal field 只记录当前绑定的那个 ScriptObject 的弱句柄。
        // owner 为正在释放自己那份引用的 ScriptObject（终结后入队的为 null），
        // 当前绑定的 wrapper 已死或就是 owner 时才解绑：Free 弱句柄、清零并清掉 js 对象上的 private。
        internal static void ReleaseObjRef(IntPtr apis, IntPtr env, IntPtr objRef, ScriptObject owner)
        {
            uint internal_field_count = 0;
            IntPtr weakHandlePtr = PuertsNative.pesapi_get_ref_internal_fields(apis, objRef, out internal_field_count);
            if (internal_field_count != 1)
            {
                throw new InvalidProgramException($"invalud internal fields count {internal_field_count}!");
            }

            IntPtr weakHandle = Marshal.PtrToStructure<IntPtr>(weakHandlePtr);

            // weakHandle 为 0 说明已被解绑（同批其他条目或更早的 Dispose），只释放这一份引用
            if (weakHandle != IntPtr.Zero)
            {
                var handle = GCHandle.FromIntPtr(weakHandle);
                var target = handle.Target;
                if (target == null || ReferenceEquals(target, owner))
                {
                    handle.Free();
                    Marshal.StructureToPtr(IntPtr.Zero, weakHandlePtr, false);
                    var obj = PuertsNative.pesapi_get_value_from_ref(apis, env, objRef);
                    PuertsNative.pesapi_set_private(apis, env, obj, IntPtr.Zero);
                }
            }
            //UnityEngine.Debug.Log($"cleanupPendingKillScriptObjects {objRef}");
            // 放最后：同一 objRef 的其余条目还要读它的 internal field
            PuertsNative.pesapi_release_value_ref(apis, objRef);
        }

        private void CoreDispose(bool isForced, bool isDisposing)
        {
            if (disposed) return;
#if THREAD_SAFE
            lock(scripEnv) 
            {
#endif
            disposed = true;
            var envRef = PuertsNative.pesapi_get_ref_associated_env(apis, objRef);
            if (!PuertsNative.pesapi_env_ref_is_valid(apis, envRef))
            {
                PuertsNative.pesapi_release_value_ref(apis, objRef);
            }
            else
            {
                if (isForced || isDisposing)
                {
                    var scope = PuertsNative.pesapi_open_scope(apis, envRef);
                    try
                    {
                        var env = PuertsNative.pesapi_get_env_from_ref(apis, envRef);
                        ReleaseObjRef(apis, env, objRef, this);
                    }
                    finally
                    {
                        PuertsNative.pesapi_close_scope(apis, scope);
                    }
                }
                else
                {
                    scripEnv.addPendingKillScriptObjects(objRef);
                }
            }
            objRef = IntPtr.Zero;
            scripEnv = null;
#if THREAD_SAFE
            }
#endif
        }

        internal void ForceDispose()
        {
            CoreDispose(true, false);
        }

        protected virtual void Dispose(bool disposing)
        {
            CoreDispose(false, disposing);
        }

        ~ScriptObject() 
        {
            Dispose(false);
        }


        public T cacheDelegate<T>(T del) where T : Delegate
        {
            delegateCache.Add(typeof(T), del);
            return del;
        }

        public bool tryGetCachedDelegate<T>(out T del) where T : Delegate
        {
            Delegate ret;
            if (delegateCache.TryGetValue(typeof(T), out ret))
            {
                del = ret as T;
                return true;
            }
            del = null;
            return false;
        }
    }

}

#endif
