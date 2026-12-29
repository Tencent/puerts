/*
* Tencent is pleased to support the open source community by making Puerts available.
* Copyright (C) 2020 Tencent.  All rights reserved.
* Puerts is licensed under the BSD 3-Clause License, except for the third-party components listed in the file 'LICENSE' which may be subject to their corresponding license terms.
* This file is subject to the terms and conditions defined in file 'LICENSE', which is part of this source code package.
*/
// outside Unity the console writes to System.Console
#if PUERTS_GENERAL
using NUnit.Framework;
using System;
using System.IO;

namespace Puerts.UnitTest
{
    [TestFixture]
    public class ConsoleTest
    {
        // a new env, because other tests leave unhandledRejection listeners in the shared one
        private static ScriptEnv CreateEnv()
        {
            var loader = new TxtLoader();
            if (Environment.GetEnvironmentVariable("SwitchToQJS") == "1")
                return new ScriptEnv(new BackendQuickJS(loader));
            if (Environment.GetEnvironmentVariable("SwitchToNJS") == "1")
                return new ScriptEnv(new BackendNodeJS(loader));
            return new ScriptEnv(new BackendV8(loader));
        }

        private static string RunAndGetError(string code)
        {
            var jsEnv = CreateEnv();
            var originError = Console.Error;
            var writer = new StringWriter();
            Console.SetError(writer);
            try
            {
                jsEnv.Eval(code);
                jsEnv.Tick();
            }
            finally
            {
                Console.SetError(originError);
                jsEnv.Dispose();
            }
            return writer.ToString();
        }

        [Test]
        public void ConsoleWarnTest()
        {
            StringAssert.Contains("warn message 1", RunAndGetError("console.warn('warn message', 1);"));
        }

        [Test]
        public void UnhandledRejectionWarningTest()
        {
            StringAssert.Contains("unhandledRejection lost promise", RunAndGetError("Promise.reject('lost promise'); undefined;"));
        }
    }
}
#endif
