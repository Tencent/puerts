# Changelog
All notable changes to this package will be documented in this file.

The format is based on [Keep a Changelog](http://keepachangelog.com/en/1.0.0/)
and this project adheres to [Semantic Versioning](http://semver.org/spec/v2.0.0.html).

[跳转中文](./changelog-hans.md)

## [3.0.5] - 2026-12-03
1. Added `BackendV8.SetFlags(string flags)` to configure additional V8 startup flags from C# without rebuilding the native plugin; it must be called before the first V8 ScriptEnv is created, and later flags of the same name override the plugin's built-in defaults
2. Fixed an il2cpp `value_ref` refcount leak when a JS object was passed back to C# after GC but before Tick, which left the JS object permanently alive; also fixed weak GCHandles leaking when a JS function was repeatedly converted to a delegate. PInvoke was synchronized with the same refcount semantics (fixing double release, weak GCHandles never being freed, and disposed wrappers still being reused)

## [3.0.4] - 2026-11-20
1. Bundled Python 3.14 for Unity; the Python backend now ships its own Python runtime (PythonHome~) for both the editor and desktop/player builds, without requiring a system Python installation
2. Fixed an O(n^2) performance issue when `createFunction` performs batch callback collection under LowMemoryNotification
3. Fixed a memory leak on older V8 (e.g. 9.4) where every created function leaked an empty object (`__do_not_cache`) fix #1945
4. Fixed a memory leak on older V8 where JS objects referenced by ScriptObject/Delegate were never released, because `v8::Persistent` does not Reset on destruction (now uses `v8::Global`)
5. Added Unity 6000.6 compatibility fixes: replaced the removed il2cpp `Object::Unbox` with `Object::GetRawData`, and skipped GCHandle operations for never-bound script object references that could crash
6. Fixed il2cpp crashes when calling `System.ValueType` methods directly on value types, and when a `System.Object` virtual call resolves to a struct override (now passes the unboxed `this`)
7. Synchronized PInvoke `ArrayBuffer` null handling with il2cpp
8. Completed the Android 16K Pagesize link options for all Unity native plugins (V8, Node.js, Python, Lua)
9. Fixed detection of the player data directory when exporting a Windows Visual Studio solution for Python
10. Unity 6000.6 compatibility fixes for WebGL backend

## [3.0.3] - 2026-09-04
1. Added member-level lazyload (build option `--lazyload`, requires V8 13 or above), supporting on-demand loading of instance methods/properties, static methods and readonly static properties (#2324) fix #2138
2. PuerTS Agent/MCP: the MCP http server is now implemented in C# and no longer depends on nodejs; added multi-session support; fixed the connection failure after restarting MCP and the failure of getting unity log when the agent is not started
3. nodejs backend supports `import` of node builtin modules (#2330)
4. Lua distinguishes integers from floats and validates the int32/uint32/uint64 range (#2336)
5. Updated the v8 library, fixing heap corruption (crash) caused by stale EphemeronRememberedSet entries of WeakMap puerts/backend-v8#29
6. Fixed a use-after-free crash after CppObjectMapper destruction when an external runtime is injected into the quickjs backend
7. Fixed the quickjs backend accepting number in `is_int32`/`is_uint32`, which made a float passed to an `object` parameter be handled as an int
8. Fixed a memory leak reported when the quickjs backend closes the VM fix #2107
9. Fixed `pesapi_release_value_ref` not resetting the v8::Persistent, which leaked the js function passed into a C# delegate and everything its closure captures (#2342)
10. Fixed undefined behavior in `pesapi_eval`: writing data into a vector that was only reserved but never resized
11. Fixed a deadlock when disposing ScriptEnv, caused by locking around GC.WaitForPendingFinalizers fix #2316
12. Fixed a crash when accessing ScriptObject after ScriptEnv is disposed (PInvoke `Tick` now calls CheckLiveness; under il2cpp `ScriptObject.Get` throws ObjectDisposedException once the ScriptEnv is disposed)
13. Fixed a missing v8::Locker in LowMemoryNotification under THREAD_SAFE
14. Fixed TerminateExecution holding a v8::Locker, which hung the calling thread instead of interrupting execution
15. Fixed by-ref argument overload matching in reflection calls under PInvoke (ref long/ref int always matched the first overload)
16. Three il2cpp(xil2cpp) fixes: by-ref argument overload matching in reflection calls; missing ClassInit before setting a static field; failure of passing non-native-pointer types such as `string` by ref/out
17. Fixed the ExtensionMethodInfos_Gen error when an extension class namespace happens to be the same as a PuerTS internal class name fix #2329
18. PInvoke: completed the handling of boxed primitives fix #2320; `int`/`uint` no longer accept floating point values fix #2325
19. Android 16K Pagesize support for the 3.x native projects (#2360)
20. Fixed the import settings of libPapiQuickjs.so for Android (arm64-v8a had no Android platform entry so it was not packaged into the apk; armeabi-v7a declared CPU ARM64), which caused DllNotFoundException on device (#2361)

## [3.0.2] - 2026-04-01
1. Code generation logic rewritten in C#, removing the dependency on JS-based generation (#2311) fix #2305
2. Added static C# wrapper generation support for PInvoke (non-il2cpp) environment (#2313)
3. PInvoke version added IntPtr support (mapped to int64)
4. Fixed compilation error when enabling THREAD_SAFE macro fix #2299
5. Python uses index syntax to create generics, removed public api `puerts.generic` (#2314)
6. Python supports using `List[String]` syntax for generics, with generic type prefix validation and loading (#2312)
7. Python supports calling instance generic methods via `method(this=DynObj)` (#2296)
8. Python adjusted generic usage from `__n` to `_n` (#2294)
9. Python supports using `[]` to pass generic parameters for class construction, added `puerts.generic_method` for static methods, improved `puerts.gen_iterator` (#2293)
10. Lua generic classes now use index syntax similar to Python
11. Added PuerTS Agent (Editor AI Assistant) with MCP service support, streaming responses, and various robustness improvements

## [3.0.1] - 2026-03-04
1. Fixed a crash caused by binding a JS function to different delegates, which could lead to duplicate delete crash fix #2290
2. Added thread-safety code to fix a probabilistic crash when connecting the debugger on macOS fix #2286
3. Fixed compilation issues when importing multiple backends and building for WebGL
4. V8 upgraded to 13.6.233.17, fixing a crash with async + arrow functions in bytecode fix #2270 (#2277)
5. Fixed the issue where removing the Node.js plugin on iOS caused compilation failures
6. Supported delegate ref parameter passing into JS fix #2257
7. Fixed the issue where WebSocket object GC would cause a hang
8. Tuanjieyinqing (Unity China Engine) compatibility
9. Unity 2018 compatibility fixes
10. Lua on WebGL reverted to longjmp; cannot longjmp in C++ functions (especially those containing try-catch)
11. Added `UnityEngine.Scripting.Preserve` to fix "no static field v" error under Unity 2022 WebGL default settings
12. Supported configurable delegates, fixing the issue where new test cases could not find bridge code
13. Python uses InitIsolatedConfig for isolated configuration (#2285)
14. Python class property access removed `get_`/`set_` prefix (#2282)
15. Python auto-sets home in .NET environment
16. NuGet added net9.0 and net10.0 support (#2284)
17. NuGet added Complete package (#2263)
18. Various NuGet packaging fixes for Python on macOS/Linux/Windows

## [3.0.0] - 2025-12-5
1. Brand-new core + language extension pack architecture, theoretically supporting any language
2. First batch of new languages: Lua, Python
3. Complete rewrite of the non-il2cpp environment, using ExpressionTree to dynamically generate bidirectional bridge code, balancing both performance and usability
4. NuGet support
5. Adjustments such as uint64 support and error handling improvements
6. Multi-backend coexistence capability — not only can different languages coexist, but same-language backends like V8 and QuickJS, or WebGL and QuickJS, can also coexist

## [2.2.3] - 2025-11-28
1. WebGL adopts a dual mechanism of FinalizationRegistry + WeakRef to ensure object collection fix #2199
2. Fixed a crash caused by passing a JSObject from a destroyed JS env into a normal JS env
3. In the il2cpp-optimized build, LowMemoryNotification is also available
4. Fixed a series of parameter validation mismatches between the il2cpp-optimized and P/Invoke versions
5. Improved support for nullable types in the il2cpp-optimized version
6. Fixed a crash when passing a BigInt to a uint parameter
7. Fixed an issue where virtual method calls did not invoke subclass implementations
8. Fixed non-public methods and properties being exported to JS fix #2241
9. Fixed an issue in the il2cpp-optimized version where reference fields in structs containing reference types could be garbage collected after being set fix #2243
10. Reflection now supports enum by ref

## [2.2.2] - 2025-05-13
1. Fixed the issue where the WebGL build tool would repeatedly execute npm install on Windows.
2. Added support for One-Click Export for WeChat Mini Games.
3. Resolved the "token overflowed internal buffer" compilation error, added DisallowedType checks, and fixed cases where wrappers referenced undeclared value types (fixes #2039).
4. Prevented exceptions caused by missing eval in WebGL environments from being directly thrown in JS, which could halt the program.
5. Removed the restriction requiring Puerts.WebGL.MainEnv.Get to create JsEnv in WebGL builds.
6. Added support for Unity's "Faster (smaller) builds" option (equivalent to WeChat export tool's "il2cpp optimize size") (#2046).
7. Fixed errors when accessing C# in native setTimeout callbacks under WebGL.
8. Optimized memory usage by removing storage of class/field names and storing method names as const char* pointers instead.

## [2.2.1] - 2025-04-25
1. Added WebGL support for il2cpp optimization (enabled by default)
2. WebGL build now automatically packages JS resources via PostBuild and modifies index.html
3. WebGL Editor removed Node.js backend dependency
4. Improved string transmission performance using UTF-16 encoding in il2cpp optimizations
5. Fixed parameter passing inconsistencies with previous il2cpp optimization versions
6. Resolved infinite loop in generic type self-referential code generation (filtered all generic classes in previous commit), fix #2015
7. Fixed JS function to JsObject conversion failure under il2cpp optimization, fix #2012

## [2.2.0] - 2025-3-18
1. native_src_il2cpp merged into native_src
2. il2cpp optimization feature no longer requires static library linking on Android (unsupported by some Unity versions)
3. il2cpp-generated wrapper code no longer needs to be separately compiled into plugins
4. il2cpp supports zero-GC reflection
5. QuickJS backend and Mult backend now support il2cpp optimization
6. Simplified compilation for QuickJS backend and Mult backend by directly integrating quick-ng source code compilation
7. Fixed compound type ref passing from C# to JS in il2cpp optimization, resolving #1886
8. Enabled il2cpp optimization by default for all platforms except iOS and WebGL during il2cpp packaging

## [2.1.1] - 2024-10-25
1. Disable JIT on the HarmonyOS platform.
2. Compatibility with higher versions of V8.
3. Upgrade QuickJS to the latest version.
4. V8 backend, add WebSocket support to QuickJS.
5. Add support for lazy loading and automatic unloading in the CJS implementation.
6. Resolve the issue of incomplete locking in V8 when defining the THREAD_SAFE macro in the plugin.
7. Add compilation support for NS (Nintendo Switch).
8. Fix memory leak in clearModuleCache.
9. Use the trimmed version by default on Android.

## [2.1.0] - 2024-06-25
1. Feature: Support for specifying whether the Backend is V8 or quickjs through JsEnv parameters.
2. Fix: Unity crashes when there are syntax errors in the loaded module during the execution of ExecuteModule in C#.
3. Feature: Allow puer.getLastException to retrieve errors from ExecuteModule (#1686).
4. Optimization: Refactor quickjs's esm to prevent the mixed use of quickjs api and v8 api in the same function, improving the previous situation where esm was heavily dependent on a certain version of quickjs backend, which prevented the upgrade of quickjs backend. Also, upgrade quickjs backend.
5. Fix: Issue of not finding symbols in the nodejs backend under Linux.
6. Fix: Issue of failing to load empty module files, fix #1700.
7. Optimization: Correct the gc issue of value type parameters, fix #1527.
8. Fix: Resolve the String leaks in the quickjs version.
9. Feature: Support for HarmonyOS compilation.
10. Fix: Encoding.UTF8.GetBytes returns bytes without a 0 at the end, which needs to be added manually, otherwise it will crash under AOT, fix #1691.
11. Feature: Record js stack when creating GenericDelegate in the editor, attach the stack when CheckLiveness fails for easy positioning (#1704).
12. Feature: Enable debugger support by default during debug builds (#1707).
13. Feature: Added support for v8 10.6.194.
14. Fix: Avoid properties with the same key in FunctionTemplate, fix #1714.
15. Optimization: console.log should output through Console.Error in non-unity environments.
16. Optimization: Refactor v8 esm implementation, support top-level-await.
17. Feature: Add v8.getHeapStatistics, v8.getHeapSpaceStatistics.
18. Optimization: Do not allow the new operator to be used on static functions.
19. Fix: Support for Explicit Interface Implementation, fix #1741.
20. Fix: quickjs backend js throw null/undefined will cause a crash, fix #1747.
21. Optimization: Remove the value field in $Ref<T>, fix #1752.
22. Optimization: Increment CtxGroupID for debugging each time (previously a fixed ID might have multiple JsEnv, single JsEnv multiple inspectors might have problems).

## [2.0.5] - 2024-05-07
1. fix: compat with zombieyang/puerts_unity_webgl_demo#53

## [2.0.4] - 2024-01-09
1. fix: the error when invoking extension method with out/ref args.
2. fix: the error when set a JSObject to `null`.
3. fix: the error when getting the arg index when invoking extension method with default arguments value.
4. fix: members of valuetype created by paramless ctor will be random value.

## [2.0.3] - 2023-11-02
1. important!: to follow the rules of Assetstore, move the generation menu from `PuerTS` to `Tools/PuerTS`
2. feature: support dynamic import (`import()`) #1540
3. fix: a bug in access control #1512
4. fix: a bug about Interface in DTS generation #1541
5. fix: a bug about functions returning Datetime in DTS generation #1565
6. fix: a bug in invoking ctors with params in xil2cpp mode #1519
7. fix: compating the latest Thread::GetThreadStaticDataForThread in xil2cpp mode #1503
8. fix: some generation error in xil2cpp mode #1520
9. fix: a memory issue after invoking paramless ctor of valuetype #1563

## [2.0.2] - 2023-09-07
1. fix: defaultParam's value is not as expected when StaticWrapper in generated @ctxdegithub
2. fix: could not build puerts with v8_8.4. In Unity2020-, the xil2cpp mode binary with v8_9.4 of android armv7 may not work. #1469
3. optimize: combine `libwee8.a` and `libpuerts.a` in android for xil2cpp mode @mingxxming
4. optimize: use universal binary instead of two binary with different arch in OSX now. @mikejurka
5. optimize: `JsEnv` now have a public `Isolate` field to get the pointer of `v8::Isolate` @mingxxming
6. optimize: remove our `SnapshotBlob.h`. Use v8's builtin snapshot instead. #1477
7. optimize: The build script can now run with low Node.js version @xiezheng-XD #1495
8. optimize: support inspector by default in Linux @geequlim

## [2.0.1] - 2023-08-16
1. Fix: NestedType was not declared correctly in `link.xml` #1460
2. Fix: `out` parameters with ValueType might cause crash in xil2cpp mode. #1460
3. Fix: default value of parameters in extension method was not correct in xil2cpp mode #1456
4. Fix: JSObject was not recycle correctly

## [2.0.0] - 2023-07-31
1. Fix: `debugpath` was not work and make VSCode debug not availabled
2. Fix: `puer.$genericMethod` cannot get the genericMethod from super class in xil2cpp mode #1417 @danij91
3. Fix: `GetFriendlyName is not a function` when generating extensionInfo #1437

This is the first stable version of `2.0.0`. Shout out to everyone who attending the test.

If you need any help in upgrading. See [upgrade guide](https://puerts.github.io/en/docs/puerts/unity/other/upgrade/)

## [2.0.0-rc.1] - 2023-07-14
1. Fix: BlitableCopy was broken issue #1427
2. Fix: two wrapper generation issue #1433 #1432

## [2.0.0-rc.0] - 2023-06-30
1. Fix: struct's paramless default ctor was unable to use #1301
2. Fix: op_xxxx method was unable to use after generated #1399
3. Fix: `GetFriendlyName` was not defined after generated
4. Fix: the Constructor of BlittableCopy Type didn't invoked
5. Optimization: isESM check optimize #1391

## [2.0.0-pre.5] - 2023-06-15
1. Fix: Error occurs when generating classes with `op_explicit` #1363.
2. Fix: Issue with `ClearModuleCache` causing a crash #1364.
3. Fix: Error in generating when struct produces recursive definition through pointers in xil2cpp mode #1365.
4. Fix: Crash when printing struct in xil2cpp mode #1376.
5. Fix: Crash when assigning JSObject to numeric type C# Field/Property #1383.
6. Fix: Issue with ineffective `Filter`.
7. Optimization: Changed xil2cpp mode's c plugin code to be generated instead of being included in the package.
8. Optimization: Added FAQHelper to optimize code generation and error prompts during build.
9. Optimization: Improved error messages for reflection calls, compatible with trimmed interfaces.
10. Optimization: Changed the separator for console.log elements from comma to space.
11. Optimization: Improved Node.js event loop #1093 #1279.
12. Optimization: Suppressed warnings from DefaultMode's StaticWrapper.
13. Feature: Added `JSObject.Get<T>(string)` and refactored ExecuteModule to use this Get interface.
13. Feature: Added Filter for xil2cpp valuetype declaration.

## [2.0.0-pre.4] - 2023-05-29
1. Fix: the Error message threw from JS to CS would have unexpected character.
2. Fix: doc generating fix #1322 #1329
3. Fix: if an error is thrown in constructor, some valuetype would become null unexpectly.
4. optimize: performance in WebGL is optimized.
5. Fix: dts with Enumerable would throw compile error #1322
6. To distinguish the meaning between Unity Il2cpp backend, we named the new il2cpp binding mode(v2 mode) to xIl2cpp mode.
7. Fix: in xIl2cpp mode, create Puerts.ArrayBuffer in csharp would make its memory unstable. #1340
8. Fix: in xIl2cpp mode, it would crash when returning a valuetype in a method with returntype `System.Object`.
9. Fix: in xIl2cpp mode, it would crash when transfering nullable valuetype. #1320
10. Fix: in xIl2cpp mode, it would crash when setting a valuetype to ref/out arguments. #1343
11. Register logic refactor: #1317. Now we have a new access control ability.

## [2.0.0-pre.3] - 2023-04-19
1. Fix: ios Node.js cannot start for PuerTS's openupm version #1302
2. Fix: the dependencies of DontBinding methods are still generated in DTS generation #1295
3. Fix: some properties only have setters will report errors in wrapper generation #1298
4. Fix: several problems with static fields in il2cpp binding mode #1288
5. Fix: il2cpp binding mode + Unity2021 will crash when using structs reflecting #1288
6. Fix: still cannot find generic classes after link.xml generation #1288
7. Feature: add C# Enumerable forof support on JS side #1234
8. Feature: refactor old ExecuteModule implementation to be consistent with il2cpp binding mode. At the same time, import 'csharp' and import 'puerts' are no longer supported, and it is recommended to use global variables.
9. Feature: add `IResolvableLoader` to implement node_modules loading and solve #1270.
10. Feature: add `IBuiltinLoadedListener` to allow Loader to do some operations after the built-in script is executed, which is convenient for encapsulating third-party Loader.

## [2.0.0-pre.1] - 2023-02-27
1. Add a new language binding directly based on il2cpp and there will be huge performance benifit. see our docsite for more information.
2. The package layout of unity code in this repository is changed to UPM layout.
3. Move the [commonjs-support](https://github.com/puerts/puerts-commonjs) package into this package.

***breaking change since 1.x***
1. `System.DateTime` will no longer translate to `Date` in Javascript #1145
2. TypedValue could pass to a object only. You will no longer use it to select overload.
3. If a method has no overload and default param, PuerTS will not check the type of the params in ReflectionMode(SlowBinding).
4. The accessor key of ref object change to `[0]` instead of `['value']`. (If all your code was using `puer.$ref` or `puer.$unref`, it will take no effect)
5. As what we mentioned in changelog of 1.4: there will be no `require` by default in 2.0.

## [1.4.1] - 2023-03-02

> changelog since 1.4.0

1. fix: the crashed after getting a StackOverflowException #1208
2. fix: could not get any log in inspector with Node.js backend. #1201
3. fix: if a error is thrown in ESM and the message contains line ends, the error message could be incorrect. #1188
4. fix: did not filt a obsoleted property setter/getter. #1152
5. fix：when passing a JS number to C# `object`. the number would be cut to a Int.
6. feature: JsEnv.ClearModuleCache can clear ESM module cache now.
7. feature: now you can use JSObject to store a JS function. #1143 #1144
8. feature: add `EXPERIMENTAL_PUERTS_DISABLE_SLOWBINDING`. It will be useful in somewhere need to do access control. This feature is still experimental and will be changed in the future.
9. optimize: do not lock the mutex when destroying a JSFunction or JSObject.

## [1.4.1-pre.2] - 2023-02-09
1. fix: could not get any log in inspector with Node.js backend. #1201
2. fix: if a error is thrown in ESM and the message contains line ends, the error message could be incorrect. #1188
3. optimize: do not lock the mutex when destroying a JSFunction.
4. feature: JsEnv.ClearModuleCache can clear ESM module cache now.

## [1.4.1-pre.1] - 2023-01-27
1. fix: did not filt a obsoleted property setter/getter. #1152
2. feature: add console.time. #1170
3. feature: now you can use JSObject to store a JS function. #1143 #1144

## [1.4.1-pre.0] - 2022-12-23
1. fix：when passing a JS number to C# `object`. the number will be cut to a Int.
2. feature: add `PUERTS_DISABLE_SLOWBINDING`. It will be useful in somewhere need to do access control.

## [1.4.0] - 2022-11-24
1. fix: requiring failed when searching directory named with `.`

## [1.4.0-rc.7] - 2022-11-15
1. fix：ts error when some methods are returning Task without GenericType #1027
2. fix：Nested class in Generic class will cause error in StaticWrapper #1030
3. fix：illegal unity api access erro when creating JsEnv not in main thread#1049
4. fix：`IsByRefLike` missing error in Unity2021.1 #1050
5. feature：add support for Android x86_64 (v8/quickjs)
6. feature：add `Puerts.IModuleChecker`. if your `ILoader` implement this interface. Then you can indicate which extname of jsfile will be treated as ESM Module.

## [1.4.0-rc.6] - 2022-10-20
1. support ambigious methods calling after generated staticwrapper. #1020
2. fix a bug that after blittablecopy staticwrapper generated, passing two or more struct from C# to a JSFunction will get wrong JS arguments #1018
3. fix Array Type arguments will cause error in staticwrapper #1015
4. refactor the template of wrapper and get a little performance improvement [report](https://github.com/puerts/PerformanceTesting/tree/build/States) 
5. add missing '--jitless' flag for ios PuerTS with nodejs backend

## [1.4.0-rc.2] - 2022-09-28
1. full platform support for Node.js (i.e. Android and iOS support added). upm package now uses Node.js Backend by default.
2. In order to make the Node.js function more convenient to use, and also to solve the problem of WebGL version in WeChat mini-game, from this version on, add global variables `CS` and `puer`, corresponding to the original `require('csharp')` and `require('puerts')`. Please change the using of `require` to `global.CS`, `global.puer`, `import 'xxx'`. The `require` in PuerTS will be considered to be removed in version 1.5.
3. Add `JsEnv.Backend` and add some GC API. `LowMemoryNotification` has moved into it too.
4. refactor `NodeRunner`
5. `ExecuteModule` handling of multi-level dependencies fixed.
6. GeneralSetterManager/GeneralGetterManager optimization #688
7. fix the bug that inspector break point + `setInterval` will cause crash #707
8. support multiple inspectors connection for one single JsEnv, `hotreload` can also be used with inspector at the same time now #841
9. remove `Node.js backend`'s `--no-browser-globals`
10. fix the problem that circular dependency will cause crash when loading ESM
11. fix the problem that ESM throws error when loading dependency with relative path
12. add `import.meta.url` when module is loading
13. fix the problem that dts reports an error when generating nullable types

## [1.4.0-preview.6] - 2022-07-08
1. support multi inspector client 
2. fix the inspector crash problem in unity2021.3.4+
3. fix #708
4. disable generic wrapper in unity2018-

## [1.4.0-preview.5] - 2022-07-08
1. downgrade the v8 to 8.4 in android、ios building. to avoid #908
2. fix #907

## [1.4.0-preview.3] - 2022-07-08
1. merge 1.3.5 
2. fix #899

## [1.4.0-preview.2] - 2022-06-20
1. fix android arm64 plugin meta

## [1.4.0-preview.1] - 2022-06-10
1. support apple silicon #591
2. upgrade the default v8 to 9.4，nodejs to 16
3. make all members become configurable #667
4. add `require('puerts').getLastException` to get the Error instance #629
5. change LC_RPATH setter to support silicon

## [1.3.8] - 2022-08-31
1. fix: didn't check NativeObject's type when setting fields. #954
1. fix: easy to cause `task.GetAwaiter(...).OnCompleted is not a function` error in Unity's Ilcpp mode #966
2. optimize: the memory usage for JSObject #947
2. optimize: disable setting constructor's BindingMode to Lazy
2. optimize: disable reflect extension feature in Editor's Playmode

## [1.3.7] - 2022-07-28
1. disable generic wrapper by default in 1.3 #937 #918
2. fix: arguments number mismatch when generating BlittableCopy #938
3. fix: MJSImporter will cause warning in 2018
4. fix: #912

## [1.3.6] - 2022-07-13
1. fix: UnityMenu.cs code bug fix.
2. fix: thrown error when generating generic type with constrained generic argument.

## [1.3.5] - 2022-07-06
1. fix: duplicated key error during generating: #657
2. fix: cannot $generic a Type with Enum #856
3. fix: did not filter the pointer type in delegate during generating: #857
4. fix: in the d.ts, the return type of an interface's extension method would be wrong: #857
5. fix: do not generate extension method for enum #857
6. fix: some order of parameters with ArrayBuffer will throw an Error. #853
7. feature: support invoking generic method without constraint: #819
8. feature: the wrapper file of a generic type can now combine into one single file. #816
9. feature: TypedValue can now pass to the argument of the corresponding type. #833
10. optimize: add a reusable Github action for downloading JS backend artifact.
11. optimize: can download the backend file by a URL in action.

## [1.3.4] - 2022-05-18
1. the module csharp in d.ts will use export = just like what Node.js did #750
2. fix: ignored assemblies which path is with Editor when generating extension method #735
3. add try catch for builtin script running. and will destroy the jsengine when error is thrown.
4. the Debug build of Plugin will now have the global.gc function.

## [1.3.3] - 2022-04-17
1. fix: some event members did not generated as LazyMember Tencent#739
2. fix: some parameters with in modifier would use ref modifier to invoke in the generated code. Tencent#758
3. fix: the op_Implicit method could not be called Tencent#767

## [1.3.2] - 2022-04-06
1. fix: unity would not ignore iOS library when in Android Mode.
2. fix: old filter wrongly return BindingMode.SlowBinding
3. add .asmdef in main repository

## [1.3.0] - 2022-04-05
1. rearrange the directory layout to support UPM
2. Generator refactored. Generator is seperated to many small file now.
3. Rename LibVersion to ApiLevel。
4. JSFunction::Invoke refactored，fix #681 。
5. Deleted some deprecated v8 calls. to make puerts compat with v8 8.4++。
6. New concept `LazyBinding`：
    In 1.3- when you write `return false` in filter for some c# member. That member will still do TypeRegist by reflection could be call during runtime.
    Now, this feature will still work. But that kind of member will do reflection during first invoke but not during TypeRegister.
 8. New form of `filter`
     To compat with the new `LazyBinding` mode. `Filter` now can not only return a boolean but can return a `BindingMode`. Which is a enum inculde `FastBinding` (means will generate static wrapper)、`LazyBinding` (mentioned above)、`DontBinding` (can not be called during runtime)。you can find an example in `U2018Compatible.cs`
