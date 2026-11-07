# 04 Mojo 与 WebUI：chrome://velo-diagnostics/

> 阶段 4 学习产物。目标：搞清 Content embedder 里如何注册一个 WebUI（`chrome://` 页面）、如何用 Mojo 在页面与浏览器进程之间双向通信，以及 WebUI 资源是怎么构建和加载的。
> 参考实现：`content/browser/process_internals/`、`content/browser/resources/process/`、`ui/webui/`。

## 0. 结论速览

1. **WebUI = 配置 + 控制器 + 数据源**：`WebUIConfigMap::AddWebUIConfig` → `WebUIConfig` → `WebUIController` → `WebUIDataSource`。
2. **Mojo 接口用 `.mojom` 定义**，C++ 绑定给浏览器，TypeScript 绑定给页面（`webui_module_path`）。
3. **接口注册**：`WebUIBrowserInterfaceBrokerRegistry::GetTrustedRegistry().ForWebUI<Controller>().Add<Interface>()`。
4. **资源用 `build_webui` 构建**：TypeScript + HTML → 生成 `velo_diagnostics_resources.pak` + `grit/*.h` + `*_map.h`。
5. **运行时还必须打包两份公共资源**：`webui_resources.pak`（`chrome://resources/js/...`）和 `mojo_bindings_resources.pak`（`chrome://resources/mojo/...`），否则页面 JS 导入失败、Mojo 调用不会发生。
6. **两个方向都验证了**：页面 → 浏览器（GetSnapshot/Ping/Subscribe），浏览器 → 页面（Observer.OnEvent）。

## 1. WebUI 注册链路

```
WebUIConfigMap::GetInstance().AddWebUIConfig(VeloDiagnosticsUIConfig)
  └─ VeloDiagnosticsUIConfig : DefaultWebUIConfig<VeloDiagnosticsUI>
       scheme = "chrome", host = "velo-diagnostics"
       └─ CreateWebUIController() -> VeloDiagnosticsUI
            └─ content::WebUIDataSource::CreateAndAdd(context, "velo-diagnostics")
                 ├─ AddResourcePaths(kVeloDiagnosticsResources)
                 └─ SetDefaultResource(IDR_VELO_DIAGNOSTICS_DIAGNOSTICS_HTML)
```

注册时机在 `VeloBrowserMainParts::PreMainMessageLoopRun()`，必须早于 WebContents 导航。

代码：`android/velo_browser_main_parts.cc`、`browser/webui/velo_diagnostics_ui.cc`。

## 2. Mojo 接口与 binder

`mojom/diagnostics.mojom`：

```mojom
module velo.mojom;

interface DiagnosticsObserver {
  OnEvent(string type, string payload);   // 浏览器 -> 页面
};

interface Diagnostics {
  GetSnapshot() => (string json);         // 页面 -> 浏览器
  Ping(string message) => (string reply);
  Subscribe(pending_remote<DiagnosticsObserver> observer);
};
```

注册：

```cpp
content::WebUIBrowserInterfaceBrokerRegistry::GetTrustedRegistry()
    .ForWebUI<VeloDiagnosticsUI>()
    .Add<mojom::Diagnostics>();
```

- `ForWebUI<T>` 依赖 `T::kWebUIControllerType`（`WEB_UI_CONTROLLER_TYPE_DECL/IMPL`）。
- 有注册时，`WebUIImpl::SetUpMojoInterfaceBroker()` 会对该帧调用
  `EnableMojoJsBindingsWithBroker()`，页面才有 `mojo.bindInterface` 能力。

浏览器实现：`VeloDiagnosticsImpl : public mojom::Diagnostics`，用 `mojo::Receiver` 接收、`mojo::Remote<DiagnosticsObserver>` 推送。

## 3. 资源构建（build_webui）

`browser/resources/diagnostics/BUILD.gn`：

```gn
build_webui("build") {
  grd_prefix = "velo_diagnostics"
  static_files = [ "diagnostics.html" ]
  ts_files = [ "diagnostics.ts" ]
  mojo_files_deps = [ "//velo/mojom:diagnostics_ts__generator" ]
  mojo_files = [ "$root_gen_dir/velo/mojom/diagnostics.mojom-webui.ts" ]
  ts_deps = [
    "//ui/webui/resources/js:build_ts",
    "//ui/webui/resources/mojo:build_ts",
  ]
  webui_context_type = "trusted"
  grit_output_dir = "$root_gen_dir/velo"
}
```

产出：

- `<gen>/velo/grit/velo_diagnostics_resources.h`
- `<gen>/velo/grit/velo_diagnostics_resources_map.{h,cc}`
- `<gen>/velo/velo_diagnostics_resources.pak`

