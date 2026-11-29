// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/chromium/network/chromium_download_transport.h"

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/strings/string_util.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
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

constexpr size_t kCopyBufferSize = 64 * 1024;
constexpr base::TimeDelta kDownloadTimeout = base::Hours(24);

constexpr net::NetworkTrafficAnnotationTag kDownloadTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("velo_file_download", R"(
      semantics {
        sender: "Velo"
        description: "Downloads a file or attachment from the Velo server."
        trigger: "User or the app downloads a file, image, video, or avatar."
        data: "Authenticated file request and byte range headers."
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

base::FilePath RangePathFor(const base::FilePath& file_path) {
  return file_path.AddExtension(FILE_PATH_LITERAL("range"));
}

// 将本次网络响应的临时文件写入调用方的 .part 文件。
// status == 200 或 offset == 0 时直接替换；206 时追加到 offset 之后。
bool InstallRangeFile(const base::FilePath& range_path,
                      const base::FilePath& file_path,
                      int64_t offset,
                      int status_code) {
  if (!base::CreateDirectory(file_path.DirName())) {
    return false;
  }
  if (status_code == 200 || offset == 0) {
    base::File::Error error = base::File::FILE_OK;
    if (!base::ReplaceFile(range_path, file_path, &error)) {
      return false;
    }
    return base::GetFileSize(file_path).has_value();
  }

  base::File target(file_path,
                    base::File::FLAG_OPEN | base::File::FLAG_READ |
                        base::File::FLAG_WRITE);
  base::File source(range_path, base::File::FLAG_OPEN | base::File::FLAG_READ);
  if (!target.IsValid() || !source.IsValid()) {
    return false;
  }
  if (target.GetLength() < offset ||
      target.Seek(base::File::FROM_BEGIN, offset) < 0) {
    return false;
  }

  std::array<uint8_t, kCopyBufferSize> buffer;
  while (true) {
    std::optional<size_t> read = source.ReadAtCurrentPos(buffer);
    if (!read) {
      return false;
    }
    if (*read == 0) {
      break;
    }
    base::span<const uint8_t> chunk =
        base::span<const uint8_t>(buffer).first(*read);
    size_t written = 0;
    while (written < chunk.size()) {
      std::optional<size_t> result =
          target.WriteAtCurrentPos(chunk.subspan(written));
      if (!result || *result == 0) {
        return false;
      }
      written += *result;
    }
  }
  if (!target.Flush()) {
    return false;
  }
  base::DeleteFile(range_path);
  return true;
}

}  // namespace

struct ChromiumDownloadTransport::PendingDownload {
  std::unique_ptr<network::SimpleURLLoader> loader;
  HttpCallback callback;
  DownloadProgressCallback progress;
  FileDownloadRequest request;
  base::FilePath range_path;
  std::map<std::string, std::string> response_headers;
  int status_code = 0;
  int64_t effective_offset = 0;
};

ChromiumDownloadTransport::ChromiumDownloadTransport(
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory)
    : url_loader_factory_(std::move(url_loader_factory)) {}

ChromiumDownloadTransport::~ChromiumDownloadTransport() = default;

uint64_t ChromiumDownloadTransport::DownloadFile(
    FileDownloadRequest request,
    DownloadProgressCallback progress,
    HttpCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  HttpResponse immediately_failed;
  if (!url_loader_factory_) {
    LOG(WARNING) << "[velo.download] no URLLoaderFactory";
    immediately_failed.net_error = net::ERR_FAILED;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&RunCallback, std::move(callback),
                                  std::move(immediately_failed)));
    return 0;
  }

  GURL url(request.url);
  if (!url.is_valid() || request.file_path.empty() || request.offset < 0 ||
      (request.expected_size > 0 &&
       request.offset > request.expected_size)) {
    immediately_failed.net_error = net::ERR_INVALID_ARGUMENT;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&RunCallback, std::move(callback),
                                  std::move(immediately_failed)));
    return 0;
  }

  auto resource_request = std::make_unique<network::ResourceRequest>();
  resource_request->url = url;
  resource_request->method = "GET";
  resource_request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  resource_request->redirect_mode = network::mojom::RedirectMode::kError;
  for (const auto& [name, value] : request.headers) {
    resource_request->headers.SetHeader(name, value);
  }
  if (request.offset > 0 && request.headers.find("Range") ==
                                request.headers.end()) {
    resource_request->headers.SetHeader(
        "Range", "bytes=" + std::to_string(request.offset) + "-");
  }
  if (request.offset > 0 && !request.if_range.empty()) {
    resource_request->headers.SetHeader("If-Range", request.if_range);
  }

  auto loader = network::SimpleURLLoader::Create(
      std::move(resource_request), kDownloadTrafficAnnotation);
  loader->SetAllowHttpErrorResults(true);
  loader->SetAllowPartialResults(true);
  loader->SetTimeoutDuration(kDownloadTimeout);

  const uint64_t request_id = next_request_id_++;
  auto pending = std::make_unique<PendingDownload>();
  pending->callback = std::move(callback);
  pending->progress = std::move(progress);
  pending->request = std::move(request);
  pending->range_path = RangePathFor(pending->request.file_path);
  pending->effective_offset = pending->request.offset;
  PendingDownload* pending_ptr = pending.get();
  pending_[request_id] = std::move(pending);

  network::SimpleURLLoader* loader_ptr = loader.get();
  pending_ptr->loader = std::move(loader);
  loader_ptr->SetOnResponseStartedCallback(base::BindOnce(
      [](uint64_t request_id, base::WeakPtr<ChromiumDownloadTransport> owner,
         const GURL& /*final_url*/,
         const network::mojom::URLResponseHead& response_head) {
        if (!owner) {
          return;
        }
        std::map<std::string, std::string> headers;
        if (response_head.headers) {
          size_t iter = 0;
          std::string name;
          std::string value;
          while (response_head.headers->EnumerateHeaderLines(&iter, &name,
                                                             &value)) {
            headers[base::ToLowerASCII(name)] = value;
          }
        }
        const int status =
            response_head.headers ? response_head.headers->response_code() : 0;
        owner->OnResponseStarted(request_id, status, std::move(headers));
      },
      request_id, weak_factory_.GetWeakPtr()));
  if (pending_ptr->progress) {
    loader_ptr->SetOnDownloadProgressCallback(base::BindRepeating(
        &ChromiumDownloadTransport::OnDownloadProgress,
        weak_factory_.GetWeakPtr(), request_id));
  }

  LOG(INFO) << "[velo.download] GET " << request.url << " offset="
            << request.offset << " expected=" << request.expected_size;
  loader_ptr->DownloadToFile(
      url_loader_factory_.get(),
      base::BindOnce(&ChromiumDownloadTransport::OnDownloaded,
                     weak_factory_.GetWeakPtr(), request_id),
      pending_ptr->range_path);
  return request_id;
}

