// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_UPLOAD_UPLOAD_H_
#define VELO_FEATURES_UPLOAD_UPLOAD_H_

#include <cstdint>
#include <string>

#include "base/files/file_path.h"

namespace velo {

enum class UploadKind {
  kImage,
  kVideo,
  kFile,
};

std::string UploadKindToString(UploadKind kind);
UploadKind UploadKindFromString(const std::string& value);

struct UploadSource {
  UploadSource();
  UploadSource(const UploadSource&);
  UploadSource& operator=(const UploadSource&);
  ~UploadSource();

  base::FilePath file_path;
  std::string display_name;
  std::string mime;
  std::string sha256;
  int64_t size_bytes = 0;
};

struct UploadedFile {
  UploadedFile();
  UploadedFile(const UploadedFile&);
  UploadedFile& operator=(const UploadedFile&);
  ~UploadedFile();

  std::string id;
  std::string mime;
  UploadKind kind = UploadKind::kFile;
  int64_t size_bytes = 0;
  std::string sha256;
  std::string content_url;
};

// 客户端本地上传任务。status 使用 queued/hashing/creating/uploading/
// completing/failed/completed/canceled。
struct UploadJob {
  UploadJob();
  UploadJob(const UploadJob&);
  UploadJob& operator=(const UploadJob&);
  ~UploadJob();

  int64_t id = 0;
  std::string source_path;
  std::string display_name;
  std::string mime;
  std::string sha256;
  int64_t size_bytes = 0;
  std::string server_upload_id;
  int64_t chunk_size = 0;
  int64_t uploaded_bytes = 0;
  std::string status = "queued";
  int32_t attempts = 0;
  int64_t created_at_ms = 0;
  int64_t expires_at_ms = 0;
};

}  // namespace velo

#endif  // VELO_FEATURES_UPLOAD_UPLOAD_H_
