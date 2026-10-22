// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <memory>
#include <string>

#include "base/android/jni_android.h"
#include "base/android/jni_string.h"
#include "base/logging.h"
#include "base/no_destructor.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "velo/velo_jni/VeloRuntime_jni.h"

#include "velo/core/velo_runtime.h"

using base::android::AttachCurrentThread;
using base::android::ConvertJavaStringToUTF8;
using base::android::ConvertUTF8ToJavaString;
using base::android::ScopedJavaGlobalRef;
using jni_zero::JavaRef;
using jni_zero::ScopedJavaLocalRef;

namespace velo {

namespace {

// Owns the platform-independent core runtime together with the Java-side
// counterpart. Lives in the Android layer so that velo::core stays free of
// JNI/platform types.
class VeloBridge : public EventSink {
 public:
  VeloBridge(JNIEnv* env,
             const JavaRef<jobject>& java_runtime,
             std::unique_ptr<VeloRuntime> runtime)
      : java_runtime_(env, java_runtime), runtime_(std::move(runtime)) {
    runtime_->event_dispatcher().SetSink(this);
  }

  VeloBridge(const VeloBridge&) = delete;
  VeloBridge& operator=(const VeloBridge&) = delete;

  ~VeloBridge() override { runtime_->event_dispatcher().SetSink(nullptr); }

  VeloRuntime* runtime() { return runtime_.get(); }

  // EventSink implementation: forwards core events to the Java object.
  void OnEvent(const std::string& type, const std::string& payload) override {
    JNIEnv* env = AttachCurrentThread();
    Java_VeloRuntime_onEvent(env, java_runtime_,
                             ConvertUTF8ToJavaString(env, type),
                             ConvertUTF8ToJavaString(env, payload));
  }

 private:
  ScopedJavaGlobalRef<jobject> java_runtime_;
  std::unique_ptr<VeloRuntime> runtime_;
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
  FromHandle(handle)->runtime()->Start();
}

static void JNI_VeloRuntime_Stop(JNIEnv* env, jlong handle) {
  FromHandle(handle)->runtime()->Stop();
}

static ScopedJavaLocalRef<jstring> JNI_VeloRuntime_Ping(
    JNIEnv* env,
    jlong handle,
    const JavaRef<jstring>& message) {
  std::string reply =
      FromHandle(handle)->runtime()->Ping(ConvertJavaStringToUTF8(env, message));
  return ConvertUTF8ToJavaString(env, reply);
}

static void JNI_VeloRuntime_Destroy(JNIEnv* env, jlong handle) {
  delete FromHandle(handle);
}

}  // namespace velo

DEFINE_JNI(VeloRuntime)
