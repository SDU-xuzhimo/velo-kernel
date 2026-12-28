// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <memory>
#include <string>
#include <utility>

#include "base/android/jni_android.h"
#include "base/android/jni_string.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/threading/platform_thread.h"
#include "base/trace_event/trace_event.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "velo/velo_jni/VeloRuntime_jni.h"

#include "velo/app/runtime/velo_runtime.h"
#if defined(VELO_ENABLE_VOICE)
#include "velo/platform/android/voice/android_audio_device_factory.h"
#endif
#include "velo/app/session/session_manager.h"
#include "velo/core/chromium/network/chromium_download_transport.h"
#include "velo/core/chromium/network/chromium_http_transport.h"
#include "velo/core/chromium/network/network_service.h"
#include "velo/core/chromium/network/chromium_upload_transport.h"
#include "velo/core/chromium/network/chromium_websocket_transport.h"
#include "velo/platform/android/embedder/browser_context.h"
#include "velo/platform/android/embedder/browser_main_parts.h"
#include "velo/platform/android/embedder/content_browser_client.h"
#include "velo/platform/android/secure_storage/android_secure_token_store.h"
#include "velo/features/download/sqlite_download_store.h"
#include "velo/features/messaging/sqlite_message_store.h"
#include "velo/features/upload/sqlite_upload_store.h"
#include "velo/core/services/identity/device.h"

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
             std::unique_ptr<VeloRuntime> runtime,
             std::string auth_base_url,
             std::string signaling_url,
             std::string storage_dir)
      : java_runtime_(env, java_runtime),
        runtime_(std::move(runtime)),
        ui_task_runner_(content::GetUIThreadTaskRunner({})),
        network_service_(std::make_shared<VeloNetworkService>(
            &runtime_->event_dispatcher(),
            base::BindRepeating([]() -> content::BrowserContext* {
              VeloBrowserMainParts* parts =
                  VeloContentBrowserClient::GetBrowserMainParts();
              return parts ? parts->GetBrowserContext() : nullptr;
            }))),
        auth_base_url_(std::move(auth_base_url)),
        signaling_url_(std::move(signaling_url)),
        storage_dir_(std::move(storage_dir)) {
    runtime_->event_dispatcher().SetSink(this);

    // A2：注入 Chromium HTTP 与 Android Keystore 凭证存储。
    auto factory = network_service_->GetURLLoaderFactory();
    LOG(INFO) << "[velo.auth] URLLoaderFactory "
              << (factory ? "ready" : "null");
    auto transport = std::make_unique<ChromiumHttpTransport>(factory);
    auto token_store = std::make_unique<AndroidSecureTokenStore>();
    const std::string auth_base =
        auth_base_url_.empty() ? "http://127.0.0.1:8787" : auth_base_url_;
    const std::string signaling =
        signaling_url_.empty() ? "ws://127.0.0.1:8787/ws" : signaling_url_;
    runtime_->InitializeAuth(std::move(transport), std::move(token_store),
                             auth_base);
    runtime_->InitializeMessageStore(std::make_unique<SQLiteMessageStore>(
        base::FilePath::FromUTF8Unsafe(storage_dir_)
            .Append(FILE_PATH_LITERAL("velo_messages.sqlite"))));
    runtime_->InitializeUpload(
        std::make_unique<ChromiumUploadTransport>(factory),
        std::make_unique<SQLiteUploadStore>(
            base::FilePath::FromUTF8Unsafe(storage_dir_)
                .Append(FILE_PATH_LITERAL("velo_uploads.sqlite"))),
        auth_base);
    runtime_->InitializeDownload(
        std::make_unique<ChromiumDownloadTransport>(factory),
        std::make_unique<SQLiteDownloadStore>(
            base::FilePath::FromUTF8Unsafe(storage_dir_)
                .Append(FILE_PATH_LITERAL("velo_downloads.sqlite"))),
        auth_base,
        base::FilePath::FromUTF8Unsafe(storage_dir_)
            .Append(FILE_PATH_LITERAL("download_cache"))
            .AsUTF8Unsafe());

#if defined(VELO_ENABLE_VOICE)
    runtime_->InitializeVoice(CreatePlatformAudioDeviceFactory());
#endif
    auto ws_transport =
        std::make_unique<ChromiumWebSocketTransport>(network_service_);
    runtime_->InitializeSignaling(std::move(ws_transport), signaling);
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
  std::shared_ptr<VeloNetworkService> network_service_;
  std::string auth_base_url_;
  std::string signaling_url_;
  std::string storage_dir_;
  // 必须是最后一个成员：析构时先失效，保证没有悬空回调。
  base::WeakPtrFactory<VeloBridge> weak_factory_{this};
};

