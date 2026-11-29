// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_NET_DOWNLOAD_TRANSPORT_H_
#define VELO_CORE_SERVICES_NET_DOWNLOAD_TRANSPORT_H_

#include <cstdint>
#include <map>
#include <string>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "velo/core/services/net/http_transport.h"

namespace velo {

// 一次可续传的文件下载。file_path 是临时文件，offset 之前的内容已经存在。
struct FileDownloadRequest {
  FileDownloadRequest();
  FileDownloadRequest(const FileDownloadRequest&);
  FileDownloadRequest& operator=(const FileDownloadRequest&);
  ~FileDownloadRequest();

  std::string url;
  std::map<std::string, std::string> headers;
  base::FilePath file_path;
  // 从该偏移继续写入；0 表示从头开始。
  int64_t offset = 0;
  // 文件总大小；0 表示未知。
  int64_t expected_size = 0;
  // Range 续传时用于 If-Range 的强校验器（ETag 或 Last-Modified）。
  std::string if_range;
};

using DownloadProgressCallback =
    base::RepeatingCallback<void(int64_t downloaded_bytes, int64_t total_bytes)>;

// 文件下载传输接口。实现负责异步下载，并在调用方 Sequence 上回调。
class DownloadTransport {
 public:
  virtual ~DownloadTransport() = default;

  // 返回可用于 Cancel 的请求 id。
  virtual uint64_t DownloadFile(FileDownloadRequest request,
                                DownloadProgressCallback progress,
                                HttpCallback callback) = 0;
  virtual void Cancel(uint64_t request_id) = 0;
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_NET_DOWNLOAD_TRANSPORT_H_
