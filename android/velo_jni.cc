// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <memory>
#include <string>
#include <utility>

#include "base/android/jni_android.h"
#include "base/android/jni_string.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/threading/platform_thread.h"
#include "base/trace_event/trace_event.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "velo/velo_jni/VeloRuntime_jni.h"

#include "velo/android/velo_network_service.h"
#include "velo/core/velo_runtime.h"

using base::android::AttachCurrentThread;
using base::android::ConvertJavaStringToUTF8;
using base::android::ConvertUTF8ToJavaString;
using base::android::ScopedJavaGlobalRef;
using jni_zero::JavaRef;
using jni_zero::ScopedJavaLocalRef;

namespace velo {

namespace {

// 负责把平台无关的 core 运行时与 Java 侧对象绑定在一起。
// 线程契约：所有对 Java 对象的调用都必须发生在 UI 线程；
// core 事件可能来自任意线程，因此 OnEvent 会先切回 UI 线程再回调 Java。
class VeloBridge : public EventSink {
 public:
  VeloBridge(JNIEnv* env,
             const JavaRef<jobject>& java_runtime,
             std::unique_ptr<VeloRuntime> runtime)
      : java_runtime_(env, java_runtime),
        runtime_(std::move(runtime)),
        ui_task_runner_(content::GetUIThreadTaskRunner({})),
        network_service_(
            std::make_unique<VeloNetworkService>(&runtime_->event_dispatcher())) {
    runtime_->event_dispatcher().SetSink(this);
  }

  VeloBridge(const VeloBridge&) = delete;
  VeloBridge& operator=(const VeloBridge&) = delete;

  ~VeloBridge() override {
    // 先断开 sink，避免 core 继续回调本对象。
    // weak_factory_ 随后失效，已投递到 UI 线程的回调会自动变成空操作，
    // 不会去碰已销毁的 Java 对象。
    runtime_->event_dispatcher().SetSink(nullptr);
  }

  VeloRuntime* runtime() { return runtime_.get(); }
  VeloNetworkService* network_service() { return network_service_.get(); }

  // EventSink 实现：可能从任意线程被调用。
  void OnEvent(const std::string& type, const std::string& payload) override {
    const base::PlatformThreadId source_thread =
        base::PlatformThread::CurrentId();
    TRACE_EVENT2("toplevel", "VeloBridge::OnEvent", "type", type.c_str(), "thread",
                 static_cast<int64_t>(source_thread));

    // 已在 UI 线程：同步回调，保持 start/stop 的时序。
    if (ui_task_runner_->RunsTasksInCurrentSequence()) {
      NotifyJava(type, payload);
      return;
    }

    // 来自网络/WebRTC/后台线程：切回 UI 线程后再通知 Java。
    LOG(INFO) << "[velo.chromium] event '" << type << "' from thread "
              << source_thread << "; posting to UI thread";
    ui_task_runner_->PostTask(
        FROM_HERE, base::BindOnce(&VeloBridge::NotifyJava,
                                  weak_factory_.GetWeakPtr(), type, payload));
  }

  // 仅用于阶段 2 验证：在后台线程触发一次事件，观察它被切回 UI 线程。
  void DispatchFromBackground(std::string type, std::string payload) {
    TRACE_EVENT0("toplevel", "VeloBridge::DispatchFromBackground");
    runtime_->event_dispatcher().Dispatch(type, payload);
  }

 private:
  // 线程契约的落地点：只允许在 UI 线程调用，且只在这里触碰 Java 对象。
  void NotifyJava(const std::string& type, const std::string& payload) {
    TRACE_EVENT2("toplevel", "VeloBridge::NotifyJava", "type", type.c_str(),
                 "thread",
                 static_cast<int64_t>(base::PlatformThread::CurrentId()));
    LOG(INFO) << "[velo.chromium] delivering event '" << type << "' on thread "
              << base::PlatformThread::CurrentId();
    JNIEnv* env = AttachCurrentThread();
    Java_VeloRuntime_onEvent(env, java_runtime_,
                             ConvertUTF8ToJavaString(env, type),
                             ConvertUTF8ToJavaString(env, payload));
  }

