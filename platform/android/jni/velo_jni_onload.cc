// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "base/android/jni_android.h"
#include "base/android/library_loader/library_loader_hooks.h"
#include "content/public/app/content_jni_onload.h"
#include "content/public/app/content_main.h"
#include "sdk/android/native_api/jni/class_loader.h"
#include "sdk/android/src/jni/jvm.h"
#include "velo/platform/android/embedder/main_delegate.h"

namespace {

bool VeloNativeInitializationHook(
    base::android::LibraryProcessType library_process_type) {
  if (!content::android::OnJNIOnLoadInit()) {
    return false;
  }
  // Install Velo's ContentMainDelegate so ContentMain boots the browser
  // process with our (minimal) client/browser-main-parts.
  content::SetContentMainDelegate(new velo::VeloMainDelegate());
  return true;
}

}  // namespace

// Called by the VM when the shared library is first loaded.
JNI_EXPORT jint JNI_OnLoad(JavaVM* vm, void* reserved) {
  base::android::InitVM(vm);
  // WebRTC's Android AudioDeviceModule uses the WebRTC JNI globals and its
  // Java class loader. Initialize them before the first voice join.
  webrtc::jni::InitGlobalJniVariables(vm);
  webrtc::InitClassLoader(webrtc::jni::GetEnv());
  base::android::SetNativeInitializationHook(VeloNativeInitializationHook);
  return JNI_VERSION_1_4;
}
