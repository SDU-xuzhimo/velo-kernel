# 01 Android Embedder：Content 启动链路

> 阶段 1 学习产物。目标：搞清楚「Android Activity 启动 → 拉起 Chromium Browser 进程 → 显示一个网页」这条链路经过哪些进程、线程、类。
> 参考实现：`content_shell_apk`（Chromium 官方最小 embedder + 冒烟测试）。

## 0. 结论速览

1. **一个 APK、多进程**：`content` 编译成 `.so` 打进 APK；Browser 进程就是主进程，Renderer/GPU/Utility 由 APK 内声明的 `SandboxedProcessService` / `PrivilegedProcessService` 作为独立进程拉起。
2. **WebContents 由 native 主导创建**：C++ 先建 `WebContents`/`Shell`，再通过 `@CalledByNative` 回调 Java 建视图。C++ 是「家」，Java 是「壳」。
3. **Browser 主线程 == Android UI 线程**：`ContentMain`/`BrowserMainParts` 都跑在 UI 线程上，`startBrowserProcessesAsync` 必须在 UI 线程调用。
4. 显示网页要「三件套」：`WebContents`（内容）+ `ContentView`（FrameLayout）+ `ContentViewRenderView`（SurfaceView）。

## 1. 进程模型

来自 `content/shell/android/shell_apk/AndroidManifest.xml.jinja2`：

```
velo.apk
├── 主进程 com.chromium.velo                        ← Browser Process
├── :sandboxed_process0..39   (isolatedProcess)      ← Renderer（40 个）
│      SandboxedProcessService0..39
├── :privileged_process0..4                         ← GPU / Utility（5 个）
│      PrivilegedProcessService0..4
└── zygotePreloadName → 预加载 native 库
```

区分浏览器/子进程：`ContentShellApplication.attachBaseContext()` 里
`ContextUtils.getProcessName().contains(":")` —— 带冒号就是子进程。

## 2. 启动时序

```
[Java / UI 线程]                          [C++ / Browser 进程(UI 线程)]

VeloApplication.attachBaseContext()
  └ LibraryLoader.setLibraryProcessType(BROWSER|CHILD)

VeloActivity.onCreate()
  1) initCommandLine()              (必须在 loadLibrary 之前)
  2) LibraryLoader.ensureInitialized()
        └ System.loadLibrary("libvelo.so")
              └ JNI_OnLoad(velo_library_loader.cc)
                   ├ base::android::InitVM(vm)
                   └ SetNativeInitializationHook(...)
                       └ content::android::OnJNIOnLoadInit()
                            └ SetLibraryLoadedHook(content::LibraryLoaded)
                       └ content::SetContentMainDelegate(new VeloMainDelegate())
              └ (加载完成后) content::LibraryLoaded()
                   ├ SetProcessType(PROCESS_BROWSER)
                   ├ InitLogging
                   ├ InitializeICU
                   └ RegisterURLSchemes
  3) BrowserStartupController.startBrowserProcessesAsync(PROCESS_BROWSER, cb)
        └ JNI ContentMain.start(startMinimalBrowser)
              └ content_main_android.cc: StartContentMain()
                   └ RunContentProcess(params, ContentMainRunner::Create())
                        └ ContentMainRunner::Initialize()/Run()
                             └ VeloMainDelegate (ContentMainDelegate):
                                  CreateContentClient()          → VeloContentClient
                                  CreateContentBrowserClient()   → VeloContentBrowserClient
                                  BasicStartupComplete()
                                  PreSandboxStartup()
                                  PostEarlyInitialization()
                                  PreBrowserMain()
                                  RunProcess()   [Android: 建 BrowserMainRunner 并 Initialize]
                                       └ VeloContentBrowserClient::CreateBrowserMainParts()
                                            └ VeloBrowserMainParts (BrowserMainParts 生命周期):
                                                 PreEarlyInitialization()
                                                 PreCreateThreads()
                                                 PostCreateThreads()
                                                 PreMainMessageLoopRun()
                                                    ├ InitializeBrowserContexts()
                                                    ├ Shell::Initialize()
                                                    └ InitializeMessageLoopContext()
                                                         └ Shell::CreateNewWindow()
                                                              ├ WebContents::Create(...)
                                                              ├ Shell::CreateShell(...)
                                                              │    └ platform::CreatePlatformWindow
                                                              │         └ CreateShellView(shell)
                                                              │              └ Java ShellManager.createShell(nativeShellPtr)
                                                              │                   └ 回到 Java inflate Shell 视图
                                                              └ platform::SetContents(shell)
                                                                   └ Java Shell.initFromNativeTabContents(WebContents)
                                                                        ├ ContentView.createContentView(ctx, wc)
                                                                        ├ wc.setDelegates(...)
                                                                        └ ContentViewRenderView.setCurrentWebContents(wc)
  4) cb.onSuccess()  ← 异步回调
        └ finishInitialization()
             └ ShellManager.launchShell(url)
                  └ JNI ShellManager.launchShell(url)
                       └ Shell::CreateNewWindow(url) → LoadURL(url)
```

