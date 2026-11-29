// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_ANDROID_STORAGE_SQLITE_DOWNLOAD_STORE_H_
#define VELO_PLATFORM_ANDROID_STORAGE_SQLITE_DOWNLOAD_STORE_H_

#include <memory>

#include "base/files/file_path.h"
#include "base/memory/ref_counted.h"
#include "base/task/sequenced_task_runner.h"
#include "velo/features/download/download_store.h"

namespace velo {

// download_jobs 的异步 SQLite 实现。
class SQLiteDownloadStore : public DownloadStore {
 public:
  explicit SQLiteDownloadStore(base::FilePath db_path);
  SQLiteDownloadStore(const SQLiteDownloadStore&) = delete;
  SQLiteDownloadStore& operator=(const SQLiteDownloadStore&) = delete;
  ~SQLiteDownloadStore() override;

  // DownloadStore:
  void Initialize(BoolCallback callback) override;
  void SaveJob(DownloadJob job) override;
  void DeleteJob(int64_t job_id) override;
  void LoadPending(JobsCallback callback) override;

 private:
  class Core;

  scoped_refptr<Core> core_;
  scoped_refptr<base::SequencedTaskRunner> task_runner_;
};

}  // namespace velo

#endif  // VELO_PLATFORM_ANDROID_STORAGE_SQLITE_DOWNLOAD_STORE_H_