  ScopedJavaGlobalRef<jobject> java_runtime_;
  std::unique_ptr<VeloRuntime> runtime_;
  scoped_refptr<base::SequencedTaskRunner> ui_task_runner_;
  // 声明在 runtime_ 之后：析构时先于 runtime_ 销毁，保证 dispatcher_ 仍有效。
  std::unique_ptr<VeloNetworkService> network_service_;
  // 必须是最后一个成员：析构时先失效，保证没有悬空回调。
  base::WeakPtrFactory<VeloBridge> weak_factory_{this};
};

VeloBridge* FromHandle(jlong handle) {
  return reinterpret_cast<VeloBridge*>(handle);
}

}  // namespace

static jlong JNI_VeloRuntime_Create(JNIEnv* env,
                                    const JavaRef<jobject>& caller) {
  auto bridge = std::make_unique<VeloBridge>(
      env, caller, std::make_unique<VeloRuntime>());
  return reinterpret_cast<jlong>(bridge.release());
}

static void JNI_VeloRuntime_Start(JNIEnv* env, jlong handle) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_Start");
  FromHandle(handle)->runtime()->Start();
}

static void JNI_VeloRuntime_Stop(JNIEnv* env, jlong handle) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_Stop");
  FromHandle(handle)->runtime()->Stop();
}

static ScopedJavaLocalRef<jstring> JNI_VeloRuntime_Ping(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& message) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_Ping");
  std::string reply =
      FromHandle(handle)->runtime()->Ping(ConvertJavaStringToUTF8(env, message));
  return ConvertUTF8ToJavaString(env, reply);
}

// 阶段 3.1：发起应用级 HTTP GET；结果以 "net.http.response" 事件回到 Java。
static void JNI_VeloRuntime_Fetch(JNIEnv* env,
                                  jlong handle,
                                  jint request_id,
                                  const JavaRef<jstring>& url) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_Fetch");
  FromHandle(handle)->network_service()->Fetch(
      request_id, ConvertJavaStringToUTF8(env, url));
}

// 阶段 3.2：建立 WebSocket 连接；状态/消息以 net.ws.* 事件回到 Java。
static void JNI_VeloRuntime_ConnectWebSocket(JNIEnv* env,
                                             jlong handle,
                                             jint connection_id,
                                             const JavaRef<jstring>& url) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_ConnectWebSocket");
  FromHandle(handle)->network_service()->ConnectWebSocket(
      connection_id, ConvertJavaStringToUTF8(env, url));
}

static void JNI_VeloRuntime_SendWebSocketText(JNIEnv* env,
                                              jlong handle,
                                              jint connection_id,
                                              const JavaRef<jstring>& text) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_SendWebSocketText");
  FromHandle(handle)->network_service()->SendWebSocketText(
      connection_id, ConvertJavaStringToUTF8(env, text));
}

// 仅用于阶段 2 验证：把事件投递到线程池，模拟非 UI 线程的事件来源。
static void JNI_VeloRuntime_PostEventFromBackground(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& type,
    const JavaRef<jstring>& payload) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_PostEventFromBackground");
  VeloBridge* bridge = FromHandle(handle);
  // 注意：这里不能用 UI 所属的 WeakPtr。WeakReference 的序列检查会在任务
  // 第一次被 IsValid() 时绑定到执行线程，若把 UI 的 WeakPtr 放进线程池任务，
  // 会被绑定到池线程，随后 UI 任务检查就会 DCHECK。调试路径假设 runtime
  // 生命周期长于这个短任务，故用 Unretained；生产事件源应先投回 UI。
  base::ThreadPool::PostTask(
      FROM_HERE, base::BindOnce(&VeloBridge::DispatchFromBackground,
                                base::Unretained(bridge),
                                ConvertJavaStringToUTF8(env, type),
                                ConvertJavaStringToUTF8(env, payload)));
}

static void JNI_VeloRuntime_Destroy(JNIEnv* env, jlong handle) {
  delete FromHandle(handle);
}

}  // namespace velo

DEFINE_JNI(VeloRuntime)
