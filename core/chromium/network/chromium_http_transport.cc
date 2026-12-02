// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/chromium/network/chromium_http_transport.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/string_util.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "net/base/net_errors.h"
#include "net/http/http_request_headers.h"
#include "net/http/http_response_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_request.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl.h"

namespace velo {

namespace {

constexpr size_t kMaxResponseBodySize = 256 * 1024;
constexpr base::TimeDelta kRequestTimeout = base::Seconds(15);

constexpr net::NetworkTrafficAnnotationTag kHttpTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("velo_auth_http", R"(
      semantics {
        sender: "Velo"
        description: "Velo account authentication and session requests."
        trigger: "User signs in or the app restores a session."
        data: "Username, password (register/login only), device metadata, and session token."
        destination: WEBSITE
      }
      policy {
        cookies: "Does not include or store cookies."
        settings: "None."
      }
    )");

void RunCallback(HttpCallback callback, HttpResponse response) {
  std::move(callback).Run(std::move(response));
}

}  // namespace

ChromiumHttpTransport::ChromiumHttpTransport(
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory)
    : url_loader_factory_(std::move(url_loader_factory)) {}

ChromiumHttpTransport::~ChromiumHttpTransport() = default;

void ChromiumHttpTransport::Send(HttpRequest request, HttpCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  HttpResponse immediately_failed;
  if (!url_loader_factory_) {
    LOG(WARNING) << "[velo.auth.http] no URLLoaderFactory";
    immediately_failed.net_error = net::ERR_FAILED;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&RunCallback, std::move(callback),
                                  std::move(immediately_failed)));
    return;
  }

  GURL url(request.url);
  if (!url.is_valid()) {
    LOG(WARNING) << "[velo.auth.http] invalid url";
    immediately_failed.net_error = net::ERR_INVALID_URL;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&RunCallback, std::move(callback),
                                  std::move(immediately_failed)));
    return;
  }

  const std::string method =
      request.method.empty() ? "GET" : request.method;
  auto resource_request = std::make_unique<network::ResourceRequest>();
  resource_request->url = url;
  resource_request->method = method;
  // 认证请求不携带页面 Cookie。
  resource_request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  if (!request.follow_redirects) {
    // 不跟随重定向，避免 Authorization 被转发到其他 Origin。
    resource_request->redirect_mode = network::mojom::RedirectMode::kError;
  }
  for (const auto& [name, value] : request.headers) {
    // Content-Type 由 AttachStringForUpload 设置，避免重复。
    if (name == "Content-Type") {
      continue;
    }
    resource_request->headers.SetHeader(name, value);
  }

  auto loader = network::SimpleURLLoader::Create(
      std::move(resource_request), kHttpTrafficAnnotation);
  loader->SetAllowHttpErrorResults(true);
  loader->SetTimeoutDuration(
      request.timeout_seconds > 0
          ? base::Seconds(request.timeout_seconds)
          : kRequestTimeout);

  if (!request.body.empty()) {
    auto content_type = request.headers.find("Content-Type");
    std::string content_type_value =
        content_type != request.headers.end() ? content_type->second
                                              : "application/json";
    loader->AttachStringForUpload(std::move(request.body), content_type_value);
  }


  LOG(INFO) << "[velo.auth.http] " << method << " " << request.url;
  const uint64_t request_id = next_request_id_++;
  network::SimpleURLLoader* loader_ptr = loader.get();
  pending_[request_id] = std::move(loader);

  if (method == "HEAD") {
    loader_ptr->DownloadHeadersOnly(
        url_loader_factory_.get(),
        base::BindOnce(&ChromiumHttpTransport::OnHeadersComplete,
                       weak_factory_.GetWeakPtr(), request_id,
                       std::move(callback)));
    return;
  }
  loader_ptr->DownloadToString(
      url_loader_factory_.get(),
      base::BindOnce(&ChromiumHttpTransport::OnComplete,
                     weak_factory_.GetWeakPtr(), request_id,
                     std::move(callback)),
      kMaxResponseBodySize);
}

void ChromiumHttpTransport::OnHeadersComplete(
    uint64_t request_id,
    HttpCallback callback,
    scoped_refptr<net::HttpResponseHeaders> headers) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  auto it = pending_.find(request_id);
  if (it == pending_.end()) {
    return;
  }

  HttpResponse response;
  response.net_error = it->second->NetError();
  const network::mojom::URLResponseHead* info = it->second->ResponseInfo();
  if (headers) {
    response.status_code = headers->response_code();
    size_t iter = 0;
    std::string name;
    std::string value;
    while (headers->EnumerateHeaderLines(&iter, &name, &value)) {
      response.headers[base::ToLowerASCII(name)] = value;
    }
  } else if (info && info->headers) {
    response.status_code = info->headers->response_code();
    size_t iter = 0;
    std::string name;
    std::string value;
    while (info->headers->EnumerateHeaderLines(&iter, &name, &value)) {
      response.headers[base::ToLowerASCII(name)] = value;
    }
  }
  pending_.erase(it);

  LOG(INFO) << "[velo.auth.http] HEAD done net_error="
            << response.net_error << " status=" << response.status_code;
  std::move(callback).Run(std::move(response));
}

void ChromiumHttpTransport::OnComplete(
    uint64_t request_id,
    HttpCallback callback,
    std::optional<std::string> body) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  auto it = pending_.find(request_id);
  if (it == pending_.end()) {
    return;
  }

  HttpResponse response;
  response.net_error = it->second->NetError();
  const network::mojom::URLResponseHead* info = it->second->ResponseInfo();
  if (info && info->headers) {
    response.status_code = info->headers->response_code();
    size_t iter = 0;
    std::string name;
    std::string value;
    while (info->headers->EnumerateHeaderLines(&iter, &name, &value)) {
      response.headers[base::ToLowerASCII(name)] = value;
    }
  }
  if (body) {
    response.body = std::move(*body);
  }
  pending_.erase(it);

  LOG(INFO) << "[velo.auth.http] done net_error=" << response.net_error
            << " status=" << response.status_code
            << " body_bytes=" << response.body.size();
  std::move(callback).Run(std::move(response));
}

}  // namespace velo
