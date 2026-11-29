// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_NET_UPLOAD_TRANSPORT_H_
#define VELO_CORE_SERVICES_NET_UPLOAD_TRANSPORT_H_

#include <cstdint>
#include <map>
#include <string>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "velo/core/services/net/http_transport.h"

namespace velo {

// 一次文件分块上传。offset/length 由 UploadManager 计算。
struct FileUploadRequest {
  FileUploadRequest();
  FileUploadRequest(const FileUploadRequest&);
  FileUploadRequest& operator=(const FileUploadRequest&);
  ~FileUploadRequest();

  std::string method = "PUT";
  std::string url;
  std::map<std::string, std::string> headers;
  base::FilePath file_path;
  std::string content_type = "application/octet-stream";
  uint64_t offset = 0;
  // 0 表示从 offset 到文件末尾。
  uint64_t length = 0;
};

using UploadProgressCallback =
    base::RepeatingCallback<void(int64_t uploaded_bytes, int64_t total_bytes)>;

// 文件上传传输接口。实现负责异步上传，并在调用方 Sequence 上回调。
class UploadTransport {
 public:
  virtual ~UploadTransport() = default;

  // 返回可用于 Cancel 的请求 id。
  virtual uint64_t UploadFile(FileUploadRequest request,
                              UploadProgressCallback progress,
                              HttpCallback callback) = 0;
  virtual void Cancel(uint64_t request_id) = 0;
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_NET_UPLOAD_TRANSPORT_H_
