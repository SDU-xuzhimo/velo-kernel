// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_SUPPORT_SUPPORT_CLIENT_H_
#define VELO_FEATURES_SUPPORT_SUPPORT_CLIENT_H_

#include <stdint.h>

#include <string>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "velo/core/services/net/http_transport.h"

namespace velo {

class EventDispatcher;
class SessionProvider;

// 支持日志上报。只依赖 SessionProvider 读取登录态，不依赖 AuthClient。
class SupportClient {
 public:
  SupportClient(HttpTransport* transport,
                SessionProvider* session,
                EventDispatcher* dispatcher,
                std::string base_url);
  SupportClient(const SupportClient&) = delete;
  SupportClient& operator=(const SupportClient&) = delete;
  ~SupportClient();

  void SubmitLog(const std::string& file_id,
                 const std::string& app_version,
                 const std::string& platform,
                 const std::string& note);

  void SubmitCrash(const std::string& file_id,
                   const std::string& kind,
                   const std::string& app_version,
                   const std::string& platform,
                   const std::string& device,
                   const std::string& process_type,
                   int64_t crash_time_ms,
                   const std::string& signature);

 private:
  void OnResponse(const std::string& file_id, HttpResponse response);
  void OnCrashResponse(const std::string& file_id, HttpResponse response);
  void EmitError(const std::string& code, const std::string& message);
  void EmitCrashError(const std::string& code, const std::string& message);

  raw_ptr<HttpTransport> transport_;
  raw_ptr<SessionProvider> session_;
  raw_ptr<EventDispatcher> dispatcher_;
  std::string base_url_;

  // 必须是最后一个成员。
  base::WeakPtrFactory<SupportClient> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_FEATURES_SUPPORT_SUPPORT_CLIENT_H_
