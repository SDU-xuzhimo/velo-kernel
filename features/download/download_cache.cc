// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/download/download_cache.h"

#include <algorithm>
#include <set>
#include <utility>

#include "base/files/file.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/logging.h"
#include "base/time/time.h"

namespace velo {

namespace {

struct CacheEntry {
  base::FilePath path;
  int64_t size = 0;
  base::Time last_modified;
};

}  // namespace

void EnforceDownloadCache(const base::FilePath& cache_dir,
                          int64_t max_cache_bytes,
                          base::TimeDelta cache_ttl,
                          std::vector<base::FilePath> protected_paths) {
  if (cache_dir.empty() || (!base::DirectoryExists(cache_dir))) {
    return;
  }
  if (max_cache_bytes <= 0 && cache_ttl <= base::TimeDelta()) {
    return;
  }

  std::set<base::FilePath> protected_set;
  for (const auto& path : protected_paths) {
    if (!path.empty()) {
      protected_set.insert(path);
    }
  }

  std::vector<CacheEntry> entries;
  int64_t total_bytes = 0;
  base::FileEnumerator enumerator(cache_dir, /*recursive=*/true,
                                  base::FileEnumerator::FILES);
  for (base::FilePath path = enumerator.Next(); !path.empty();
       path = enumerator.Next()) {
    if (path.MatchesExtension(FILE_PATH_LITERAL(".meta"))) {
      // Metadata sidecars follow their cached file; never evict them alone.
      continue;
    }
    base::File::Info info;
    if (!base::GetFileInfo(path, &info) || info.is_directory) {
      continue;
    }
    total_bytes += info.size;
    entries.push_back({path, info.size, info.last_modified});
  }
  if (entries.empty()) {
    return;
  }

  std::sort(entries.begin(), entries.end(),
            [](const CacheEntry& a, const CacheEntry& b) {
              return a.last_modified < b.last_modified;
            });

  const base::Time now = base::Time::Now();
  const base::Time cutoff = now - cache_ttl;
  const base::Time partial_cutoff = now - base::Hours(24);
  int64_t remaining = total_bytes;
  size_t deleted = 0;
  for (auto it = entries.begin(); it != entries.end();) {
    if (protected_set.contains(it->path)) {
      ++it;
      continue;
    }
    const bool is_partial =
        it->path.MatchesExtension(FILE_PATH_LITERAL(".part")) ||
        it->path.MatchesExtension(FILE_PATH_LITERAL(".range"));
    const bool expired = cache_ttl > base::TimeDelta() &&
                         it->last_modified < cutoff;
    const bool partial_expired =
        is_partial && it->last_modified < partial_cutoff;
    const bool over_limit =
        max_cache_bytes > 0 && remaining > max_cache_bytes;
    if (!expired && !partial_expired && !over_limit) {
      ++it;
      continue;
    }
    if (base::DeleteFile(it->path)) {
      base::DeleteFile(it->path.AddExtension(FILE_PATH_LITERAL("meta")));
      remaining -= it->size;
      deleted++;
      it = entries.erase(it);
    } else {
      ++it;
    }
  }

  if (deleted > 0) {
    LOG(INFO) << "[velo.download] cache evicted " << deleted
              << " files, remaining_bytes=" << remaining;
  }
}

}  // namespace velo
