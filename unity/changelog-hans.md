# Changelog
All notable changes to this package will be documented in this file.

The format is based on [Keep a Changelog](http://keepachangelog.com/en/1.0.0/)
and this project adheres to [Semantic Versioning](http://semver.org/spec/v2.0.0.html).

[english version](./changelog.md)

## [3.0.5] - 2026-12-03
1. 新增 `BackendV8.SetFlags(string flags)`，可在 C# 中设置额外的 V8 启动参数而无需重新构建 native 插件；必须在创建第一个 V8 ScriptEnv 之前调用，后设置的同名 flag 会覆盖插件内置的默认值
2. 修复 il2cpp 下 GC 后、Tick 前把 JS 对象重新传给 C# 导致 `value_ref` 引用计数泄漏、JS 对象永远无法回收的问题；同时修复 JS 函数重复转委托泄漏弱 GCHandle 的问题。PInvoke 同步了相同的引用计数语义（修复重复 release、弱 GCHandle 从不 Free、Dispose 后仍被复用的问题）

## [3.0.4] - 2026-11-20
1. Unity 内置 Python 3.14；Python 后端自带 Python 运行时（PythonHome~），编辑器和桌面/玩家构建均不再依赖系统安装的 Python
2. 修复 LowMemoryNotification 集中回收时 `createFunction` 批量回调回收的 O(n^2) 性能问题
3. 修复低版本 V8（如 9.4）下每次创建函数泄漏一个空对象（`__do_not_cache`）的问题 fix #1945
4. 修复低版本 V8 下 ScriptObject/Delegate 引用的 JS 对象无法释放的问题，原因是 `v8::Persistent` 析构时不会自动 Reset（改为使用 `v8::Global`）
5. 新增 Unity 6000.6 兼容修复：用 il2cpp `Object::GetRawData` 替换被移除的 `Object::Unbox`；对从未绑定过的 script object 引用跳过 GCHandle 操作，避免崩溃
6. 修复 il2cpp 下的崩溃：对值类型直接调用 `System.ValueType` 上的方法，以及 `System.Object` 虚方法调用解析到结构体 override 时（改为传入 unbox 后的 `this`）
7. PInvoke 的 `ArrayBuffer` null 值处理与 il2cpp 保持一致
8. 为 Unity 所有 native 插件补齐 Android 16K Pagesize 链接选项（V8、Node.js、Python、Lua）
9. 修复为 Python 导出 Windows Visual Studio 解决方案时定位 player data 目录的问题
10. 新增WebGL的Unity 6000.6 兼容修复

## [3.0.3] - 2026-09-04
1. 新增成员粒度的lazyload（编译选项 `--lazyload`，V8 13及以上生效），支持实例方法/属性、静态方法、只读静态属性的按需加载 (#2324) fix #2138
2. PuerTS Agent/MCP：MCP的http server改为C#实现，不再依赖nodejs；支持多会话；解决重启MCP后连不上、没启动Agent时mcp获取unity log失败的问题
3. nodejs后端支持以 `import` 方式引入node内置模块 (#2330)
4. Lua区分整数与浮点数，并对 int32/uint32/uint64 做范围校验 (#2336)
5. 更新v8库，解决v8 WeakMap的EphemeronRememberedSet陈旧条目导致堆破坏（崩溃）的问题 puerts/backend-v8#29
6. 修复quickjs后端外部注入runtime的情况下，CppObjectMapper销毁后的UAF崩溃
7. 修复quickjs后端 is_int32/is_uint32 接受number，导致浮点传object参数被处理成int的问题
8. 修复quickjs后端关闭虚拟机时报内存泄漏的问题 fix #2107
9. 修复 pesapi_release_value_ref 没有Reset v8::Persistent，导致传入C# delegate的js函数及其闭包泄漏的问题 (#2342)
10. 修复 pesapi_eval 中vector只reserve未resize就写入数据的未定义行为
11. 解决ScriptEnv dispose时GC.WaitForPendingFinalizers加锁导致死锁的问题 fix #2316
12. 解决ScriptEnv dispose后访问ScriptObject崩溃的问题（PInvoke的Tick增加CheckLiveness；il2cpp下ScriptObject.Get检测到ScriptEnv已释放则抛ObjectDisposedException）
13. 修复THREAD_SAFE模式下LowMemoryNotification漏加Locker的问题
14. 修复TerminateExecution持有v8::Locker会导致调用线程卡死、无法中断执行的问题
15. 修复PInvoke下反射调用by-ref参数的重载匹配错误（ref long/ref int总是命中第一个重载）
16. il2cpp（xil2cpp）三处修复：反射调用by-ref参数的重载匹配错误；设置静态字段前未做类初始化（ClassInit）；ref/out传string等非原生指针对象失败
17. 修复扩展类的名字空间恰好和PuerTS内部类目一样时 ExtensionMethodInfos_Gen 报错的问题 fix #2329
18. PInvoke补全boxed primitive的处理 fix #2320；int/uint不再接受浮点数 fix #2325
19. Android 16K Pagesize支持（libPuertsCore / libPapiQuickjs / libWSPPAddon）(#2360)
20. 修复Android下 libPapiQuickjs.so 的导入设置错误（arm64-v8a没有配置Android平台导致没打进包，armeabi-v7a的CPU配成了ARM64），解决真机 DllNotFoundException 的问题 (#2361)

## [3.0.2] - 2026-04-01
1. 代码生成逻辑重写为C#实现，移除对JS版生成的依赖 (#2311) fix #2305
2. PInvoke（非il2cpp）环境支持静态C# wrapper生成 (#2313)
3. PInvoke版本加入IntPtr的支持（映射到int64）
4. 修复打开THREAD_SAFE宏报错的问题 fix #2299
5. Python使用索引语法创建泛型，移除公开api `puerts.generic` (#2314)
6. Python支持用 `List[String]` 方式使用泛型，同时支持泛型类型前缀的验证和加载 (#2312)
7. Python支持以 `method(this=DynObj)` 的方式调用实例的泛型方法 (#2296)
8. Python调整泛型使用 `__n` 为 `_n` (#2294)
9. Python支持使用 `[]` 传入泛型来构建类，添加 `puerts.generic_method` 方法（目前只支持静态方法），完善 `puerts.gen_iterator` (#2293)
10. Lua泛型类也改为和Python类似的索引语法
11. 新增 PuerTS Agent（编辑器AI助手），支持MCP服务、流式响应等功能

## [3.0.1] - 2026-03-04
1. 解决一个js函数绑定不同的delegate可能会导致重复delete崩溃的问题 fix #2290
2. 尝试增加线程安全代码，解决mac下调试链接时的概率崩溃 fix #2286
3. 解决同时引入多个backend，打包webgl的一些编译问题
4. V8 升级到 13.6.233.17，解决字节码下async+箭头函数的崩溃问题 fix #2270 (#2277)
5. 解决ios下去掉nodejs插件时用例编译不过的问题
6. 支持delegate的ref参数传入js fix #2257
7. 解决ws对象gc时会卡住的问题
8. 团结引擎兼容
9. Unity 2018兼容修复
10. lua在webgl上回退回longjmp；不能在c++函数（特别是包含try-catch的）里longjmp
11. 加上UnityEngine.Scripting.Preserve，解决unity2022 webgl默认设置下lua用例会报"no static field v"的问题
12. 支持delegate可以配置，解决新增用例找不到桥接代码的问题
13. python 使用 InitIsolatedConfig 隔离配置 (#2285)
14. python 类属性访问移除 get_/set_ 前缀 (#2282)
15. python .NET 下自动设置 home
16. nuget 添加 net9.0 net10.0 (#2284)
17. Nuget 添加 Complete 包 (#2263)
18. 各项nuget对python在macOS/Linux/Windows的打包修复

## [3.0.0] - 2025-12-5
1. 全新的核心+语言扩展包架构，理论上可以支持任意语言
2. 首批新增语言：lua、python
3. 非il2cpp环境完全重写，采用ExpressTree动态生成双向桥接代码，兼顾了性能和易用性
4. 支持nuget
5. 一些诸如uint64支持，错误处理方式的调整
6. 多后端并存能力，不仅不同语言可以并存，同语言比如v8和quickjs，webgl和quickjs也能并存

## [2.2.3] - 2025-11-28
1. webgl采用FinalizationRegistry+weakref双重机制保障对象回收 fix #2199
2. 修复传一个已经销毁的jsenv的jsobject到一个正常jsenv会导致崩溃的问题
3. il2cpp优化下LowMemoryNotification也是可用的
4. il2cpp优化和pinvoke版本一系列参数校验不对齐的问题修正
5. il2cpp优化版本对于nulable更好的支持
6. 解决传bigint给uint参数会崩溃的问题
7. 解决虚方法调用没有调用到子类的问题
8. 解决非public方法及属性也会导出到js的问题 fix #2241
9. il2cpp优化含引用类型的结构体，其引用字段设置后可能被gc的问题 fix #2243
10. 反射支持枚举的ref

## [2.2.2] - 2025-5-13
1. 解决webgl打包工具windows下会重复npm i安装的问题
2. 微信小游戏一键导出的支持
3. 解决“token overflowed internal buffer”编译错误，并加入DisallowedType的判断，wrap引用了值类型但没声明的情况，fix #2039
4. webgl环境没有eval的异常不直接抛在js，这会导致程序halt
5. 不再限制webgl下必须得用Puerts.WebGL.MainEnv.Get来创建JsEnv
6. 支持Unity生成的“Faster (smaller) builds”选项（对应微信导出工具的il2cpp optimize size ） (#2046)
7. 修正webgl环境下，原生setTimeout回调中访问C#报错的问题
8. 优化掉类名和字段名的存放，方法名改为存放const char*指针，节省内存

## [2.2.1] - 2025-4-25
1. webgl也支持il2cpp优化特性了，并默认打开
2. webgl版本通过PostBuild自动打包js资源，自动修改index.html
3. webgl版本Editor不再依赖nodejs backend
4. il2cpp优化特性通过utf16传递支持优化字符串传输性能
6. il2cpp优化特性一些和之前版本的参数传递，判断不一致的修复
7. 解决泛型实例递归引用自己导致生成代码死循环（上个提交把所有泛型类都过滤了），fix #2015
8. il2cpp优化下，js函数转不了JsObject的问题，fix #2012

## [2.2.0] - 2025-3-18
1. native_src_il2cpp合并到native_src
2. il2cpp优化特性在android下不再要求静态库连接（有些unity不支持）
3. il2cpp生成wrapper代码无需另外编译进plugins
4. il2cpp支持0 gc反射
5. quickjs backend以及mult backend支持il2cpp优化
6. 简化quickjs backend和mult backend的编译，直接引入quick-ng源码编译
7. 修正il2cpp优化的复合类型ref从c#到js的传递，fix #1886
8. 除了ios和webgl之外所有平台的il2pp打包都默认开启il2cpp优化

## [2.1.1] - 2024-10-25
1. 鸿蒙平台禁用jit
2. 高版本v8兼容
3. 升级quickjs到最新版本
4. v8 backend，quickjs添加websocket支持
5. 添加支持模块lazyload和自动卸载的cjs实现。
6. 解决plugin定义THREAD_SAFE宏，v8加锁不全的问题
7. 添加ns（Nintendo Switch）的编译支持
8. 解决clearmodulecache的内存泄露
9. android下默认使用剪裁版本

## [2.1.0] - 2024-06-25
1. 功能：支持JsEnv参数指定Backend是V8还是quickjs；
2. 修复：C#中执行ExecuteModule时如果被加载模块有语法错误Unity会崩溃
3. 功能：让puer.getLastException可以拿到ExecuteModule的错误 (#1686)
4. 优化：重构quickjs的esm，实现同一个函数中不会出现quickjs api和v8 api混用的情况，改进之前esm强依赖quickjs backend某版本实现导致quickjs backend无法升级情况。并升级quickjs backend。
5. 修复：linux下nodejs后端找不到符号的问题
6. 修复：加载空module文件失败的问题，fix #1700
7. 优化：修正值类型参数的gc问题，fix #1527
8. 修复：解决quickjs版本的String leaks
9. 功能：鸿蒙系统编译支持
10. 修复：Encoding.UTF8.GetBytes返回byte是不加0结尾的，需要手动加，否则AOT下会崩溃，fix #1691
11. 功能：编辑器下创建GenericDelegate时记录js堆栈，在CheckLiveness失败时附带堆栈方便定位 (#1704) 
12. 功能：debug 构建时默认开启调试器支持 (#1707)
13. 功能：新增v8 10.6.194的支持
14. 修复：避免FunctionTemplate同key的属性， fix #1714
15. 优化：console.log在非unity环境应该通过Console.Error输出
16. 优化：重构v8 esm实现，支持top-level-await
17. 功能：添加v8.getHeapStatistics，v8.getHeapSpaceStatistics
18. 优化：不允许对静态函数执行new操作符
19. 修复：支持Explicit Interface Implementation，fix #1741
20. 修复：quickjs后端js throw null/unfined会导致崩溃，fix #1747
21. 优化：$Ref<T>中去掉value字段，fix #1752
22. 优化：调试CtxGroupID每次递增（之前固定一个ID可能多JsEnv，单JsEnv多inspector可能有问题）

## [2.0.5] - 2024-05-07
1. 修复: 添加几个zombieyang/puerts_unity_webgl_demo#53用到的api

## [2.0.4] - 2024-01-09
1. 修复：调用extension方法并且方法带out或者ref参数会报错
2. 修复：将JSObject赋值为null会报错
3. 修复：调用带默认参数的extension函数时index读取不正确的bug
4. 修复：xil2cpp下，值类型无参构造字段为随机值的问题

## [2.0.3] - 2023-11-02
1. 重要：遵循Assetstore策略，生成菜单由PuerTS改到了Tools/PuerTS内
2. 功能：支持dynamic import（即`import()`）#1540
3. 修复：权限控制的一些bug #1512
4. 修复：dts生成时关于interface的一些问题 #1541
5. 修复：返回DateTime类型的函数dts错误的问题 #1565
6. 修复：xil2cpp模式下对带params构造函数调用出错的问题 #1519
7. 修复：xil2cpp模式下适配Thread::GetThreadStaticDataForThread参数变更 #1503
8. 修复：xil2cpp模式下某些类生成出错的问题 #1520
9. 修复：xil2cpp模式下调用结构体无参构造函数时导致的内存问题 #1563

## [2.0.2] - 2023-09-07
1. 修复：静态wrapper里params参数获取到的默认值不正确的问题 @ctxdegithub
2. 修复：使用v8_8.4版本build的问题。unity2020及以下xil2cpp模式armv7可能需要v8_8.4才能编通 #1469
3. 优化：xi2cpp模式下安卓平台合并v8和puerts两个库
4. 优化：mac下改为使用universal binary，不再区分两个平台（覆盖升级时请注意删除旧Plugin）@mikejurka
5. 优化：JsEnv现在会暴露Isolate字段，获得v8::Isolate的指针 @mingxxming
6. 优化：去掉puerts自己的SnapshotBlob.h，直接使用v8内置的
7. 优化：构建脚本现在可以运行在低版本node上 @xiezheng-XD #1495
8. 优化：Linux平台自带inspector @geequlim

## [2.0.1] - 2023-08-16
1. 修复：内部类型在link.xml中声明不正确的问题 #1460
2. 修复：xil2cpp模式下使用结构体out参数可能导致crash的问题 #1460
3. 修复：xil2cpp模式下扩展函数获取默认参数不正确的问题 #1456
4. 修复：JSObject没有正确调用回收的问题

## [2.0.0] - 2023-07-31
1. 修复：debugpath失效并导致VSCode调试不可用的问题
2. 修复：xil2cpp模式下`puer.$genericMethod`无法获取父类泛型函数的问题 #1417 @danij91
3. 修复：生成代码时报GetFriendlyName is not a function的问题 #1437

这个版本是2.0第一个正式版本。感谢所有参与过2.0内测的朋友。

对升级有疑问的朋友可以参见[升级指南](https://puerts.github.io/docs/puerts/unity/other/upgrade)

## [2.0.0-rc.1] - 2023-07-14
1. 修复: BlittableCopy不可用的问题 #1427
2. 修复: 两个wrapper生成的问题 #1433 #1432

## [2.0.0-rc.0] - 2023-06-30
1. 修复：xil2cpp模式下结构体默认无参构造函数不可用的问题 #1301
2. 修复：运算符重载不可用的问题 #1399
3. 修复：已生成wrapper时点击生成报GetFriendlyName不存在的问题
3. 修复：BlittableCopy类构造函数不生效的问题
4. 优化：isESM检测优化 #1391

## [2.0.0-pre.5] - 2023-06-15
1. 修复：生成带op_explicit的类的时候会出现报错 #1363
2. 修复：ClearModuleCache导致crash的问题 #1364
3. 修复：xil2cpp模式下结构体通过指针的方式产生递归定义时生成报错的问题 #1365
4. 修复：xil2cpp模式下打印结构体时crash的问题 #1376
5. 修复：向数字类型的C# Field/Prop赋值JSObject时crash的问题 #1383
6. 修复：Filter过滤失效的问题
7. 优化：xil2cpp的c plugin代码改成生成出来，而不是包内自带。
8. 优化：添加FAQHelper，用于优化代码生成和build时的错误提示
9. 优化：反射调用时错误信息优化，兼容接口被裁剪的情况
10. 优化：console.log各个元素的分隔符由逗号变为空格
11. 优化：Node.js事件循环优化 #1093 #1279
12. 优化：屏蔽了DefaultMode StaticWrapper报的警告
13. 功能：添加`JSObject.Get<T>(string)`，ExecuteModule也重构改为使用该Get接口
14. 功能：添加了一种新的Filter用于过滤xil2cpp模式的结构体类型声明

## [2.0.0-pre.4] - 2023-05-29
1. 修复：从JS往C#抛错时可能出现非法字符。
2. 修复：注释文档生成的两个问题 #1322 #1329
3. 修复：如果一个C#对象的构造函数抛错，可能导致后续有对象莫名其妙变为null
4. 优化：WebGL下的性能优化
5. 修复: 生成继承于IEnumerable的类在dts下报错 #1322
6. 为了更好区分`Unity本身的Il2cpp backend`和我们在2.0版本新做的`puerts il2cpp特别优化模式`，我们将我们2.0的新模式命名为`xIl2cpp mode`
7. 修复：在xIl2cpp模式下，在C#侧创建ArrayBuffer可能导致它的内存被改写。#1340
8. 修复：在xIl2cpp模式下，在一个返回值为System.Object的函数里返回结构体会导致crash。
9. 修复：在xIl2cpp模式下，传递nullable valuetype会导致crash。 #1320
10. 修复：在xIl2cpp模式下，往ref/out参数设置valuetype会导致crash。 #1343
11. 类注册逻辑重构: #1317。现在我们拥有了全新的权限控制能力，修复了一些xil2cpp模式下的相关问题。

## [2.0.0-pre.3] - 2023-04-19
1. 修复：openupm版本ios Node.js无法启动的问题 #1302
1. 修复：DTS生成时DontBinding方法的依赖依旧被生成的问题 #1295
1. 修复：wrapper生成时某些property只有setter时报错的问题 #1298
1. 修复：il2cpp绑定模式下，static field的若干问题 #1288
1. 修复：il2cpp绑定模式+Unity2021 反射调用结构体时的crash问题 #1288
1. 修复：link.xml生成后，il2cpp绑定模式下依然无法找到泛型类的问题 #1288
1. 功能：添加C# Enumerable在JS侧的forof支持 #1234
2. 功能：重构旧版ExecuteModule的实现，使之与il2cpp绑定模式下一致。同时不再支持import 'csharp'和 import 'puerts'，建议使用全局变量。
3. 功能：添加`IResolvableLoader`，用于实现node_modules加载与解决 #1270 问题
4. 功能：添加`IBuiltinLoadedListener`，可以让Loader在内置脚本执行完毕后做一些操作，便于封装第三方Loader。

## [2.0.0-pre.1] - 2023-02-27
1. 添加了新的il2cpp binding方式，性能有飞跃式提升。详见官方文档`Il2cpp绑定`章节
2. 本仓库的Unity代码变为了UPM目录结构。
3. 将[commonjs-support](https://github.com/puerts/puerts-commonjs)包移入了本仓库。

***与1.x版本不兼容的地方***
1. DateTime不再映射到js Date对象 #1145
2. TypedValue只能传给object类型，不再具备选择重载的作用。
3. 反射模式下，如果一个函数无重载也无默认参数，不会进行参数检查
4. Ref所使用的下标由['value']变为[0]（如果你代码使用的是puer.$ref和puer.$unref，而不是直接使用下标的话，不受影响）
5. 1.4版本中预告过的：2.0版本不自带require

## [1.4.1] - 2023-03-02

> 以下为相比1.4.0的内容

1. 修复：出现stack overflow错误后JsEnv析构产生crash的问题 #1208
2. 修复：Node.js版本连接inspector时打不出Log #1201
3. 修复：ESM模块报错时报错信息包含换行符会导致报错信息不正确。#1188
4. 修复：生成时Obsolete字段未被过滤的问题。 #1152
5. 修复：将JS数字传递给C# object时，浮点数精度丢失的问题。
6. 功能：JsEnv.ClearModuleCache现在可以清理ESM模块缓存
7. 功能：JSObject现在可以接收一个JS函数。#1143 #1144
8. 功能：添加PUERTS_DISABLE_SLOWBINDING，适用于需要做权限控制的地方。
9. 功能：添加EXPERIMENTAL_PUERTS_DISABLE_SLOWBINDING，适用于需要做权限控制的地方。该功能为试验功能，还可能改动。
10. 优化：销毁JSFunction、JSObject时不加锁

## [1.4.1-pre.2] - 2023-02-09
1. 修复：Node.js版本连接inspector时打不出Log #1201
2. 修复：ESM模块报错时报错信息包含换行符会导致报错信息不正确。#1188
3. 优化：销毁JSFunction时不加锁
4. 功能：JsEnv.ClearModuleCache现在可以清理ESM模块缓存

## [1.4.1-pre.1] - 2023-01-27
1. 修复：生成时Obsolete字段未被过滤的问题。 #1152
2. 功能：添加console.time。#1170
3. 功能：JSObject现在可以接收一个JS函数。#1143 #1144

## [1.4.1-pre.0] - 2022-12-23
1. 修复：将JS数字传递给C# object时，浮点数精度丢失的问题。
2. 功能：添加PUERTS_DISABLE_SLOWBINDING，适用于需要做权限控制的地方。

## [1.4.0] - 2022-11-24
1. 修复：commonjs 查找带.目录时的问题

## [1.4.0-rc.7] - 2022-11-15
1. 修复：返回无泛型Task时typescript检查报错的问题 #1027
2. 修复：泛型类内部类在wrapper报错的问题 #1030
3. 修复：子线程创建JsEnv报跨线程访问Unity API的错#1049
4. 修复：Unity2021.1下报`IsByRefLike`缺失的错 #1050
5. 功能：添加v8和quickjs的Android x86_64支持
6. 功能：新增Puerts.IModuleChecker。传入的ILoader如果实现了该接口，则可以自定义哪些文件后缀会被识别为ESM模块

## [1.4.0-rc.6] - 2022-10-20
1. 支持了staticwrapper生成后，歧义方法的调用 #1020
2. 修复BlittableCopy模式下，同时为JS函数传递两个结构体时的错误 #1018
3. 修复Array类型再wrapper重载选择时报错 #1015
4. 重构wrapper模板，小幅度性能提升 可参见[性能报告](https://github.com/puerts/PerformanceTesting/tree/build/States) 
5. 在Node后端的ios下，补上遗漏的`--jitless`flag

## [1.4.0-rc.2] - 2022-09-28
1. 全平台支持了Node.js（也就是新增了Android和iOS的支持）。upm包现在默认全使用Node.js Backend了。
2. 为了让Node.js功能使用起来更方便，也同时解决WebGL版本在微信小游戏的问题，加上ES Module是JS生态的未来。从本版本开始，添加全局变量`CS` 和 `puer`，对应原本的`require('csharp')`和`require('puerts')`。PuerTS的`require`不再建议使用，原有的使用全局require的地方请改成`global.CS`、`global.puer`、`import 'xxx'`，抑或是`puerts.require`。PuerTS的**全局require**将考虑在1.5版本删除。
3. 添加 `JsEnv.Backend` 并加入了一些GC API. `LowMemoryNotification` 也移进去了。
4. 重构 `NodeRunner`
5. `ExecuteModule`处理多级依赖的问题修复。
6. GeneralSetterManager/GeneralGetterManager优化 #688
7. 修复了在inspector下打断点+`setInterval`会引起crash的bug #707
8. 支持一个JsEnv连接多个inspector，hotreload也能和inspector同时使用了 #841
9. 去掉了Node.js的`--no-browser-globals`选项
10. 修复ESM加载时循环依赖会引起崩溃的问题
11. 修复ESM使用相对路径加载依赖时报错的问题
12. 添加了模块加载时的import.meta.url路径
13. 修复生成可空类型时，dts报错的问题

## [1.4.0-preview.6] - 2022-07-25
1. 支持同时连接多个inspector调试端
2. 修复unity2021.3.4+ inspector崩溃的问题
3. fix #708
4. unity2018- 禁用generic wrapper

## [1.4.0-preview.5] - 2022-07-08
1. android、ios平台的v8降到8.4以规避 #908
2. 修复 #907

## [1.4.0-preview.3] - 2022-07-08
1. 合入1.3.5的改动
2. 修复 #899

## [1.4.0-preview.1] - 2022-06-07
1. 支持apple silicon芯片 #591
2. 升级默认v8到9.4版本，nodejs到16版本
3. 所有属性改为configurable #667
4. 添加`require('puerts').getLastException`接口 #629

## [1.3.9] - 2022-09-30
1. 修复了一个多JsEnv同时运行时，报`undefined is not a function` 或者 `cannot read property of undefined`等错的问题
10. 修复ESM加载时循环依赖会引起崩溃的问题
11. 修复ESM使用相对路径加载依赖时报错的问题
13. 修复生成可空类型时，dts报错的问题
12. 添加了模块加载时的import.meta.url路径

## [1.3.8] - 2022-08-31
1. fix: 优化JSObject的内存占用 #947
1. fix: field赋值时没有NativeObject类型检查的问题 #954
1. fix: ILCPP模式下容易出现`task.GetAwaiter(...).OnCompleted is not a function`的问题 #966
2. optimize: 禁用构造函数设置为Lazy
2. optimize: Editor下运行模式默认不打开反射extension功能

## [1.3.7] - 2022-07-28
1. 1.3版本改为默认不开启泛型类的泛型式生成 #937 #918
2. fix: 生成BlittableCopy时报参数数量不匹配的错 #938
3. fix: MJSImporter在2018下会出警告的问题

## [1.3.6] - 2022-07-13
1. fix: UnityMenu.cs传参错误
2. fix: 带约束的泛型类wrapper生成错误

## [1.3.5] - 2022-07-06
1. fix: 生成代码时出现重复key的问题: #657
1. fix: 不能生成带Enum泛型参数的generic类型 #856
1. fix: 生成delegate时没有过滤掉带指针类型的: #857
1. fix: 生成的dts里，interface的扩展函数返回值不对: #857
1. fix: 不再生成enum的扩展函数 #857
1. fix: C#调用JS时如果带有ArrayBuffer参数，某些顺序可能抛错. #853
1. feature: 支持不带约束的泛型函数调用（有限度的）: #819
1. feature: 泛型类的wrapper文件现在可以使用泛型，而不再是一种泛型参数一个文件. #816
1. feature: TypedValue在调用时，现在可以直接传递给对应类型的参数. #833
1. 优化: 新增了一个可重用的原子github action，用于下载backend文件

## [1.3.4] - 2022-05-18
1. dts中的csharp模块现在和node.js一样使用`export = `导出 #750
2. 修复生成扩展函数时，忽略了路径带Editor的Assembly的内容 #735
3. 添加执行内置脚本时的Try Catch，并且这个时候会自动Destroy创建出来的Isolate 
4. Debug版本的Plugin现在全局会有手动gc函数（正常情况还是建议使用JsEnv.LowMemoryNotification）

## [1.3.3] - 2022-04-17
1. 修复event成员没有成功转为Lazy的问题 #739
2. 修复2021下某些in成员在生成代码里被写成了ref的问题 #758
3. 修复op_Implicit无法调用的问题 #767

## [1.3.2] - 2022-04-06
1. 修复UPM安装时安卓会识别到iOS库的问题
2. 修复旧有filter无效的问题
3. 主仓库加上了asmdef

## [1.3.0] - 2022-04-05
0. 终于支持UPM！
1. 重排了整体目录结构，使puerts符合unity package的结构标准。
2. 重构了Generator代码结构，分成几个小文件（本人比较喜欢）
3. 将libversion重命名为了apilevel。
4. 重构JSFunction Invoke的机制，fix #681 。
5. 去掉了一些deprecated的v8接口调用，适配8.4以后的版本。
6. 新增懒绑定模式：
    在filter中return false的成员，以前会在TypeRegister时被反射，并在后续代码中依然能被调用
    新的版本里，PuerTS继续兼容了这种调用。但这类成员的反射时机不再是TypeRegister阶段，而是在该成员被首次使用时。
 7. filter的新写法
     为了适配新增的懒绑定模式，filter除了return false，现在还增加了返回BindingMode的模式，可选值：`FastBinding`(即会生成static wrapper)、`LazyBinding`(前面提到的首次调用时反射)、`DontBinding`(完全不允许JS调用)。例子可以查看仓库中 U2018Compatible.cs
