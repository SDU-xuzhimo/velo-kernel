// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_CHROMIUM_NETWORK_CHROMIUM_DOWNLOAD_TRANSPORT_H_
#define VELO_CORE_CHROMIUM_NETWORK_CHROMIUM_DOWNLOAD_TRANSPORT_H_

#include <cstdint>
#include <map>
#include <memory>
#include <string>

#include "base/files/file_path.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "velo/core/services/net/download_transport.h"

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace velo {

// 基于 Chromium Network Service 的可续传文件下载实现。
// 网络响应先写入独立的 .range 临时文件，完成后在 ThreadPool 追加/替换到
// 调用方的 .part 文件，避免在 UI Sequence 上做阻塞文件 IO。
class ChromiumDownloadTransport : public DownloadTransport {
 public:
  explicit ChromiumDownloadTransport(
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory);
  ChromiumDownloadTransport(const ChromiumDownloadTransport&) = delete;
  ChromiumDownloadTransport& operator=(const ChromiumDownloadTransport&) =
      delete;
  ~ChromiumDownloadTransport() override;

  // DownloadTransport:
  uint64_t DownloadFile(FileDownloadRequest request,
                        DownloadProgressCallback progress,
                        HttpCallback callback) override;
  void Cancel(uint64_t request_id) override;

 private:
  struct PendingDownload;

  void OnResponseStarted(uint64_t request_id,
                         int status_code,
                         std::map<std::string, std::string> headers);
  void OnDownloadProgress(uint64_t request_id, uint64_t current_bytes);
  void OnDownloaded(uint64_t request_id, base::FilePath range_path);
  void FinishRequest(uint64_t request_id,
                     bool append_ok,
                     HttpCallback callback,
                     HttpResponse response);
  PendingDownload* FindPending(uint64_t request_id);

  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  std::map<uint64_t, std::unique_ptr<PendingDownload>> pending_;
  uint64_t next_request_id_ = 1;

  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<ChromiumDownloadTransport> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_CORE_CHROMIUM_NETWORK_CHROMIUM_DOWNLOAD_TRANSPORT_H_
