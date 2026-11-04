# 02 JNI 与线程模型

> 阶段 2 学习产物。目标：搞清楚「Java 怎么调 C++、C++ 怎么回调 Java、每个方法跑在哪个线程」，并把线程纪律、生命周期、可观测性写成代码约束。
> 参考实现：`velo/android/velo_jni.cc`、`velo/android/java/src/org/chromium/velo/VeloRuntime.java`。

## 0. 结论速览

1. **两个方向**：Java→C++ 是**命令**（同步、Java 主动）；C++→Java 是**事件**（异步、C++ 主动）。JNI 是两个方向的传输层。
2. **JNI Zero 生成/注册**：`@NativeMethods` → `gen/jni_headers/velo/velo_jni/VeloRuntime_jni.h`；`DEFINE_JNI(VeloRuntime)` 提供注册桩，`JNI_OnLoad` 时由 content/jni_zero 完成注册。
3. **线程契约**：`VeloBridge::NotifyJava()` 是**唯一**接触 Java 对象的函数，只允许在 UI 线程执行；core 事件若来自其它线程，先 `PostTask` 回 UI。
4. **生命周期**：`WeakPtrFactory` 保证 `destroy()` 之后已投递的回调变成空操作，不会碰已释放对象。
5. **Trace**：`TRACE_EVENT` 的 category 必须是 **已注册**的（用 `"toplevel"`；自定义 `"velo"` 会触发 Perfetto 的编译期 "unknown category" 报错）。

## 1. 三层结构

```
┌─────────────────────────────────────────────────────────────┐
│ Java / UI 线程                                               │
│   VeloActivity  ──  VeloRuntime(门面)  ──  EventListener      │
│        │                 │ @NativeMethods / @CalledByNative  │
└────────┼─────────────────┼───────────────────────────────────┘
         │ JNI Zero        │ JNI Zero
┌────────▼─────────────────▼───────────────────────────────────┐
│ velo::android（JNI 桥）  VeloBridge : EventSink               │
│   ├─ 持有 unique_ptr<VeloRuntime>                             │
│   ├─ 持有 ScopedJavaGlobalRef<jobject>（Java 对象）           │
│   ├─ ui_task_runner_ = content::GetUIThreadTaskRunner({})     │
│   └─ NotifyJava(): 只在 UI 线程调 Java                        │
└────────┬─────────────────────────────────────────────────────┘
         │ EventSink 抽象（纯 C++）
┌────────▼─────────────────────────────────────────────────────┐
│ velo::core（平台无关）  VeloRuntime + EventDispatcher         │
└──────────────────────────────────────────────────────────────┘
```

## 2. JNI Zero：生成与注册

### 2.1 生成什么

```gn
# velo/BUILD.gn
generate_jni("velo_jni") {
  sources = [
    "android/java/src/org/chromium/velo/VeloActivity.java",
    "android/java/src/org/chromium/velo/VeloRuntime.java",
  ]
}
```

对 `VeloRuntime.java` 里的 `@NativeMethods interface Natives`，生成：

- C++ 声明：`out/velo-release/gen/jni_headers/velo/velo_jni/VeloRuntime_jni.h`
  - `static jlong JNI_VeloRuntime_Create(JNIEnv*, const JavaRef<jobject>&);` 等
  - 类名/命名空间来自 `@JNINamespace("velo")` + 类名 `VeloRuntime` → `JNI_VeloRuntime_<Method>`。
- Java 代理：`VeloRuntimeJni.get().create(...)` 最终走到 `nativeCreate(...)`，由 VM 绑定到上面的 C++ 函数。

### 2.2 怎么注册

```cpp
// velo/android/velo_jni.cc 末尾
DEFINE_JNI(VeloRuntime)
```