注意：`build_webui` 暴露的依赖目标是 **`:resources`**（不是 `:build`）。

## 4. 必须打包的 pak

WebUI 页面本身只提供 HTML/JS，但它 import 的公共模块在 `chrome://resources/` 下：

```
chrome://resources/mojo/mojo/public/js/bindings.js   -> mojo_bindings_resources.pak
chrome://resources/js/...                             -> webui_resources.pak
```

所以 `velo.pak`（数据 pak）必须包含：

- `mojo/public/js/mojo_bindings_resources.pak`
- `ui/webui/resources/webui_resources.pak`
- `velo/velo_diagnostics_resources.pak`
- 以及原有的 content/blink/ui/net 数据资源

漏了前两个时，页面的模块导入失败，**`Subscribe/GetSnapshot/Ping` 一次都不会发生**（且不一定有明显报错）。

## 5. 运行时数据流

```
页面 diagnostics.ts
  ├─ Diagnostics.getRemote()
  ├─ handler.getSnapshot() ─┐
  ├─ handler.ping(...)      ├─ Mojo ─> VeloDiagnosticsImpl
  └─ handler.subscribe(observer) ─┘
                                   └─ observer_->OnEvent("diagnostics.ready")
                                          └─ 页面 Observer.onEvent()
                                               └─ 再 handler.ping("event:...")
```

真机日志（`adb logcat`）：

```
DidFinishNavigation url=chrome://velo-diagnostics/ committed=1 error=0
diagnostics Subscribe
diagnostics GetSnapshot
diagnostics Ping: hello from webui
diagnostics Ping: event:diagnostics.ready   ← browser -> page -> browser 往返
```

## 6. 代码位置速查

| 文件 | 作用 |
|---|---|
| `mojom/diagnostics.mojom` | Mojo 接口定义 |
| `mojom/BUILD.gn` | C++ + WebUI TS 绑定生成 |
| `browser/resources/diagnostics/BUILD.gn` | `build_webui` 资源构建 |
| `browser/resources/diagnostics/diagnostics.{html,ts}` | 页面 |
| `browser/webui/velo_diagnostics_ui.{h,cc}` | WebUIConfig/Controller + Mojo 实现 |
| `android/velo_browser_main_parts.cc` | 注册 config 与接口 binder |
| `BUILD.gn` | 打包 diagnostics/webui/mojo pak |

## 7. 踩坑

1. **`build_webui` 目标是 `:resources`**，不是 `:build`，否则 GN 报 "Unresolved dependencies"。
2. **新 grd 必须在 `tools/gritsettings/resource_ids.spec` 里分配起始 ID**（Chromium 侧改动）：
   ```json
   "<(SHARED_INTERMEDIATE_DIR)/velo/browser/resources/diagnostics/resources.grd": {
     "META": {"sizes": {"includes": [20]}}, "includes": [10140],
   },
   ```
3. **漏打 `webui_resources.pak` / `mojo_bindings_resources.pak`**：页面静默不工作。
4. **`VeloDiagnosticsImpl` 不要放匿名 namespace**：头文件前置声明是 `velo::VeloDiagnosticsImpl`，放匿名 namespace 会导致 `unique_ptr` 类型不匹配/歧义。

## 8. 验收对照

| 计划验收项 | 结果 |
|---|---|
| 解释 WebUIConfig→Controller→DataSource→Mojo 链路 | 见第 1、2 节 |
| 打开 `chrome://velo-diagnostics/` 看到页面 | `committed=1`，资源加载成功 |
| 页面调用 native 命令 | `GetSnapshot` / `Ping` 日志 |
| native 推事件到页面 | `Ping: event:diagnostics.ready` 证明往返 |
| 与 EventDispatcher 的关系 | Mojo 是 WebUI 通道；EventDispatcher 仍是 Java 通道 |

## 9. 下一步（阶段 4 之后的基建）

- **日志系统**：native/Java 日志落到本地文件，后续压缩上传服务器。
- **目录重构 + 删除 demo 代码**：`browser/` 拆分、移除硬编码 URL（目前启动页是诊断页）、移除 `simulateBackgroundEvent` 等。
- **堆栈符号化脚本**：把 logcat/tombstone 的地址还原成函数名。

## 10. 定位说明（重要）

本 WebUI 是**技术验证（spike）**，只用于学习 `WebUIConfig/WebUIController/WebUIDataSource/Mojo` 这条链路，**不进入最终产品**。

最终的错误日志上传入口是 **Android 原生界面**：一个"上传日志"按钮，点击后通过 **JNI** 调用 Velo 的 native 日志上传模块。因此本阶段的代码保留在 `feat/mojo-webui` 分支，**不合并到 `main`**。