VeloBridge* FromHandle(jlong handle) {
  return reinterpret_cast<VeloBridge*>(handle);
}

}  // namespace

static jlong JNI_VeloRuntime_Create(JNIEnv* env,
                                    const JavaRef<jobject>& caller,
                                    const JavaRef<jstring>& auth_base_url,
                                    const JavaRef<jstring>& signaling_url,
                                    const JavaRef<jstring>& storage_dir) {
  auto bridge = std::make_unique<VeloBridge>(
      env, caller, std::make_unique<VeloRuntime>(),
      ConvertJavaStringToUTF8(env, auth_base_url),
      ConvertJavaStringToUTF8(env, signaling_url),
      ConvertJavaStringToUTF8(env, storage_dir));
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

static void JNI_VeloRuntime_OnNetworkChanged(JNIEnv* env,
                                             jlong handle,
                                             jboolean available) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_OnNetworkChanged");
  FromHandle(handle)->runtime()->SetNetworkAvailable(available);
}

static void JNI_VeloRuntime_OnAppForeground(JNIEnv* env, jlong handle) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_OnAppForeground");
  FromHandle(handle)->runtime()->OnAppForeground();
}

// 供 Activity 重建后恢复 UI；后续扩展为登录态。
static ScopedJavaLocalRef<jstring> JNI_VeloRuntime_GetState(JNIEnv* env,
                                                            jlong handle) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_GetState");
  return ConvertUTF8ToJavaString(env, FromHandle(handle)->runtime()->GetState());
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

static void JNI_VeloRuntime_RestoreSession(JNIEnv* env, jlong handle) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_RestoreSession");
  auto* manager = FromHandle(handle)->runtime()->session_manager();
  if (manager) {
    manager->Restore();
  }
}

static void JNI_VeloRuntime_Login(JNIEnv* env,
                                  jlong handle,
                                  const JavaRef<jstring>& username,
                                  const JavaRef<jstring>& password,
                                  const JavaRef<jstring>& device_id,
                                  const JavaRef<jstring>& device_name,
                                  const JavaRef<jstring>& platform) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_Login");
  auto* manager = FromHandle(handle)->runtime()->session_manager();
  if (!manager) {
    return;
  }
  Device device;
  device.id = ConvertJavaStringToUTF8(env, device_id);
  device.name = ConvertJavaStringToUTF8(env, device_name);
  device.platform = ConvertJavaStringToUTF8(env, platform);
  manager->Login(ConvertJavaStringToUTF8(env, username),
                 ConvertJavaStringToUTF8(env, password), device);
}

static void JNI_VeloRuntime_Register(JNIEnv* env,
                                     jlong handle,
                                     const JavaRef<jstring>& username,
                                     const JavaRef<jstring>& password,
                                     const JavaRef<jstring>& device_id,
                                     const JavaRef<jstring>& device_name,
                                     const JavaRef<jstring>& platform) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_Register");
  auto* manager = FromHandle(handle)->runtime()->session_manager();
  if (!manager) {
    return;
  }
  Device device;
  device.id = ConvertJavaStringToUTF8(env, device_id);
  device.name = ConvertJavaStringToUTF8(env, device_name);
  device.platform = ConvertJavaStringToUTF8(env, platform);
  manager->Register(ConvertJavaStringToUTF8(env, username),
                    ConvertJavaStringToUTF8(env, password), device);
}

static void JNI_VeloRuntime_Logout(JNIEnv* env, jlong handle) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_Logout");
  auto* manager = FromHandle(handle)->runtime()->session_manager();
  if (manager) {
    manager->Logout();
  }
}

static void JNI_VeloRuntime_LoadSessions(JNIEnv* env, jlong handle) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_LoadSessions");
  auto* manager = FromHandle(handle)->runtime()->session_manager();
  if (manager) {
    manager->LoadSessions();
  }
}

