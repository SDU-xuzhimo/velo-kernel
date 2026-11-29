// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_ANDROID_STORAGE_SQLITE_UPLOAD_STORE_H_
#define VELO_PLATFORM_ANDROID_STORAGE_SQLITE_UPLOAD_STORE_H_

#include <memory>

#include "base/files/file_path.h"
#include "base/memory/ref_counted.h"
#include "base/task/sequenced_task_runner.h"
#include "velo/features/upload/upload_store.h"

namespace velo {

// upload_jobs 的异步 SQLite 实现。
class SQLiteUploadStore : public UploadStore {
 public:
  explicit SQLiteUploadStore(base::FilePath db_path);
  SQLiteUploadStore(const SQLiteUploadStore&) = delete;
  SQLiteUploadStore& operator=(const SQLiteUploadStore&) = delete;
  ~SQLiteUploadStore() override;

  // UploadStore:
  void Initialize(BoolCallback callback) override;
  void SaveJob(UploadJob job) override;
  void DeleteJob(int64_t job_id) override;
  void LoadPending(JobsCallback callback) override;

 private:
  class Core;

  scoped_refptr<Core> core_;
  scoped_refptr<base::SequencedTaskRunner> task_runner_;
};

}  // namespace velo

#endif  // VELO_PLATFORM_ANDROID_STORAGE_SQLITE_UPLOAD_STORE_H_