> 细节：native 在 `PreMainMessageLoopRun` 里已经用 startup URL 建了第一个 Shell；Java 收到 `onSuccess` 后再 `launchShell(intent url)` 建「真正要显示的」Shell，并替换掉前一个。所以实际会有一次窗口替换。

## 3. 关键类与函数（源码清单）

| # | 文件 | 关键类/函数 | 作用 |
|---|---|---|---|
| 1 | `content/shell/android/shell_apk/src/.../ContentShellActivity.java` | `onCreate` / `finishInitialization` / `initializationFailed` | 4 步接线：initCommandLine → ensureInitialized → startBrowserProcessesAsync → onSuccess 建窗口 |
| 2 | `content/shell/android/shell_apk/src/.../ContentShellApplication.java` | `attachBaseContext` | 判进程类型、设 `LibraryProcessType` |
| 3 | `content/shell/android/java/src/.../Shell.java` | `initialize` / `initFromNativeTabContents` / `@NativeMethods closeShell` | 三件套挂载；native 指针与视图绑定 |
| 4 | `content/shell/android/java/src/.../ShellManager.java` | `setWindow` / `launchShell` / `@CalledByNative createShell` | ContentViewRenderView 容器；native↔Java 桥 |
| 5 | `content/app/android/content_main_android.cc` | `StartContentMain` / `SetContentMainDelegate` / `JNI_ContentMain_Start` | native 入口，ContentMainRunner 启动点 |
| 6 | `content/shell/android/shell_library_loader.cc` | `JNI_OnLoad` / `NativeInitializationHook` | 库加载入口：InitVM + 设 hook + SetContentMainDelegate |
| 7 | `content/app/android/content_jni_onload.cc` | `OnJNIOnLoadInit` | 设 `LibraryLoaded` hook |
| 8 | `content/app/android/library_loader_hooks.cc` | `content::LibraryLoaded` | 日志/ICU/URL schemes 初始化 |
| 9 | `content/shell/app/shell_main_delegate.cc` | `ShellMainDelegate`（`CreateContentClient`/`CreateContentBrowserClient`/`RunProcess`/`InitializeResourceBundle`） | ContentMainDelegate 实现 |
| 10 | `content/shell/browser/shell_content_browser_client.cc` | `ShellContentBrowserClient::CreateBrowserMainParts` | ContentBrowserClient 实现，产出 BrowserMainParts |
| 11 | `content/shell/browser/shell_browser_main_parts.cc` | `ShellBrowserMainParts::PreMainMessageLoopRun` / `InitializeMessageLoopContext` | BrowserMainParts 生命周期；建第一个 Shell |
| 12 | `content/shell/browser/shell.cc` | `Shell::CreateNewWindow` / `CreateShell` / `LoadURL` | WebContents 的持有者 |
| 13 | `content/shell/browser/shell_platform_delegate_android.cc` | `CreatePlatformWindow` / `SetContents` | native↔Java（createShell / initFromNativeTabContents） |
| 14 | `content/shell/android/shell_manager.cc` | `JNI_ShellManager_Init` / `LaunchShell` / `CreateShellView` | ShellManager 的 native 侧 |
| 15 | `content/shell/android/shell_apk/AndroidManifest.xml.jinja2` | — | 子进程服务声明（Sandboxed/Privileged） |
| 16 | `content/shell/android/BUILD.gn` | `shared_library_with_jni` / `android_library` / `android_apk` | 构建结构模板 |
| 17 | `content/public/android/.../BrowserStartupController.java` | `startBrowserProcessesAsync` | Java 侧触发 native 启动 |
| 18 | `content/public/app/content_main_runner.h` | `ContentMainRunner`（Initialize/Run/Shutdown） | content 初始化/运行/关闭 |

