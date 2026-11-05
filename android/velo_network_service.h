// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_ANDROID_VELO_NETWORK_SERVICE_H_
#define VELO_ANDROID_VELO_NETWORK_SERVICE_H_

#include <map>
#include <memory>
#include <optional>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "velo/core/event_dispatcher.h"

namespace velo {

// 在 browser 进程里发起应用级 HTTP 请求（独立于 WebContents 的页面加载）。
// 结果通过 EventDispatcher 以 "net.http.response" 事件送回 UI。
class VeloNetworkService {
 public:
  explicit VeloNetworkService(EventDispatcher* dispatcher);
  VeloNetworkService(const VeloNetworkService&) = delete;
  VeloNetworkService& operator=(const VeloNetworkService&) = delete;
  ~VeloNetworkService();

  // 发起 GET；request_id 由 Java 侧分配，用于关联请求与事件。
  void Fetch(int request_id, const std::string& url);

 private:
  network::SharedURLLoaderFactory* GetURLLoaderFactory();
  void OnFetchComplete(int request_id,
                       std::string url,
                       std::optional<std::string> body);
  void DispatchResponse(int request_id,
                        const std::string& url,
                        int net_error,
                        int status_code,
                        const std::string* body);

  raw_ptr<EventDispatcher> dispatcher_;
  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  std::map<int, std::unique_ptr<network::SimpleURLLoader>> pending_requests_;
  // 必须是最后一个成员：析构时先失效，避免悬空回调。
  base::WeakPtrFactory<VeloNetworkService> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_ANDROID_VELO_NETWORK_SERVICE_H_