- `DEFINE_JNI(VeloRuntime)` 生成该类的注册桩。
- `libvelo` 是 `shared_library_with_jni`，并且 `srcjar_deps = [ ":libvelo__jni_registration" ]`，把注册代码打进 `JNI_OnLoad` 链路。
- `JNI_OnLoad`（`velo/android/velo_jni_onload.cc:27`）里 `base::android::InitVM(vm)` + `content::android::OnJNIOnLoadInit()`，之后 jni_zero 会调用到所有 `DEFINE_JNI` 的注册桩。
- `BUILD.gn` 里两个开关：
  - `remove_uncalled_jni = true`：丢掉 libvelo 里没被调用的 base JNI 注册（Velo dex 没带这些 Java 类）。
  - `add_stubs_for_missing_jni = true`：为 content 引用但 libvelo 未链接的 JNI 生成空桩（feature maps / variations / WebXR）。

## 3. 线程模型

### 3.1 命令方向（Java → C++）

在 **UI 线程**调用，JNI 函数里直接同步执行 core 逻辑并返回：

```
Java start() → VeloRuntimeJni.start(handle) → JNI_VeloRuntime_Start
  → VeloRuntime::Start() → Dispatch("started") → VeloBridge::OnEvent   （仍在 UI 线程）
```

### 3.2 事件方向（C++ → Java）

core 事件可能来自任意线程（以后是 net / WebRTC signaling / audio）。`OnEvent` 统一处理：

```
任意线程: VeloRuntime::Start()/网络回调/...
  → EventDispatcher::Dispatch(type, payload)
  → VeloBridge::OnEvent
       ├─ 已在 UI 线程 → NotifyJava()                     （同步，保持时序）
       └─ 不在 UI 线程 → ui_task_runner_->PostTask(...) → NotifyJava()（切回 UI）
  → Java_VeloRuntime_onEvent → VeloRuntime.onEvent → EventListener.onEvent
```

关键约束（`velo_jni.cc:68`、`:96`）：

- `NotifyJava()` 是**唯一**触碰 `Java_*` 和 `java_runtime_` 的地方。
- `OnEvent()` 用 `ui_task_runner_->RunsTasksInCurrentSequence()` 判断是否已在 UI 线程。
- 跨线程时用 `base::BindOnce(&VeloBridge::NotifyJava, weak_ptr, ...)` 投递；字符串按值拷贝，避免悬空引用。

### 3.3 为什么必须是 UI 线程

- Chromium Browser 进程里 `WebContents` / `RenderWidgetHostView` / `ContentView` / 导航都要求 `BrowserThread::UI`，大量 `DCHECK`。
- Android View / `@CalledByNative` 回调属于主线程；跨线程直接调 Java 会竞态。
- `JNIEnv*` 线程私有，统一在 UI 线程可避免频繁 `AttachCurrentThread` 和错误线程调用。
- `VeloRuntime::running_` 是无锁 `bool`，绑定单线程（UI）才不会有数据竞争。

## 4. 关键代码

| 位置 | 作用 |
|---|---|
| `velo_jni.cc:42` `VeloBridge` | 平台桥：core + Java 全局引用 + UI TaskRunner |
| `velo_jni.cc:49` `ui_task_runner_` | 捕获 `content::GetUIThreadTaskRunner({})` |
| `velo_jni.cc:68` `OnEvent` | 任意线程入口，负责切回 UI |
| `velo_jni.cc:89` `DispatchFromBackground` | 阶段 2 验证：后台线程触发事件 |
| `velo_jni.cc:96` `NotifyJava` | **唯一**的 Java 调用点（UI 线程） |
| `velo_jni.cc:110` `WeakPtrFactory` | 必须是最后一个成员，保证析构安全 |
| `velo_jni.cc:147` `PostEventFromBackground` | 用 `base::ThreadPool` 模拟非 UI 线程来源 |
| `VeloActivity.java` `onSuccess` | `mRuntime.start()` + `simulateBackgroundEvent(...)` |
| `VeloRuntime.java` `simulateBackgroundEvent` | 调试用 Java 入口 |

## 5. Trace

在 JNI 边界与线程切换处加了 `TRACE_EVENT0/2`：

- `JNI_VeloRuntime_Start/Stop/Ping/PostEventFromBackground`
- `VeloBridge::OnEvent`（含 `type`、`thread` 参数）
- `VeloBridge::DispatchFromBackground`
- `VeloBridge::NotifyJava`（含 `type`、`thread`）

