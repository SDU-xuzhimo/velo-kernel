// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/chromium/network/chromium_upload_transport.h"

#include <limits>
#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "net/base/net_errors.h"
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
constexpr base::TimeDelta kUploadTimeout = base::Minutes(30);

constexpr net::NetworkTrafficAnnotationTag kUploadTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("velo_file_upload", R"(
      semantics {
        sender: "Velo"
        description: "Uploads a file chunk to the Velo server."
        trigger: "User selects or captures a file."
        data: "File content, authenticated metadata, and upload range headers."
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

ChromiumUploadTransport::ChromiumUploadTransport(
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory)
    : url_loader_factory_(std::move(url_loader_factory)) {}

ChromiumUploadTransport::~ChromiumUploadTransport() = default;

uint64_t ChromiumUploadTransport::UploadFile(FileUploadRequest request,
                                             UploadProgressCallback progress,
                                             HttpCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  HttpResponse immediately_failed;
  if (!url_loader_factory_) {
    LOG(WARNING) << "[velo.upload] no URLLoaderFactory";
    immediately_failed.net_error = net::ERR_FAILED;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&RunCallback, std::move(callback),
                                  std::move(immediately_failed)));
    return 0;
  }

  GURL url(request.url);
  if (!url.is_valid()) {
    immediately_failed.net_error = net::ERR_INVALID_URL;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&RunCallback, std::move(callback),
                                  std::move(immediately_failed)));
    return 0;
  }

  auto resource_request = std::make_unique<network::ResourceRequest>();
  resource_request->url = url;
  resource_request->method = request.method.empty() ? "PUT" : request.method;
  resource_request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  resource_request->redirect_mode = network::mojom::RedirectMode::kError;
  for (const auto& [name, value] : request.headers) {
    if (name == "Content-Type") {
      continue;
    }
    resource_request->headers.SetHeader(name, value);
  }

  auto loader = network::SimpleURLLoader::Create(
      std::move(resource_request), kUploadTrafficAnnotation);
  loader->SetAllowHttpErrorResults(true);
  loader->SetTimeoutDuration(kUploadTimeout);
  if (progress) {
    loader->SetOnUploadProgressCallback(
        base::BindRepeating(
            [](UploadProgressCallback progress, uint64_t uploaded,
               uint64_t total) {
              progress.Run(static_cast<int64_t>(uploaded),
                           static_cast<int64_t>(total));
            },
            std::move(progress)));
  }
  loader->AttachFileForUpload(
      request.file_path, request.content_type, request.offset,
      request.length == 0 ? std::numeric_limits<uint64_t>::max()
                          : request.length);

  const uint64_t request_id = next_request_id_++;
  network::SimpleURLLoader* loader_ptr = loader.get();
  pending_[request_id] = std::move(loader);

  LOG(INFO) << "[velo.upload] PUT " << request.url << " offset="
            << request.offset << " length=" << request.length;
  loader_ptr->DownloadToString(
      url_loader_factory_.get(),
      base::BindOnce(&ChromiumUploadTransport::OnComplete,
                     weak_factory_.GetWeakPtr(), request_id,
                     std::move(callback)),
      kMaxResponseBodySize);
  return request_id;
}

void ChromiumUploadTransport::Cancel(uint64_t request_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  pending_.erase(request_id);
}

void ChromiumUploadTransport::OnComplete(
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
  }
  if (body) {
    response.body = std::move(*body);
  }
  pending_.erase(it);

  LOG(INFO) << "[velo.upload] done net_error=" << response.net_error
            << " status=" << response.status_code
            << " body_bytes=" << response.body.size();
  std::move(callback).Run(std::move(response));
}

}  // namespace velo
