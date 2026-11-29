// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_CHROMIUM_NETWORK_CHROMIUM_UPLOAD_TRANSPORT_H_
#define VELO_CORE_CHROMIUM_NETWORK_CHROMIUM_UPLOAD_TRANSPORT_H_

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "velo/core/services/net/upload_transport.h"

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace velo {

// 基于 Chromium Network Service 的文件分块上传实现。
class ChromiumUploadTransport : public UploadTransport {
 public:
  explicit ChromiumUploadTransport(
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory);
  ChromiumUploadTransport(const ChromiumUploadTransport&) = delete;
  ChromiumUploadTransport& operator=(const ChromiumUploadTransport&) = delete;
  ~ChromiumUploadTransport() override;

  // UploadTransport:
  uint64_t UploadFile(FileUploadRequest request,
                      UploadProgressCallback progress,
                      HttpCallback callback) override;
  void Cancel(uint64_t request_id) override;

 private:
  void OnComplete(uint64_t request_id,
                  HttpCallback callback,
                  std::optional<std::string> body);

  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  std::map<uint64_t, std::unique_ptr<network::SimpleURLLoader>> pending_;
  uint64_t next_request_id_ = 1;

  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<ChromiumUploadTransport> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_CORE_CHROMIUM_NETWORK_CHROMIUM_UPLOAD_TRANSPORT_H_