## 4. 线程模型

- **Browser 主线程 = Android UI 线程**：`VeloActivity`、`BrowserStartupController`、`ContentMainRunner`、`BrowserMainParts`、`Shell::CreateNewWindow` 全在这条线程上。
- `startBrowserProcessesAsync` 有 `ThreadUtils.assertOnUiThread()` 约束。
- 网络/文件等重活由 `BrowserThread` 的其它线程 + `ThreadPool` 承担；我们阶段 3 再接 NetworkService 时再展开。
- **对 velo 的映射**：`VeloRuntime` 应跑在 Browser 进程的 UI 线程（或显式指定一个 `SequencedTaskRunner`）；Java 回调必须回到 UI 线程。

## 5. 对 velo 的映射（我们要抄什么）

在 velo 里，把 content_shell 的名字换成 velo，最小集合：

```
velo/
├── android/
│   ├── velo_library_loader.cc          # JNI_OnLoad + SetContentMainDelegate(VeloMainDelegate)
│   ├── velo_main_delegate.{h,cc}       # ContentMainDelegate
│   ├── velo_content_browser_client.{h,cc}  # ContentBrowserClient → CreateBrowserMainParts
│   ├── velo_browser_main_parts.{h,cc}      # BrowserMainParts → 建 WebContents
│   ├── AndroidManifest.xml             # + 子进程服务
│   └── java/.../VeloActivity.java      # 4 步接线（照 ContentShellActivity）
│   └── java/.../VeloApplication.java   # attachBaseContext（照 ContentShellApplication）
```

关键差异：
- 我们用 `VeloRuntime` 作为业务入口，它由 `VeloBrowserMainParts`（或 Activity onSuccess 之后）启动，跑在 Browser 进程 UI 线程。
- 最小版先不照抄 `Shell`/`ShellManager` 的全部 UI，只保留「一个 WebContents + ContentView + ContentViewRenderView」。
- `libvelo.so` 要链接 `//content`（`//content/shell` 是 testonly，不能直接依赖，要自己写 delegate 那三个类）。

## 6. 验收问题（阶段 1 要能回答）

1. **这条链路经过哪些进程和线程？**
   Browser 进程（UI 线程）跑 ContentMain/BrowserMainParts；渲染在 `:sandboxed_process0`（Renderer）；合成在 `:privileged_process0`（GPU）。
2. **关键类、关键函数分别在哪？**
   见 §3 清单：native 入口 `StartContentMain`（content_main_android.cc），delegate 三件套（VeloMainDelegate / VeloContentBrowserClient / VeloBrowserMainParts），Java 接线（VeloActivity / VeloApplication）。
3. **这个子系统在真实 Chrome 里怎么用？我们 embedder 缺了什么？**
   Chrome 用同样的 ContentMain/BrowserMainParts，但多出 Profile、Sync、UI 框架、Metrics、Crashpad 等；content_shell 是最小实现，velo 抄它即是「够用的最小集」。