static void JNI_VeloRuntime_RevokeSession(JNIEnv* env,
                                          jlong handle,
                                          const JavaRef<jstring>& session_id) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_RevokeSession");
  auto* manager = FromHandle(handle)->runtime()->session_manager();
  if (manager) {
    manager->RevokeSession(ConvertJavaStringToUTF8(env, session_id));
  }
}

static void JNI_VeloRuntime_LogoutAll(JNIEnv* env, jlong handle) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_LogoutAll");
  auto* manager = FromHandle(handle)->runtime()->session_manager();
  if (manager) {
    manager->LogoutAll();
  }
}

static void JNI_VeloRuntime_OpenChannel(JNIEnv* env,
                                        jlong handle,
                                        const JavaRef<jstring>& channel_id) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_OpenChannel");
  FromHandle(handle)->runtime()->OpenChannel(
      ConvertJavaStringToUTF8(env, channel_id));
}

static void JNI_VeloRuntime_CloseChannel(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& channel_id) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_CloseChannel");
  FromHandle(handle)->runtime()->CloseChannel(
      ConvertJavaStringToUTF8(env, channel_id));
}

static void JNI_VeloRuntime_LoadOlderMessages(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& channel_id) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_LoadOlderMessages");
  FromHandle(handle)->runtime()->LoadOlderMessages(
      ConvertJavaStringToUTF8(env, channel_id));
}

static void JNI_VeloRuntime_CreateChannel(JNIEnv* env,
                                          jlong handle,
                                          const JavaRef<jstring>& name,
                                          const JavaRef<jstring>& kind) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_CreateChannel");
  FromHandle(handle)->runtime()->CreateChannel(
      ConvertJavaStringToUTF8(env, name), ConvertJavaStringToUTF8(env, kind));
}

static jlong JNI_VeloRuntime_StartUpload(JNIEnv* env,
                                        jlong handle,
                                        const JavaRef<jstring>& file_path,
                                        const JavaRef<jstring>& display_name,
                                        const JavaRef<jstring>& mime,
                                        const JavaRef<jstring>& sha256,
                                        jlong size_bytes) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_StartUpload");
  return static_cast<jlong>(FromHandle(handle)->runtime()->StartUpload(
      ConvertJavaStringToUTF8(env, file_path),
      ConvertJavaStringToUTF8(env, display_name),
      ConvertJavaStringToUTF8(env, mime),
      ConvertJavaStringToUTF8(env, sha256),
      static_cast<int64_t>(size_bytes)));
}

static void JNI_VeloRuntime_RetryUpload(JNIEnv* env,
                                        jlong handle,
                                        jlong upload_id) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_RetryUpload");
  FromHandle(handle)->runtime()->RetryUpload(
      static_cast<uint64_t>(upload_id));
}

static void JNI_VeloRuntime_CancelUpload(JNIEnv* env,
                                         jlong handle,
                                         jlong upload_id) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_CancelUpload");
  FromHandle(handle)->runtime()->CancelUpload(
      static_cast<uint64_t>(upload_id));
}

static jlong JNI_VeloRuntime_StartDownload(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& file_id,
    const JavaRef<jstring>& content_url,
    const JavaRef<jstring>& display_name,
    const JavaRef<jstring>& mime,
    const JavaRef<jstring>& kind,
    const JavaRef<jstring>& sha256,
    jlong size_bytes,
    const JavaRef<jstring>& destination_path,
    jboolean cache) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_StartDownload");
  return static_cast<jlong>(FromHandle(handle)->runtime()->StartDownload(
      ConvertJavaStringToUTF8(env, file_id),
      ConvertJavaStringToUTF8(env, content_url),
      ConvertJavaStringToUTF8(env, display_name),
      ConvertJavaStringToUTF8(env, mime),
      ConvertJavaStringToUTF8(env, kind),
      ConvertJavaStringToUTF8(env, sha256),
      static_cast<int64_t>(size_bytes),
      ConvertJavaStringToUTF8(env, destination_path),
      static_cast<bool>(cache)));
}

static jlong JNI_VeloRuntime_StartCachedDownload(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& file_id,
    const JavaRef<jstring>& variant) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_StartCachedDownload");
  return static_cast<jlong>(
      FromHandle(handle)->runtime()->StartCachedDownload(
          ConvertJavaStringToUTF8(env, file_id),
          ConvertJavaStringToUTF8(env, variant)));
}

static void JNI_VeloRuntime_RetryDownload(JNIEnv* env,
                                          jlong handle,
                                          jlong download_id) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_RetryDownload");
  FromHandle(handle)->runtime()->RetryDownload(
      static_cast<uint64_t>(download_id));
}

