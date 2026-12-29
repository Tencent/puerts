/*
* Tencent is pleased to support the open source community by making Puerts available.
* Copyright (C) 2020 Tencent.  All rights reserved.
* Puerts is licensed under the BSD 3-Clause License, except for the third-party components listed in the file 'LICENSE' which may be subject to their corresponding license terms. 
* This file is subject to the terms and conditions defined in file 'LICENSE', which is part of this source code package.
*/
#if !UNITY_WEBGL
using NUnit.Framework;

namespace Puerts.UnitTest
{
    [UnityEngine.Scripting.Preserve]
    public class Timer
    {
        private double now = 0;

        [UnityEngine.Scripting.Preserve]
        public Timer(double time)
        {
            now = time;
        }
        [UnityEngine.Scripting.Preserve]
        public double Now()
        {
            return now;
        }

        [UnityEngine.Scripting.Preserve]
        public void Tick()
        {
            now += 100;
        }
    }
    
    [TestFixture]
    public class TimerTest
    {

        public static int SetTimeoutTestNum;
        [Test]
        public void SetTimeoutTest()
        {
            SetTimeoutTestNum = 0;
            var jsEnv = UnitTestEnv.GetEnv();

            var timer = jsEnv.Eval<Timer>(@"
                (function() {
                    let timer = new CS.Puerts.UnitTest.Timer(Date.now());
                    Date.now = ()=>timer.Now();
                    let obj = CS.Puerts.UnitTest.TimerTest;
                    let i = 0;
                    setTimeout(()=>{obj.SetTimeoutTestNum = ++i;},4000);
                    return timer;
                })()
            ");
            for (int i = 0; i < 100; i++)
            {
                if (i == 38)
                {
                    Assert.AreEqual(0, SetTimeoutTestNum);
                }

                if (i == 40)
                {
                    Assert.AreEqual(1, SetTimeoutTestNum);
                }
                
                timer.Tick();
                jsEnv.Tick();
            }

            Assert.AreEqual(1, SetTimeoutTestNum);
            
        }

        public static int SetIntervalTestNum;

        [Test]
        public void SetIntervalTest()
        {
            SetIntervalTestNum = 0;
            var jsEnv = UnitTestEnv.GetEnv();

            var timer = jsEnv.Eval<Timer>(@"
                (function() {
                    let timer = new CS.Puerts.UnitTest.Timer(Date.now());
                    Date.now = ()=>timer.Now();
                    let obj = CS.Puerts.UnitTest.TimerTest;
                    let i = 0;
                    setInterval(()=>{obj.SetIntervalTestNum = ++i;},1000);
                    return timer;
                })()
            ");
            for (int i = 0; i < 100; i++)
            {
                Assert.AreEqual(i / 10, SetIntervalTestNum);
                timer.Tick();
                jsEnv.Tick();
            }

            
        }

        public static int SetInterval2TestNum1;
        public static int SetIntervalTestNum2;

        [Test]
        public void SetIntervalTest2()
        {
            var jsEnv = UnitTestEnv.GetEnv();

            var timer = jsEnv.Eval<Timer>(@"
                (function() {
                    let timer = new CS.Puerts.UnitTest.Timer(Date.now());
                    Date.now = ()=>timer.Now();
                    let obj = CS.Puerts.UnitTest.TimerTest;
                    let i = 0;
                    let j = 0;
                    setInterval(()=>{obj.SetInterval2TestNum1 = ++i;},1000);
                    setInterval(()=>{obj.SetIntervalTestNum2 = ++j;},500);
                    return timer;
                })()
            ");
            for (int i = 0; i < 100; i++)
            {
                Assert.AreEqual(i / 10, SetInterval2TestNum1);
                Assert.AreEqual(i / 5, SetIntervalTestNum2);
                timer.Tick();
                jsEnv.Tick();
            }

            
        }

        public static int TimerTest2Num;

        [Test]
        public void TimerTest2()
        {
            var jsEnv = UnitTestEnv.GetEnv();

            var timer = jsEnv.Eval<Timer>(@"
                (function() {
                    let timer = new CS.Puerts.UnitTest.Timer(Date.now());
                    Date.now = ()=>timer.Now();
                    let obj = CS.Puerts.UnitTest.TimerTest;
                    let i = 0;
                    let id = setInterval(()=>{obj.TimerTest2Num = ++i;},500);
                    setTimeout(()=>{clearInterval(id);},2100);
                    return timer;
                })()
            ");
            for (int i = 0; i < 100; i++)
            {
                if (i <= 20)
                {
                    Assert.AreEqual(i / 5, TimerTest2Num);
                }
                else
                {
                    Assert.AreEqual(20 / 5, TimerTest2Num);
                }
                timer.Tick();
                jsEnv.Tick();
            }

            
        }

        public static int TimerTest3Num;

        [Test]
        public void TimerTest3()
        {
            var jsEnv = UnitTestEnv.GetEnv();

            var timer = jsEnv.Eval<Timer>(@"
                (function() {
                    let timer = new CS.Puerts.UnitTest.Timer(Date.now());
                    Date.now = ()=>timer.Now();
                    let obj = CS.Puerts.UnitTest.TimerTest;
                    let i = 0;
                    let id = setInterval(()=>{obj.TimerTest3Num = ++i;},500);
                    setTimeout(()=>{clearInterval(id);},2100);
                    setTimeout(()=>{clearInterval(id);},2500);
                    return timer;
                })()
            ");
            for (int i = 0; i < 100; i++)
            {
                if (i < 20)
                {
                    Assert.AreEqual(i / 5, TimerTest3Num);
                }
                else
                {
                    Assert.AreEqual(20 / 5, TimerTest3Num);
                }
                timer.Tick();
                jsEnv.Tick();
            }
            Assert.AreEqual(20 / 5, TimerTest3Num);
            
        }
        
        public static int TimerTest4Num;

        [Test]
        public void TimerTest4()
        {
            var jsEnv = UnitTestEnv.GetEnv();

            var timer = jsEnv.Eval<Timer>(@"
                (function() {
                    let timer = new CS.Puerts.UnitTest.Timer(Date.now());
                    Date.now = ()=>timer.Now();
                    let obj = CS.Puerts.UnitTest.TimerTest;
                    let i = 0;
                    let id = setInterval(()=>{obj.TimerTest4Num = ++i;},500);
                    setTimeout(()=>{clearInterval(id);},200);
                    return timer;
                })()
            ");
            for (int i = 0; i < 100; i++)
            {
                Assert.AreEqual(0, TimerTest4Num);
                timer.Tick();
                jsEnv.Tick();
            }
            
        }

        [Test]
        public void SetTimeoutStringDelayTest()
        {
            TimerDelayTest("setTimeout", "'100'", 1);
        }

        [Test]
        public void SetTimeoutValueOfDelayTest()
        {
            TimerDelayTest("setTimeout", "({ valueOf: () => '100' })", 1);
        }

        [Test]
        public void SetIntervalStringDelayTest()
        {
            TimerDelayTest("setInterval", "'100'", 2);
        }

        [Test]
        public void SetIntervalValueOfDelayTest()
        {
            TimerDelayTest("setInterval", "({ valueOf: () => '100' })", 2);
        }

        private void TimerDelayTest(string schedule, string delay, int finalCount)
        {
            var jsEnv = UnitTestEnv.GetEnv();
            var state = jsEnv.Eval<ScriptObject>($@"
                (function() {{
                    let originalNow = Date.now;
                    let timer = new CS.Puerts.UnitTest.Timer(originalNow());
                    let state = {{ timer, count: 0 }};
                    let id;
                    state.start = () => {{
                        Date.now = () => timer.Now();
                        id = {schedule}(() => {{ ++state.count; }}, {delay});
                    }};
                    state.cleanup = () => {{
                        Date.now = originalNow;
                        if (id !== undefined) clearTimeout(id);
                    }};
                    return state;
                }})()
            ");
            var timer = state.Get<Timer>("timer");
            var cleanup = state.Get<System.Action>("cleanup");
            try
            {
                state.Get<System.Action>("start")();
                jsEnv.Tick();
                Assert.AreEqual(0, state.Get<int>("count"));
                timer.Tick();
                jsEnv.Tick();
                Assert.AreEqual(1, state.Get<int>("count"));
                timer.Tick();
                jsEnv.Tick();
                Assert.AreEqual(finalCount, state.Get<int>("count"));
            }
            finally
            {
                cleanup();
            }
        }

        public static string TimeoutOrder;
        public static string IntervalOrder;

        [Test]
        public void TimerOrderTest()
        {
            TimeoutOrder = "";
            IntervalOrder = "";
            var jsEnv = UnitTestEnv.GetEnv();

            var timer = jsEnv.Eval<Timer>(@"
                (function() {
                    let timer = new CS.Puerts.UnitTest.Timer(Date.now());
                    Date.now = ()=>timer.Now();
                    let obj = CS.Puerts.UnitTest.TimerTest;
                    for (let i = 0; i < 5; i++) {
                        setTimeout(()=>{obj.TimeoutOrder += i;},1000);
                    }
                    setTimeout(()=>{
                        setTimeout(()=>{obj.IntervalOrder += 't';clearInterval(id);},1000);
                        setTimeout(()=>{obj.IntervalOrder += 'u';},1000);
                    },1000);
                    let id = setInterval(()=>{obj.IntervalOrder += 'i';},1000);
                    return timer;
                })()
            ");
            for (int i = 0; i < 30; i++)
            {
                timer.Tick();
                jsEnv.Tick();
            }

            Assert.AreEqual("01234", TimeoutOrder);
            Assert.AreEqual("itu", IntervalOrder);
        }
    }
}
#endif