// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_DOWNLOAD_DOWNLOAD_H_
#define VELO_FEATURES_DOWNLOAD_DOWNLOAD_H_

#include <cstdint>
#include <string>

#include "base/files/file_path.h"

namespace velo {

// 一次文件下载请求。content_url 可以是服务端返回的相对路径，也可以是绝对 URL。
struct DownloadRequest {
  DownloadRequest();
  DownloadRequest(const DownloadRequest&);
  DownloadRequest& operator=(const DownloadRequest&);
  ~DownloadRequest();

  std::string file_id;
  std::string content_url;
  std::string display_name;
  std::string mime;
  std::string kind;
  std::string sha256;
  // 文件表示形式：original / thumb / preview / cover / avatar 等。
  std::string variant = "original";
  int64_t size_bytes = 0;
  base::FilePath destination_path;
  // 为 true 时，目标路径应位于 DownloadOptions::cache_dir 下，完成/命中后
  // 会参与客户端缓存容量与时间淘汰。
  bool cache = false;
};

struct DownloadedFile {
  DownloadedFile();
  DownloadedFile(const DownloadedFile&);
  DownloadedFile& operator=(const DownloadedFile&);
  ~DownloadedFile();

  std::string file_id;
  std::string mime;
  std::string kind;
  std::string variant;
  int64_t size_bytes = 0;
  std::string sha256;
  base::FilePath local_path;
};

// 客户端本地下载任务。status 使用 queued/verifying/downloading/failed/
// completed/canceled。
struct DownloadJob {
  DownloadJob();
  DownloadJob(const DownloadJob&);
  DownloadJob& operator=(const DownloadJob&);
  ~DownloadJob();

  int64_t id = 0;
  std::string file_id;
  std::string content_url;
  std::string display_name;
  std::string mime;
  std::string kind;
  std::string sha256;
  std::string variant = "original";
  int64_t size_bytes = 0;
  std::string destination_path;
  int64_t downloaded_bytes = 0;
  std::string status = "queued";
  int32_t attempts = 0;
  int64_t created_at_ms = 0;
  bool cache = false;
  std::string etag;
  std::string last_modified;
};

}  // namespace velo

#endif  // VELO_FEATURES_DOWNLOAD_DOWNLOAD_H_