static void JNI_VeloRuntime_ClearDownloadCache(JNIEnv* env, jlong handle) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_ClearDownloadCache");
  FromHandle(handle)->runtime()->ClearDownloadCache();
}

static void JNI_VeloRuntime_CancelDownload(JNIEnv* env,
                                           jlong handle,
                                           jlong download_id) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_CancelDownload");
  FromHandle(handle)->runtime()->CancelDownload(
      static_cast<uint64_t>(download_id));
}

static void JNI_VeloRuntime_DeleteMessage(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& message_id) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_DeleteMessage");
  FromHandle(handle)->runtime()->DeleteMessage(
      ConvertJavaStringToUTF8(env, message_id));
}

static void JNI_VeloRuntime_SendChatMessage(JNIEnv* env,
                                            jlong handle,
                                            const JavaRef<jstring>& body) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_SendChatMessage");
  FromHandle(handle)->runtime()->SendChatMessage(
      ConvertJavaStringToUTF8(env, body));
}

static void JNI_VeloRuntime_SendChatAttachment(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& file_id,
    const JavaRef<jstring>& kind,
    const JavaRef<jstring>& name,
    const JavaRef<jstring>& mime,
    jlong size_bytes,
    jboolean sticker) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_SendChatAttachment");
  FromHandle(handle)->runtime()->SendChatAttachment(
      ConvertJavaStringToUTF8(env, file_id),
      ConvertJavaStringToUTF8(env, kind),
      ConvertJavaStringToUTF8(env, name),
      ConvertJavaStringToUTF8(env, mime),
      static_cast<int64_t>(size_bytes), sticker == JNI_TRUE);
}

static void JNI_VeloRuntime_UpdateProfile(JNIEnv* env,
                                         jlong handle,
                                         const JavaRef<jstring>& display_name,
                                         const JavaRef<jstring>& avatar_file_id) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_UpdateProfile");
  FromHandle(handle)->runtime()->UpdateProfile(
      ConvertJavaStringToUTF8(env, display_name),
      ConvertJavaStringToUTF8(env, avatar_file_id));
}

static void JNI_VeloRuntime_SubmitSupportLog(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& file_id,
    const JavaRef<jstring>& app_version,
    const JavaRef<jstring>& platform,
    const JavaRef<jstring>& note) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_SubmitSupportLog");
  FromHandle(handle)->runtime()->SubmitSupportLog(
      ConvertJavaStringToUTF8(env, file_id),
      ConvertJavaStringToUTF8(env, app_version),
      ConvertJavaStringToUTF8(env, platform),
      ConvertJavaStringToUTF8(env, note));
}

static void JNI_VeloRuntime_SubmitSupportCrash(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& file_id,
    const JavaRef<jstring>& kind,
    const JavaRef<jstring>& app_version,
    const JavaRef<jstring>& platform,
    const JavaRef<jstring>& device,
    const JavaRef<jstring>& process_type,
    jlong crash_time_ms,
    const JavaRef<jstring>& signature) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_SubmitSupportCrash");
  FromHandle(handle)->runtime()->SubmitSupportCrash(
      ConvertJavaStringToUTF8(env, file_id),
      ConvertJavaStringToUTF8(env, kind),
      ConvertJavaStringToUTF8(env, app_version),
      ConvertJavaStringToUTF8(env, platform),
      ConvertJavaStringToUTF8(env, device),
      ConvertJavaStringToUTF8(env, process_type),
      static_cast<int64_t>(crash_time_ms),
      ConvertJavaStringToUTF8(env, signature));
}

static void JNI_VeloRuntime_ChangePassword(JNIEnv* env,
                                           jlong handle,
                                           const JavaRef<jstring>& old_password,
                                           const JavaRef<jstring>& new_password) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_ChangePassword");
  auto* manager = FromHandle(handle)->runtime()->session_manager();
  if (manager) {
    manager->ChangePassword(ConvertJavaStringToUTF8(env, old_password),
                            ConvertJavaStringToUTF8(env, new_password));
  }
}

static ScopedJavaLocalRef<jstring> JNI_VeloRuntime_GetAuthState(JNIEnv* env,
                                                                jlong handle) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_GetAuthState");
  return ConvertUTF8ToJavaString(env,
                                 FromHandle(handle)->runtime()->GetAuthState());
}

