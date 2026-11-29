// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_DOWNLOAD_DOWNLOAD_CACHE_H_
#define VELO_FEATURES_DOWNLOAD_DOWNLOAD_CACHE_H_

#include <cstdint>
#include <vector>

#include "base/files/file_path.h"
#include "base/time/time.h"

namespace velo {

// 按总大小和最后修改时间清理客户端下载缓存。
// protected_paths 中的文件（活动下载的目标、.part、.range）不会被删除。
void EnforceDownloadCache(const base::FilePath& cache_dir,
                          int64_t max_cache_bytes,
                          base::TimeDelta cache_ttl,
                          std::vector<base::FilePath> protected_paths);

}  // namespace velo

#endif  // VELO_FEATURES_DOWNLOAD_DOWNLOAD_CACHE_H_
