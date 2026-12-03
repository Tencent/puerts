/*
* Tencent is pleased to support the open source community by making Puerts available.
* Copyright (C) 2020 Tencent.  All rights reserved.
* Puerts is licensed under the BSD 3-Clause License, except for the third-party components listed in the file 'LICENSE' which may be subject to their corresponding license terms. 
* This file is subject to the terms and conditions defined in file 'LICENSE', which is part of this source code package.
*/

#if !UNITY_WEBGL || UNITY_EDITOR

using System;


namespace Puerts
{
    public class BackendV8 : BackendJs
    {
        IntPtr isolate;

        public BackendV8(ILoader loader) : base(loader) { }

        public BackendV8() : this(new DefaultLoader())
        {
        }

        /// <summary>
        /// 设置额外的 V8 启动参数，空格分隔，例如 "--jitless --no-expose-wasm"。
        /// V8 进程内只初始化一次，因此必须在创建第一个 BackendV8 的 ScriptEnv 之前调用；
        /// 之后调用返回 false 且不生效。后设置的同名 flag 会覆盖插件内置的默认值。
        /// </summary>
        public static bool SetFlags(string flags)
        {
            return PapiV8Native.SetV8Flags(flags) != 0;
        }

        public override int GetApiVersion()
        {
            return PapiV8Native.GetV8PapiVersion();
        }

        public override IntPtr CreateEnvRef()
        {
            var envRef = PapiV8Native.CreateV8PapiEnvRef();
            isolate = PapiV8Native.GetV8Isolate(envRef);
            return envRef;
        }

        public override IntPtr GetApi()
        {
            return PapiV8Native.GetV8FFIApi();
        }

        public override void OnTick()
        {
            PapiV8Native.LogicTick(isolate);
        }

        public override void DestroyEnvRef(IntPtr envRef)
        {
            PapiV8Native.DestroyV8PapiEnvRef(envRef);
        }

        public virtual bool IdleNotificationDeadline(double DeadlineInSeconds)
        {
            return PapiV8Native.IdleNotificationDeadline(isolate, DeadlineInSeconds);
        }

        public override void LowMemoryNotification()
        {
            PapiV8Native.LowMemoryNotification(isolate);
        }

        public virtual void RequestMinorGarbageCollectionForTesting()
        {
            PapiV8Native.RequestMinorGarbageCollectionForTesting(isolate);
        }

        public virtual void RequestFullGarbageCollectionForTesting()
        {
            PapiV8Native.RequestFullGarbageCollectionForTesting(isolate);
        }

        public virtual void TerminateExecution()
        {
            PapiV8Native.TerminateExecution(isolate);
        }

        public override void OpenRemoteDebugger(int debugPort)
        {
            PapiV8Native.CreateInspector(isolate, debugPort);
        }

        public override bool DebuggerTick()
        {
            return PapiV8Native.InspectorTick(isolate);
        }

        public override void CloseRemoteDebugger()
        {
            PapiV8Native.DestroyInspector(isolate);
        }
    }
}

#endif
