using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using NUnit.Framework;

namespace Puerts.UnitTest
{
    // 复现《PuerTS IL2CPP 桥接层残余 value_ref 竞态与弱 GCHandle 泄漏说明》中的两处主缺陷（对应文档第 4 节的三组实验）：
    //
    // 缺陷 A：C# wrapper 被托管 GC 终结（pendingKillRefs 已入队）但还没 Tick 时，同一个 JS 对象/函数再次传给 C#，
    //   FindOrCreateHandleStoreOfValue 会 duplicate_value_ref（ref 1 -> 2）并用新弱句柄覆盖旧的，
    //   而 CleanupPendingKillScriptObjects 对这个 value_ref 最终只 release 一次，ref 永久停在 1，
    //   V8 Global 不会 Reset，JS 对象永远回收不掉。这里用 JS WeakRef 观察 JS 对象是否被回收。
    //   为了排除 il2cpp 保守栈扫描钉住 wrapper 带来的干扰，只统计"首代 wrapper 确实在重绑前被回收、
    //   第二代 wrapper 最终也被回收"的对象，这些对象对应的 JS 对象必须全部被 V8 回收。
    //
    // 缺陷 B：FunctionToDelegate 在 target 仍存活时也会重新 GetTargetHandle(HANDLE_WEAK) 并覆盖 *handle_store，
    //   被覆盖的旧弱句柄永远不会 Free。这里直接读取 value_ref 内部字段里的弱句柄（白盒），只在 IL2CPP 优化模式下运行。
    [TestFixture]
    public class ValueRefRebindTest
    {
#if !UNITY_WEBGL || UNITY_EDITOR
        const int ObjectCount = 64;
        const int MaxRounds = 10;

        enum Kind
        {
            Object,   // JS 对象 -> ScriptObject（JSObject/object 路径）
            Function, // JS 函数 -> Action（FunctionToDelegate 路径）
        }

        class CaseResult
        {
            public int Total;
            public int Raced;    // 首代 wrapper 在重绑前已被回收（进入了 "GC 后、Tick 前" 窗口）
            public int Eligible; // Raced 且第二代 wrapper 最终也被回收
            public int Stuck;    // Eligible 中 JS 对象仍未被回收的数量
            public string JsAlive;
        }

        static object ConvertToCS(ScriptEnv env, Kind kind, int index)
        {
            string expr = "globalThis.__vrRebind.objs[" + index + "]";
            if (kind == Kind.Object)
            {
                return env.Eval<ScriptObject>(expr);
            }
            return env.Eval<Action>(expr);
        }

        // il2cpp 下 JS 函数转出的委托，其 Target 就是挂着 value_ref 的 ScriptObject，跟踪它才准确
        static object TrackedWrapperOf(object converted)
        {
            var d = converted as Delegate;
            if (d != null && d.Target != null)
            {
                return d.Target;
            }
            return converted;
        }

        // 单独成方法并禁止内联，避免 wrapper 引用残留在测试方法的栈帧里
        [MethodImpl(MethodImplOptions.NoInlining)]
        static void ConvertAll(ScriptEnv env, Kind kind, List<object> holds, WeakReference[] tracked)
        {
            for (int i = 0; i < ObjectCount; i++)
            {
                object converted = ConvertToCS(env, kind, i);
                tracked[i] = new WeakReference(TrackedWrapperOf(converted));
                holds.Add(converted);
            }
        }

        static void FullCollect()
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }

        static int CountStuck(bool[] raced, WeakReference[] gen2, string jsAlive, out int eligible)
        {
            int stuck = 0;
            eligible = 0;
            for (int i = 0; i < ObjectCount; i++)
            {
                if (!raced[i] || gen2[i].IsAlive) continue;
                eligible++;
                if (jsAlive[i] == '1') stuck++;
            }
            return stuck;
        }

