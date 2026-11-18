// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/chromium/network/network_service.h"

#include <optional>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/values.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/storage_partition.h"
#include "net/base/net_errors.h"
#include "net/http/http_response_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl.h"
#include "velo/core/chromium/embedder/browser_context.h"
#include "velo/core/chromium/embedder/browser_main_parts.h"
#include "velo/core/chromium/embedder/content_browser_client.h"
#include "velo/core/chromium/network/web_socket_client.h"
#include "velo/core/services/event/event_dispatcher.h"

namespace velo {

namespace {

// SimpleURLLoader 要求提供流量注解，说明这条请求的语义与数据处理方式。
constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("velo_http_fetch", R"(
      semantics {
        sender: "Velo"
        description: "Fetches a URL requested by the Velo learning app."
        trigger: "Java calls VeloRuntime.fetch()."
        data: "The requested URL."
        destination: WEBSITE
      }
      policy {
        cookies: "Does not include or store cookies."
      }
    )");

}  // namespace

VeloNetworkService::VeloNetworkService(EventDispatcher* dispatcher)
    : dispatcher_(dispatcher) {}

VeloNetworkService::~VeloNetworkService() = default;

scoped_refptr<network::SharedURLLoaderFactory>
VeloNetworkService::GetURLLoaderFactory() {
  if (url_loader_factory_) {
    return url_loader_factory_;
  }
  VeloBrowserMainParts* parts = VeloContentBrowserClient::GetBrowserMainParts();
  if (!parts) {
    return nullptr;
  }
  content::BrowserContext* context = parts->GetBrowserContext();
  if (!context) {
    return nullptr;
  }
  content::StoragePartition* partition = context->GetDefaultStoragePartition();
  if (!partition) {
    return nullptr;
  }
  url_loader_factory_ = partition->GetURLLoaderFactoryForBrowserProcess();
  return url_loader_factory_;
}

void VeloNetworkService::Fetch(int request_id, const std::string& url) {
  scoped_refptr<network::SharedURLLoaderFactory> factory =
      GetURLLoaderFactory();
  if (!factory) {
    DispatchResponse(request_id, url, net::ERR_FAILED, 0, nullptr);
    return;
  }

  auto request = std::make_unique<network::ResourceRequest>();
  request->url = GURL(url);
  request->method = "GET";

  auto loader =
      network::SimpleURLLoader::Create(std::move(request), kTrafficAnnotation);
  network::SimpleURLLoader* loader_ptr = loader.get();
  pending_requests_[request_id] = std::move(loader);

  // 回调会在调用 DownloadToString 的序列（这里是 UI 线程）上执行。
  loader_ptr->DownloadToString(
      factory.get(),
      base::BindOnce(&VeloNetworkService::OnFetchComplete,
                     weak_factory_.GetWeakPtr(), request_id, url),
      network::SimpleURLLoader::kMaxBoundedStringDownloadSize);
}

void VeloNetworkService::OnFetchComplete(int request_id,
                                         std::string url,
                                         std::optional<std::string> body) {
  int net_error = net::ERR_FAILED;
  int status_code = 0;
  GURL final_url(url);

  auto it = pending_requests_.find(request_id);
  if (it != pending_requests_.end()) {
    net_error = it->second->NetError();
    const network::mojom::URLResponseHead* info = it->second->ResponseInfo();
    if (info && info->headers) {
      status_code = info->headers->response_code();
    }
    final_url = it->second->GetFinalURL();
    pending_requests_.erase(it);
  }

  DispatchResponse(request_id, final_url.spec(), net_error, status_code,
                   body ? &body.value() : nullptr);
}

void VeloNetworkService::DispatchResponse(int request_id,
                                          const std::string& url,
                                          int net_error,
                                          int status_code,
                                          const std::string* body) {
  base::Value::Dict payload;
  payload.Set("request_id", request_id);
  payload.Set("url", url);
  payload.Set("net_error", net_error);
  payload.Set("status", status_code);
  payload.Set("body_size", body ? static_cast<int>(body->size()) : 0);
  if (body && !body->empty()) {
    // 只带前缀做验证，避免把整页 body 塞进事件。
    payload.Set("body_prefix", body->substr(0, 200));
  }

  std::string json;
  base::JSONWriter::Write(payload, &json);
  dispatcher_->Dispatch("net.http.response", json);
}

network::mojom::NetworkContext* VeloNetworkService::GetNetworkContext() {
  VeloBrowserMainParts* parts = VeloContentBrowserClient::GetBrowserMainParts();
  if (!parts) {
    return nullptr;
  }
  content::BrowserContext* context = parts->GetBrowserContext();
  if (!context) {
    return nullptr;
  }
  content::StoragePartition* partition = context->GetDefaultStoragePartition();
  if (!partition) {
    return nullptr;
  }
  return partition->GetNetworkContext();
}

void VeloNetworkService::ConnectWebSocket(int connection_id,
                                          const std::string& url) {
  network::mojom::NetworkContext* context = GetNetworkContext();
  if (!context) {
    base::Value::Dict payload;
    payload.Set("connection_id", connection_id);
    payload.Set("state", "error");
    std::string json;
    base::JSONWriter::Write(payload, &json);
    dispatcher_->Dispatch("net.ws.state", json);
    return;
  }

  auto client = std::make_unique<VeloWebSocketClient>(dispatcher_, connection_id);
  VeloWebSocketClient* client_ptr = client.get();
  websockets_[connection_id] = std::move(client);
  client_ptr->Connect(context, GURL(url));
}

void VeloNetworkService::SendWebSocketText(int connection_id,
                                           const std::string& text) {
  auto it = websockets_.find(connection_id);
  if (it != websockets_.end()) {
    it->second->SendText(text);
  }
}

}  // namespace velo
