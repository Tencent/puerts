# puerts for unreal

puerts方案的Unreal版本

## 特点

* 无需胶水代码的生成即可访问任意蓝图接口

* 非蓝图类可以通过生成代码静态Binding访问，而蓝图接口也能通过静态Binding提升性能

* 支持TypeScript类继承一个UClass，并支持override其父类的函数

## 特性列表

* UClass，UStruct的构造

* UProperty的访问

* UFunction的访问

* 扩展方法

* UEnum的使用

* 容器（TArray，TMap，TSet）

* 蓝图动态加载和带类型检查的访问

* 一个TypeScript函数映射到DynamicDelegate，MuticastDynamicDelegate

* TypeScript类继承UClass，并支持override其父类的一些函数

    
## 性能

### 基于反射的Binding

(数值单位：百万次每秒)

|              | 无参数无返回值函数 | 无参数有int返回值函数 | int参数int返回值函数 | 字符串参数int返回值函数  |
| ------------ | ------------------ | --------------------- | -------------------- | ------------------------ |
| iPhone XR    | 3.68               | 3.27                  | 2.86                 | 0.67                     |
| huawei p30   | 2.41               | 1.75                  | 1.51                 | 0.34                     |

### 基于静态代码的Binding

待测试

## Wasm 平台支持（UE 5.9+）

UE 5.9+ 的 Wasm 平台默认启用以下三个脚本后端（不包含 V8 与 Python，测试工程通过 `PUERTS_TEST_WITH_V8` / `PUERTS_TEST_WITH_PYTHON` 宏自动隔离）：

- **`PapiWasm`**（`FPapiBackendWasm::Create`）：纯宿主 JS 后端（对标 Unity WebGL 后端），每个 `FScriptEnv` 运行在独立的浏览器 Web Worker 原生 JS 虚拟机（V8 / JavaScriptCore / SpiderMonkey）上，通过 `SharedArrayBuffer` 与 UE GameThread 同步互调，直接享受浏览器原生 JIT 性能与 Chrome DevTools 原生断点、CPU FlameChart 及 Heap Snapshot 调试分析体验。
- **`PapiQuickjs`**（`FPapiBackendQuickjs::Create`）：Wasm 内嵌 QuickJS 后端。
- **`PapiLua`**（`FPapiBackendLua::Create`）：Wasm 内嵌 Lua 后端。

在 C++ 中使用浏览器原生 JIT 后端创建脚本环境：

```cpp
#include "ScriptEnv.h"
#include "PapiBackendWasm.h"

auto JsEnv = MakeUnique<puerts::FScriptEnv>(&puerts::FPapiBackendWasm::Create);
```

### 前置准备

1. 安装带 Wasm 平台组件的 UE 5.9+ 引擎。
2. 安装并激活对应版本的 Emscripten SDK（UE 5.9 要求 `emsdk 6.0.10`），设置环境变量 `WASM_EMSDK_ROOT` 指向 emsdk 根目录。
3. 可通过 Turnkey 校验工具链是否就绪：

```powershell
& "$Engine\Engine\Build\BatchFiles\RunUAT.bat" Turnkey -command=VerifySdk -platform=Wasm -unattended
```

### 打包 Wasm 测试包

在 PowerShell 中执行以下打包命令（按需替换引擎路径、项目路径与输出目录）：

```powershell
$Engine = 'D:\Program Files\Epic Games\UE_5.9'
$ProjectDir = (Resolve-Path '.\unreal\TestProject').Path
$OutDir = Join-Path $ProjectDir 'Saved\WasmPackage'
$env:WASM_EMSDK_ROOT = 'E:\repos\emsdk'

& "$Engine\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun `
  "-project=$ProjectDir\PuertsTest.uproject" `
  -platform=Wasm -clientconfig=Development '-ubtargs=-WasmAutomationTests' `
  '-map=/Engine/Maps/Entry' '-AdditionalCookerOptions=-EnablePlugins=Cascade' `
  -build -cook -stage -pak -iostore -package -archive `
  "-archivedirectory=$OutDir" `
  -unattended -utf8output
```

说明：
- 若只需导出普通运行包而不包含自动化测试，可去掉 `'-ubtargs=-WasmAutomationTests'`。
- `-AdditionalCookerOptions=-EnablePlugins=Cascade` 仅为 Cooker 提供 `fx.GPUSimulationTextureSizeX/Y` 控制台变量，避免在 `.uproject` 中启用 `Cascade` 传递引入 `PythonScriptPlugin` 影响 Editor 测试。
- 打包完成后，静态站点产物位于 `$OutDir`（如 `Saved\WasmPackage`），调试符号分离至 `$OutDir-Debug`。

可选：运行引擎自带的静态产物检查脚本，确认产物完整无误（预期输出 `all passed`）：

```powershell
& "$Engine\Engine\Binaries\ThirdParty\Python3\3.13\Win64\python.exe" -I `
  "$Engine\Engine\Platforms\Wasm\Build\Tools\deploy\check_stage.py" "$OutDir"
```

### 运行 Wasm 包

Wasm 运行依赖 `SharedArrayBuffer`，本地 HTTP 服务必须返回 COOP/COEP 响应头，不能直接通过 `file://` 打开 `index.html`。请使用 UE 自带的 `serve.py` 启动本地服务：

```powershell
& "$Engine\Engine\Binaries\ThirdParty\Python3\3.13\Win64\python.exe" -I `
  "$Engine\Engine\Platforms\Wasm\Build\Tools\web\serve.py" `
  --root "$OutDir" --port 8900
```

使用支持 WebGPU 的 Chrome 或 Edge 访问：
- 普通启动（加载空地图）：
  `http://127.0.0.1:8900/index.html`
- 自动执行全部 Wasm 自动化测试（PapiWasm + QuickJS + Lua）：
  `http://127.0.0.1:8900/index.html?args=%22-ExecCmds%3DAutomation%20RunTests%20Puerts.Functional%3B%20Quit%22%20-TestExit%3D%22Automation%20Test%20Queue%20Empty%22%20-log`

如需仅执行单个后端测试，可将 URL 中的 `Puerts.Functional` 替换为 `Puerts.Functional.Wasm`、`Puerts.Functional.Quickjs` 或 `Puerts.Functional.Lua`。

### 查看运行日志与测试结果

打开页面后按 `F12` 切换到开发者工具的 **Console** 面板查看 UE 实时日志（在 **Sources** / **Performance** / **Memory** 面板中可直接对 `PuerTS-PapiWasm-*` Worker 下的业务脚本打断点、采集 JIT CPU 火焰图与 JS 堆快照）。

注意：`RunTests.ps1` 末尾输出的 `succeeded=... warnings=... failed=... notRun=...` 是脚本读取报告文件后自行汇总打印的，浏览器 Console 中不会出现该行。请直接检索以下 UE 原生日志关键词：

- `Found 45 automation tests`：查看发现的测试用例总数（PapiWasm 19 项 + QuickJS 19 项 + Lua 7 项）
- `Test Completed. Result=`：逐条查看每个用例的结果（`Result={Success}` 表示通过，`Result={Fail}` 表示失败）
- `TEST COMPLETE. EXIT CODE:` / `HARNESS EXIT`：查看整体退出码（全部通过为 `0`，存在失败为 `-1`）