void ChromiumDownloadTransport::Cancel(uint64_t request_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto it = pending_.find(request_id);
  if (it == pending_.end()) {
    return;
  }
  base::FilePath range_path = it->second->range_path;
  pending_.erase(it);
  base::ThreadPool::PostTask(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
      base::BindOnce([](base::FilePath path) { base::DeleteFile(path); },
                     std::move(range_path)));
}

ChromiumDownloadTransport::PendingDownload*
ChromiumDownloadTransport::FindPending(uint64_t request_id) {
  auto it = pending_.find(request_id);
  return it == pending_.end() ? nullptr : it->second.get();
}

void ChromiumDownloadTransport::OnResponseStarted(
    uint64_t request_id,
    int status_code,
    std::map<std::string, std::string> headers) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  PendingDownload* pending = FindPending(request_id);
  if (!pending) {
    return;
  }
  pending->status_code = status_code;
  pending->response_headers = std::move(headers);
  if (status_code == 200 && pending->request.offset > 0) {
    // 服务端忽略了 Range；本次响应是完整文件，不能按旧 offset 追加。
    LOG(WARNING) << "[velo.download] server ignored range; replacing file";
    pending->effective_offset = 0;
  }
}

void ChromiumDownloadTransport::OnDownloadProgress(uint64_t request_id,
                                                   uint64_t current_bytes) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  PendingDownload* pending = FindPending(request_id);
  if (!pending || !pending->progress) {
    return;
  }
  const int64_t downloaded =
      pending->effective_offset + static_cast<int64_t>(current_bytes);
  pending->progress.Run(
      pending->request.expected_size > 0
          ? std::min(downloaded, pending->request.expected_size)
          : downloaded,
      pending->request.expected_size > 0 ? pending->request.expected_size
                                         : downloaded);
}

void ChromiumDownloadTransport::OnDownloaded(
    uint64_t request_id,
    base::FilePath range_path) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  PendingDownload* pending = FindPending(request_id);
  if (!pending) {
    return;
  }

  HttpResponse response;
  response.status_code = pending->status_code;
  response.headers = pending->response_headers;
  if (pending->loader) {
    response.net_error = pending->loader->NetError();
  }
  if (range_path.empty()) {
    response.net_error =
        response.net_error == 0 ? net::ERR_FAILED : response.net_error;
  }

  const bool can_install =
      response.net_error == 0 &&
      (response.status_code == 200 || response.status_code == 206) &&
      !range_path.empty();
  if (!can_install) {
    if (!range_path.empty()) {
      base::ThreadPool::PostTask(
          FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
          base::BindOnce([](base::FilePath path) { base::DeleteFile(path); },
                         std::move(range_path)));
    }
    HttpCallback callback = std::move(pending->callback);
    pending->progress.Reset();
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ChromiumDownloadTransport::FinishRequest,
                                  weak_factory_.GetWeakPtr(), request_id,
                                  false, std::move(callback),
                                  std::move(response)));
    return;
  }

  LOG(INFO) << "[velo.download] install range status="
            << response.status_code << " offset=" << pending->request.offset
            << " range_path=" << range_path.value();
  HttpCallback callback = std::move(pending->callback);
  pending->progress.Reset();
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&InstallRangeFile, std::move(range_path),
                     pending->request.file_path, pending->request.offset,
                     response.status_code),
      base::BindPostTask(
          base::SequencedTaskRunner::GetCurrentDefault(),
          base::BindOnce(
              [](base::WeakPtr<ChromiumDownloadTransport> owner,
                 uint64_t request_id, HttpCallback callback,
                 HttpResponse response, bool append_ok) {
                if (owner) {
                  owner->FinishRequest(request_id, append_ok,
                                       std::move(callback),
                                       std::move(response));
                }
              },
              weak_factory_.GetWeakPtr(), request_id, std::move(callback),
              std::move(response))));
}

void ChromiumDownloadTransport::FinishRequest(uint64_t request_id,
                                              bool append_ok,
                                              HttpCallback callback,
                                              HttpResponse response) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  pending_.erase(request_id);
  if (!append_ok && response.net_error == 0) {
    response.net_error = net::ERR_FAILED;
  }
  if (callback) {
    std::move(callback).Run(std::move(response));
  }
}

}  // namespace velo
