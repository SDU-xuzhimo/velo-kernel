// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_CHROMIUM_NETWORK_NETWORK_SERVICE_H_
#define VELO_CORE_CHROMIUM_NETWORK_NETWORK_SERVICE_H_

#include <map>
#include <memory>
#include <optional>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "velo/core/chromium/network/web_socket_client.h"
#include "velo/core/services/event/event_dispatcher.h"

namespace content {
class BrowserContext;
}  // namespace content

namespace network::mojom {
class NetworkContext;
}  // namespace network::mojom

namespace velo {

// 在 browser 进程里发起应用级 HTTP 请求（独立于 WebContents 的页面加载）。
// 结果通过 EventDispatcher 以 "net.http.response" 事件送回 UI。
class VeloNetworkService {
 public:
  using BrowserContextGetter =
      base::RepeatingCallback<content::BrowserContext*()>;

  VeloNetworkService(EventDispatcher* dispatcher,
                     BrowserContextGetter browser_context_getter);
  VeloNetworkService(const VeloNetworkService&) = delete;
  VeloNetworkService& operator=(const VeloNetworkService&) = delete;
  ~VeloNetworkService();

  // 发起 GET；request_id 由 Java 侧分配，用于关联请求与事件。
  void Fetch(int request_id, const std::string& url);

  // 阶段 3.2 / A4：WebSocket 连接、文本发送与关闭。
  void ConnectWebSocket(int connection_id,
                        const std::string& url,
                        VeloWebSocketClient::Delegate* delegate);
  void SendWebSocketText(int connection_id, const std::string& text);
  void CloseWebSocket(int connection_id);

  // 供 ChromiumHttpTransport 等应用级传输复用。
  scoped_refptr<network::SharedURLLoaderFactory> GetURLLoaderFactory();

 private:
  network::mojom::NetworkContext* GetNetworkContext();
  void OnFetchComplete(int request_id,
                       std::string url,
                       std::optional<std::string> body);
  void DispatchResponse(int request_id,
                        const std::string& url,
                        int net_error,
                        int status_code,
                        const std::string* body);

  raw_ptr<EventDispatcher> dispatcher_;
  BrowserContextGetter browser_context_getter_;
  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  std::map<int, std::unique_ptr<network::SimpleURLLoader>> pending_requests_;
  std::map<int, std::unique_ptr<VeloWebSocketClient>> websockets_;
  // 必须是最后一个成员：析构时先失效，避免悬空回调。
  base::WeakPtrFactory<VeloNetworkService> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_CORE_CHROMIUM_NETWORK_NETWORK_SERVICE_H_