**category 用 `"toplevel"`**，因为 Chromium 用 Perfetto 的 `PERFETTO_DEFINE_CATEGORIES` 做**编译期** category 校验（`base/trace_event/builtin_categories.h`）。自定义 `"velo"` 会报 `A track event used an unknown category` 编译失败。

抓取（设备连接后）：

```bash
adb -s 56233323 shell am trace-application --categories=toplevel \
  --no-dump --no-compress org.chromium.velo
adb -s 56233323 shell am trace-application --dump ./velo.perfetto-trace
```

## 6. 生命周期

- `~VeloBridge()`：先 `SetSink(nullptr)` 断开 core，再让 `weak_factory_` 失效。
- 已 `PostTask` 到 UI 的回调携带 `WeakPtr`，析构后自动**取消**。
- `destroy()` 与 `NotifyJava()` 都在 UI 线程，天然串行，不会并发访问 `java_runtime_`。
- `VeloRuntime.destroy()` 可重复调用（Java 侧把手柄置 0）。

## 7. 验收对照

| 计划验收项 | 本阶段答案 |
|---|---|
| JNI Zero 生成的代码在哪、如何注册 | `gen/jni_headers/velo/velo_jni/VeloRuntime_jni.h`；`DEFINE_JNI(VeloRuntime)` + `JNI_OnLoad` |
| 每个方法运行在哪个 TaskRunner | 命令：调用方线程（应为 UI）；事件：`NotifyJava` 固定在 UI TaskRunner |
| 证明没有从错误线程回调 Java | `NotifyJava` 是唯一调用点；`OnEvent` 跨线程时 `PostTask`；日志打印投递前后线程 id |
| 停止后无悬空回调、无泄漏 | `WeakPtrFactory` + `SetSink(nullptr)`；`destroy` 重复调用安全 |

## 8. 真机验证（接上 56233323 后执行）

```bash
cd ~/chromium-dev/chromium/src
adb -s 56233323 install -r out/velo-release/apks/Velo.apk
adb -s 56233323 logcat -c
adb -s 56233323 shell am force-stop org.chromium.velo
adb -s 56233323 shell am start -n org.chromium.velo/.VeloActivity
adb -s 56233323 logcat -s Velo:V chromium:V
```

期望看到（线程 id 前后不同即证明切回了 UI）：

```
[velo.chromium] event 'started' ... delivering event 'started' on thread <UI>
[velo.chromium] event 'debug.background' from thread <后台>; posting to UI thread
[velo.chromium] delivering event 'debug.background' on thread <UI>
```

Java 侧：

```
Velo: [velo.chromium] event: debug.background posted-off-ui
```

## 9. 已知限制与下一步

本阶段**没有**解决（留到后续阶段）：

- 事件仍是 `(type: string, payload: string)`，payload 约定为 JSON，缺 schema/类型。
- 只有单个 `EventSink`，UI 与诊断页还不能同时订阅。
- 无请求/响应关联（send/ack）、无错误模型、无背压/合并。
- 诊断通道（WebUI）以后走 Mojo，与 EventDispatcher 并行存在。

下一步：**阶段 3 网络栈**（NetworkService / URLLoader / WebSocket），事件会第一次真正从网络线程产生，正好检验本阶段的线程契约。

## 10. 踩坑：WeakPtr 不能跨序列绑定（真机验证时发现）

首次真机运行直接崩溃：`DCHECK failed: checker.CalledOnValidSequence`。

- `WeakReference::Flag::IsValid()` 带序列检查（`base/memory/weak_ptr.cc:36`），并在**第一次 `IsValid()`** 时把 checker 绑定到当时的序列。
- 把 UI 所属的 WeakPtr 绑进 `ThreadPool` 任务后，任务在线程池被选中时会先走 `IsCancelled()` → `IsValid()`，于是 checker 被绑到了池线程；随后 UI 任务再检查就序列不匹配。
- 修复：**线程池任务不携带 UI 的 WeakPtr**。调试探针用 `base::Unretained(bridge)`；UI 投递仍用 `weak_factory_.GetWeakPtr()`（在 UI 上检查）。
- 规则：**WeakPtr 只在它所属的序列上解引用**；跨线程只允许"把任务投递到目标序列"，不要在非所属序列上执行携带该 WeakPtr 的任务。