        // tickBeforeRebind：true 为基线对照（实验 ③），重绑前先 Tick 把首代 value_ref 正常释放
        // holdSecondAcrossTick：true 对应文档时序图，第二代 wrapper 存活期间先 Tick 一次（清扫器跳过 release 并清空队列）；
        //                       false 对应文档表格实验 ②，第二代 wrapper 也在 Tick 前被回收（两次终结在 set 中去重为一条）
        static CaseResult RunRebindCase(Kind kind, bool tickBeforeRebind, bool holdSecondAcrossTick)
        {
            var env = UnitTestEnv.GetEnv();
            if (!env.Eval<bool>("typeof WeakRef === 'function'"))
            {
                return null;
            }

            // 先把之前用例遗留的待清理对象清掉
            FullCollect();
            env.Tick();

            env.Eval(@"
(function () {
    const isFn = " + (kind == Kind.Function ? "true" : "false") + @";
    const objs = [];
    const weaks = [];
    for (let i = 0; i < " + ObjectCount + @"; i++) {
        const o = isFn ? function () { return i; } : { idx: i };
        objs.push(o);
        weaks.push(new WeakRef(o));
    }
    globalThis.__vrRebind = { objs: objs, weaks: weaks };
})();
            ");

            var holds = new List<object>();
            var gen1 = new WeakReference[ObjectCount];
            var gen2 = new WeakReference[ObjectCount];
            var raced = new bool[ObjectCount];
            string jsAlive = null;
            int stuck = 0;
            int eligible = 0;

            try
            {
                // ① 首次跨桥：create_value_ref，ref=1，*store=H1
                ConvertAll(env, kind, holds, gen1);
                holds.Clear();

                // ② 首代 wrapper 被托管 GC 回收，终结器把 value_ref 放进 pendingKillRefs，此时不 Tick
                FullCollect();
                int racedCount = 0;
                for (int i = 0; i < ObjectCount; i++)
                {
                    raced[i] = !gen1[i].IsAlive;
                    if (raced[i]) racedCount++;
                }

                if (tickBeforeRebind)
                {
                    env.Tick();
                }

                // ③ 同一批 JS 对象再次传给 C#：缺陷下 duplicate_value_ref 使 ref 1 -> 2，*store 被 H2 覆盖
                ConvertAll(env, kind, holds, gen2);

                if (holdSecondAcrossTick)
                {
                    // ④ 第二代 wrapper 存活时 Tick：GetTarget(H2) 非空 -> 跳过 release，但 pendingKillRefs 被 clear
                    env.Tick();
                }

                // ⑤ 释放第二代 wrapper 和 JS 侧强引用，完整走一遍 C# GC + 终结 + Tick + V8 GC
                holds.Clear();
                env.Eval("globalThis.__vrRebind.objs = null;");

                for (int round = 0; round < MaxRounds; round++)
                {
                    FullCollect();
                    env.Tick();
                    env.Backend.LowMemoryNotification();
                    env.Tick();
                    jsAlive = env.Eval<string>("globalThis.__vrRebind.weaks.map(w => w.deref() === undefined ? '0' : '1').join('')");
                    stuck = CountStuck(raced, gen2, jsAlive, out eligible);
                    if (eligible == racedCount && stuck == 0) break;
                }

                return new CaseResult
                {
                    Total = ObjectCount,
                    Raced = racedCount,
                    Eligible = eligible,
                    Stuck = stuck,
                    JsAlive = jsAlive,
                };
            }
            finally
            {
                holds.Clear();
                env.Eval("delete globalThis.__vrRebind;");
            }
        }

        static void AssertNoStuckValueRef(string caseName, CaseResult r)
        {
            if (r == null)
            {
                Console.WriteLine(caseName + ": skipped, WeakRef is not supported by current backend");
                return;
            }
            Console.WriteLine(caseName + ": total=" + r.Total + ", raced=" + r.Raced + ", eligible=" + r.Eligible + ", stuck=" + r.Stuck + ", jsAlive=" + r.JsAlive);
            if (r.Eligible == 0)
            {
                throw new Exception(caseName + ": precondition not met, no wrapper was collected before rebind and after release (raced " + r.Raced + "/" + r.Total + ")");
            }
            if (r.Stuck != 0)
            {
                throw new Exception(caseName + ": " + r.Stuck + "/" + r.Eligible + " js objects can not be collected after their C# wrappers released, value_ref ref_count leaked (rebind after GC but before Tick)");
            }
        }

        // 实验 ②（文档时序图）：JS 对象 -> ScriptObject
        [Test]
        public void RebindBeforeTick_ScriptObject()
        {
            AssertNoStuckValueRef("RebindBeforeTick_ScriptObject", RunRebindCase(Kind.Object, false, true));
        }

        // 实验 ②（文档时序图）：JS 函数 -> Action
        [Test]
        public void RebindBeforeTick_Delegate()
        {
            AssertNoStuckValueRef("RebindBeforeTick_Delegate", RunRebindCase(Kind.Function, false, true));
        }

        // 实验 ③ 基线对照：重绑前先 Tick，修复前后都应完全回收，用于确认实验 ② 的增量来自 "GC 后、Tick 前" 窗口
        [Test]
        public void TickBeforeRebind_ScriptObject_Control()
        {
            AssertNoStuckValueRef("TickBeforeRebind_ScriptObject_Control", RunRebindCase(Kind.Object, true, true));
        }

        [Test]
        public void TickBeforeRebind_Delegate_Control()
        {
            AssertNoStuckValueRef("TickBeforeRebind_Delegate_Control", RunRebindCase(Kind.Function, true, true));
        }

        // 实验 ②（文档表格）：第二代 wrapper 也在 Tick 前回收，两代 wrapper 的终结都入队。
        // 修复前 IL2CPP 优化模式的 pendingKillRefs(unordered_set) 去重成一条只 release 一次，ref 卡在 1；
        // 反射(PInvoke)模式两代共享一份引用却 release 两次，第二次访问已释放的 value_ref。
        [Test]
        public void RebindBeforeTick_ReleaseBeforeTick_ScriptObject()
        {
            AssertNoStuckValueRef("RebindBeforeTick_ReleaseBeforeTick_ScriptObject", RunRebindCase(Kind.Object, false, false));
        }

        [Test]
        public void RebindBeforeTick_ReleaseBeforeTick_Delegate()
        {
            AssertNoStuckValueRef("RebindBeforeTick_ReleaseBeforeTick_Delegate", RunRebindCase(Kind.Function, false, false));
        }

#if !(UNITY_2020_1_OR_NEWER && ENABLE_IL2CPP && !PUERTS_DISABLE_IL2CPP_OPTIMIZATION)
        // 反射(PInvoke)模式：显式 Dispose 的 ScriptObject 必须解绑，再次传入同一 JS 对象时应得到新的可用 wrapper，
        // 修复前弱句柄仍指向已 Dispose 的对象，会被原样复用（objRef 已清零）
        [Test]
        public void DisposedScriptObject_NotReused()
        {
            var env = UnitTestEnv.GetEnv();
            try
            {
                var first = env.Eval<ScriptObject>("globalThis.__vrDispose = { a: 1 }; globalThis.__vrDispose");
                first.Dispose();
                var second = env.Eval<ScriptObject>("globalThis.__vrDispose");
                Assert.False(ReferenceEquals(first, second));
                Assert.AreEqual(1, second.Get<int>("a"));
            }
            finally
            {
                env.Eval("delete globalThis.__vrDispose;");
                FullCollect();
                env.Tick();
            }
        }
#endif

#if UNITY_2020_1_OR_NEWER && ENABLE_IL2CPP && !PUERTS_DISABLE_IL2CPP_OPTIMIZATION

        // ---------------- 缺陷 B：FunctionToDelegate 对存活 target 重复分配 HANDLE_WEAK ----------------
        const int RepeatCount = 200;

        static readonly FieldInfo s_apisField = typeof(ScriptObject).GetField("apis", BindingFlags.Instance | BindingFlags.NonPublic);
        static readonly FieldInfo s_valueRefField = typeof(ScriptObject).GetField("valueRef", BindingFlags.Instance | BindingFlags.NonPublic);

        // 读取 ScriptObject 对应 value_ref 内部字段里保存的 il2cpp 弱句柄（即 *handle_store）
        static long ReadWeakHandle(object scriptObject)
        {
            if (!(scriptObject is ScriptObject))
            {
                throw new Exception("expect a ScriptObject but got " + (scriptObject == null ? "null" : scriptObject.GetType().ToString()));
            }
            IntPtr apis = (IntPtr)s_apisField.GetValue(scriptObject);
            IntPtr valueRef = (IntPtr)s_valueRefField.GetValue(scriptObject);
            uint fieldCount;
            IntPtr store = PuertsNative.pesapi_get_ref_internal_fields(apis, valueRef, out fieldCount);
            if (store == IntPtr.Zero || fieldCount == 0)
            {
                throw new Exception("invalid internal fields of value_ref, count=" + fieldCount);
            }
#if UNITY_6000_0_OR_NEWER
            return Marshal.ReadIntPtr(store).ToInt64();
#else
            // Unity 6000 之前 Il2CppGCHandle 是 int32_t，只写了字段的低 4 字节
            return (uint)Marshal.ReadInt32(store);
#endif
        }

        static void ConvertRepeatedly(ScriptEnv env, string expr, bool asDelegate, List<object> holds, List<long> handles, out object target, out bool sameTarget)
        {
            target = null;
            sameTarget = true;
            for (int i = 0; i < RepeatCount; i++)
            {
                object converted = asDelegate ? (object)env.Eval<Action>(expr) : env.Eval<ScriptObject>(expr);
                holds.Add(converted); // 全程持有，保证 target 一直存活
                object t = asDelegate ? ((Delegate)converted).Target : converted;
                if (target == null)
                {
                    target = t;
                }
                else if (!ReferenceEquals(target, t))
                {
                    sameTarget = false;
                }
                handles.Add(ReadWeakHandle(t));
            }
        }

        // 被覆盖后仍未 Free 的旧弱句柄数量
        static int CountLeakedHandles(List<long> handles, object target)
        {
            long current = handles[handles.Count - 1];
            var distinct = new HashSet<long>(handles);
            int leaked = 0;
            foreach (var h in distinct)
            {
                if (h == current) continue;
#if UNITY_6000_0_OR_NEWER
                // 6000 起 GCHandle 是指针编码，对可能已 Free 的句柄取 Target 不安全，只按"是否换过句柄"计数
                leaked++;
#else
                // 6000 之前对已 Free 的槽位 GetTarget 安全返回 null；仍指向 target 说明这个弱句柄没被 Free
                if (ReferenceEquals(GCHandle.FromIntPtr(new IntPtr(h)).Target, target)) leaked++;
#endif
            }
            return leaked;
        }

        // 实验 ①：保留首个委托，同一 JS 函数反复转成 C# 委托
        [Test]
        public void RepeatedFunctionToDelegate_WeakHandle()
        {
            var env = UnitTestEnv.GetEnv();
            env.Eval("globalThis.__vrWeakFn = function () {}; globalThis.__vrWeakObj = {};");
            var holds = new List<object>();
            try
            {
                // 对照：JS 对象 -> ScriptObject 路径只在新建 wrapper 时分配弱句柄，同时验证白盒读取方式可靠
                var objHandles = new List<long>();
                object objTarget;
                bool objSameTarget;
                ConvertRepeatedly(env, "globalThis.__vrWeakObj", false, holds, objHandles, out objTarget, out objSameTarget);
                Assert.True(objSameTarget);
                Assert.AreEqual(1, new HashSet<long>(objHandles).Count);

                // 缺陷 B：target 存活时 FunctionToDelegate 仍每次新分配 HANDLE_WEAK 并覆盖 *handle_store
                var fnHandles = new List<long>();
                object fnTarget;
                bool fnSameTarget;
                ConvertRepeatedly(env, "globalThis.__vrWeakFn", true, holds, fnHandles, out fnTarget, out fnSameTarget);
                Assert.True(fnSameTarget); // 前提：target 一直存活且被复用

                int distinct = new HashSet<long>(fnHandles).Count;
                int leaked = CountLeakedHandles(fnHandles, fnTarget);
                Console.WriteLine("RepeatedFunctionToDelegate_WeakHandle: repeat=" + RepeatCount + ", distinct weak handles=" + distinct + ", leaked=" + leaked);
                if (leaked != 0)
                {
                    throw new Exception("FunctionToDelegate allocated " + distinct + " weak GCHandles for one live target in " + RepeatCount + " conversions, " + leaked + " of them were overwritten without Free");
                }
            }
            finally
            {
                holds.Clear();
                env.Eval("delete globalThis.__vrWeakFn; delete globalThis.__vrWeakObj;");
                FullCollect();
                env.Tick();
            }
        }
#endif
#endif
    }
}