static ScopedJavaLocalRef<jstring> JNI_VeloRuntime_GetEmojiCatalogJson(
    JNIEnv* env,
    jlong handle) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_GetEmojiCatalogJson");
  return ConvertUTF8ToJavaString(
      env, FromHandle(handle)->runtime()->GetEmojiCatalogJson());
}

static ScopedJavaLocalRef<jstring> JNI_VeloRuntime_GetEmojiDisplayText(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& body) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_GetEmojiDisplayText");
  return ConvertUTF8ToJavaString(
      env, FromHandle(handle)->runtime()->GetEmojiDisplayText(
               ConvertJavaStringToUTF8(env, body)));
}

static ScopedJavaLocalRef<jstring> JNI_VeloRuntime_GetEmojiToken(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& pack_id,
    const JavaRef<jstring>& item_id) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_GetEmojiToken");
  return ConvertUTF8ToJavaString(
      env, FromHandle(handle)->runtime()->GetEmojiToken(
               ConvertJavaStringToUTF8(env, pack_id),
               ConvertJavaStringToUTF8(env, item_id)));
}

static ScopedJavaLocalRef<jstring> JNI_VeloRuntime_GetStickersJson(
    JNIEnv* env,
    jlong handle) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_GetStickersJson");
  return ConvertUTF8ToJavaString(
      env, FromHandle(handle)->runtime()->GetStickersJson());
}

static void JNI_VeloRuntime_AddSticker(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& file_id) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_AddSticker");
  FromHandle(handle)->runtime()->AddSticker(
      ConvertJavaStringToUTF8(env, file_id));
}

static void JNI_VeloRuntime_RemoveSticker(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& file_id) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_RemoveSticker");
  FromHandle(handle)->runtime()->RemoveSticker(
      ConvertJavaStringToUTF8(env, file_id));
}

static void JNI_VeloRuntime_JoinVoice(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& channel_id) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_JoinVoice");
  FromHandle(handle)->runtime()->JoinVoice(
      ConvertJavaStringToUTF8(env, channel_id));
}

static void JNI_VeloRuntime_LeaveVoice(JNIEnv* env, jlong handle) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_LeaveVoice");
  FromHandle(handle)->runtime()->LeaveVoice();
}

static void JNI_VeloRuntime_SetVoiceMuted(JNIEnv* env,
                                          jlong handle,
                                          jboolean muted) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_SetVoiceMuted");
  FromHandle(handle)->runtime()->SetVoiceMuted(static_cast<bool>(muted));
}

static void JNI_VeloRuntime_SetVoiceDeafened(JNIEnv* env,
                                             jlong handle,
                                             jboolean deafened) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_SetVoiceDeafened");
  FromHandle(handle)->runtime()->SetVoiceDeafened(
      static_cast<bool>(deafened));
}

static void JNI_VeloRuntime_SetVoiceAudioInterrupted(JNIEnv* env,
                                                     jlong handle,
                                                     jboolean interrupted) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_SetVoiceAudioInterrupted");
  FromHandle(handle)->runtime()->SetVoiceAudioInterrupted(
      static_cast<bool>(interrupted));
}

static void JNI_VeloRuntime_SetParticipantVolume(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& user_id,
    jdouble volume) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_SetParticipantVolume");
  FromHandle(handle)->runtime()->SetParticipantVolume(
      ConvertJavaStringToUTF8(env, user_id), static_cast<double>(volume));
}

static void JNI_VeloRuntime_ServerMuteVoice(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& target_user_id,
    jboolean muted) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_ServerMuteVoice");
  FromHandle(handle)->runtime()->ServerMuteVoice(
      ConvertJavaStringToUTF8(env, target_user_id),
      static_cast<bool>(muted));
}

static ScopedJavaLocalRef<jstring> JNI_VeloRuntime_GetVoiceStateJson(
    JNIEnv* env,
    jlong handle) {
  TRACE_EVENT0("toplevel", "JNI_VeloRuntime_GetVoiceStateJson");
  return ConvertUTF8ToJavaString(
      env, FromHandle(handle)->runtime()->GetVoiceStateJson());
}

static void JNI_VeloRuntime_Destroy(JNIEnv* env, jlong handle) {
  delete FromHandle(handle);
}

}  // namespace velo

DEFINE_JNI(VeloRuntime)
