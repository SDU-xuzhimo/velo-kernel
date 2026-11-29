// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/android/storage/sqlite_upload_store.h"

#include <optional>
#include <utility>

#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/task/bind_post_task.h"
#include "base/task/thread_pool.h"
#include "sql/database.h"
#include "sql/meta_table.h"
#include "sql/statement.h"

namespace velo {

namespace {

constexpr char kUploadJobsSchema[] = R"(
CREATE TABLE IF NOT EXISTS upload_jobs (
  id INTEGER PRIMARY KEY,
  source_path TEXT NOT NULL,
  display_name TEXT NOT NULL,
  mime TEXT NOT NULL,
  sha256 TEXT NOT NULL,
  size_bytes INTEGER NOT NULL,
  server_upload_id TEXT NOT NULL DEFAULT '',
  chunk_size INTEGER NOT NULL DEFAULT 0,
  uploaded_bytes INTEGER NOT NULL DEFAULT 0,
  status TEXT NOT NULL,
  attempts INTEGER NOT NULL DEFAULT 0,
  created_at_ms INTEGER NOT NULL,
  expires_at_ms INTEGER NOT NULL
)
)";

constexpr char kSaveJobSql[] = R"(
INSERT OR REPLACE INTO upload_jobs
  (id, source_path, display_name, mime, sha256, size_bytes,
   server_upload_id, chunk_size, uploaded_bytes, status, attempts,
   created_at_ms, expires_at_ms)
VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
)";

constexpr char kDeleteJobSql[] = "DELETE FROM upload_jobs WHERE id = ?";
constexpr char kLoadPendingSql[] = R"(
SELECT id, source_path, display_name, mime, sha256, size_bytes,
       server_upload_id, chunk_size, uploaded_bytes, status, attempts,
       created_at_ms, expires_at_ms
FROM upload_jobs
WHERE status NOT IN ('completed', 'canceled')
ORDER BY id
)";

}  // namespace

class SQLiteUploadStore::Core
    : public base::RefCountedThreadSafe<SQLiteUploadStore::Core> {
 public:
  explicit Core(base::FilePath db_path) : db_path_(std::move(db_path)) {}

  void Initialize(BoolCallback callback);
  void SaveJob(UploadJob job);
  void DeleteJob(int64_t job_id);
  void LoadPending(JobsCallback callback);

 private:
  friend class base::RefCountedThreadSafe<SQLiteUploadStore::Core>;
  ~Core() = default;

  bool InitializeSync();
  bool CreateSchema();

  base::FilePath db_path_;
  sql::Database db_{sql::Database::Tag("VeloUploads")};
  sql::MetaTable meta_table_;
  bool initialized_ = false;
};

void SQLiteUploadStore::Core::Initialize(BoolCallback callback) {
  std::move(callback).Run(InitializeSync());
}

bool SQLiteUploadStore::Core::InitializeSync() {
  if (initialized_) {
    return true;
  }
  if (db_path_.empty() || !base::CreateDirectory(db_path_.DirName())) {
    LOG(ERROR) << "[velo.upload] cannot create upload db directory";
    return false;
  }
  if (!db_.Open(db_path_)) {
    LOG(ERROR) << "[velo.upload] cannot open upload db";
    return false;
  }
  if (!meta_table_.Init(&db_, /*version=*/1, /*compatible_version=*/1)) {
    return false;
  }
  if (!CreateSchema()) {
    return false;
  }
  initialized_ = true;
  return true;
}

bool SQLiteUploadStore::Core::CreateSchema() {
  return db_.Execute(kUploadJobsSchema);
}

void SQLiteUploadStore::Core::SaveJob(UploadJob job) {
  if (!InitializeSync() || job.id <= 0) {
    return;
  }
  sql::Statement statement(db_.GetUniqueStatement(kSaveJobSql));
  if (!statement.is_valid()) {
    return;
  }
  statement.BindInt64(0, job.id);
  statement.BindString(1, job.source_path);
  statement.BindString(2, job.display_name);
  statement.BindString(3, job.mime);
  statement.BindString(4, job.sha256);
  statement.BindInt64(5, job.size_bytes);
  statement.BindString(6, job.server_upload_id);
  statement.BindInt64(7, job.chunk_size);
  statement.BindInt64(8, job.uploaded_bytes);
  statement.BindString(9, job.status);
  statement.BindInt(10, job.attempts);
  statement.BindInt64(11, job.created_at_ms);
  statement.BindInt64(12, job.expires_at_ms);
  statement.Run();
}

void SQLiteUploadStore::Core::DeleteJob(int64_t job_id) {
  if (!InitializeSync()) {
    return;
  }
  sql::Statement statement(db_.GetUniqueStatement(kDeleteJobSql));
  if (statement.is_valid()) {
    statement.BindInt64(0, job_id);
    statement.Run();
  }
}

void SQLiteUploadStore::Core::LoadPending(JobsCallback callback) {
  std::vector<UploadJob> jobs;
  if (InitializeSync()) {
    sql::Statement statement(db_.GetUniqueStatement(kLoadPendingSql));
    while (statement.is_valid() && statement.Step()) {
      UploadJob job;
      job.id = statement.ColumnInt64(0);
      job.source_path = statement.ColumnString(1);
      job.display_name = statement.ColumnString(2);
      job.mime = statement.ColumnString(3);
      job.sha256 = statement.ColumnString(4);
      job.size_bytes = statement.ColumnInt64(5);
      job.server_upload_id = statement.ColumnString(6);
      job.chunk_size = statement.ColumnInt64(7);
      job.uploaded_bytes = statement.ColumnInt64(8);
      job.status = statement.ColumnString(9);
      job.attempts = statement.ColumnInt(10);
      job.created_at_ms = statement.ColumnInt64(11);
      job.expires_at_ms = statement.ColumnInt64(12);
      jobs.push_back(std::move(job));
    }
  }
  std::move(callback).Run(std::move(jobs));
}

SQLiteUploadStore::SQLiteUploadStore(base::FilePath db_path)
    : core_(base::MakeRefCounted<Core>(std::move(db_path))),
      task_runner_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE})) {}

SQLiteUploadStore::~SQLiteUploadStore() {
  if (task_runner_ && core_) {
    task_runner_->ReleaseSoon(FROM_HERE, std::move(core_));
  }
}

void SQLiteUploadStore::Initialize(BoolCallback callback) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, BoolCallback callback) {
            core->Initialize(std::move(callback));
          },
          std::move(core),
          base::BindPostTask(base::SequencedTaskRunner::GetCurrentDefault(),
                             std::move(callback))));
}

void SQLiteUploadStore::SaveJob(UploadJob job) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, UploadJob job) {
            core->SaveJob(std::move(job));
          },
          std::move(core), std::move(job)));
}

void SQLiteUploadStore::DeleteJob(int64_t job_id) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, int64_t job_id) {
            core->DeleteJob(job_id);
          },
          std::move(core), job_id));
}

void SQLiteUploadStore::LoadPending(JobsCallback callback) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, JobsCallback callback) {
            core->LoadPending(std::move(callback));
          },
          std::move(core),
          base::BindPostTask(base::SequencedTaskRunner::GetCurrentDefault(),
                             std::move(callback))));
}

}  // namespace velo
