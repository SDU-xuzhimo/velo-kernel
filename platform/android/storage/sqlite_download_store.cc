// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/android/storage/sqlite_download_store.h"

#include <optional>
#include <set>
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

constexpr char kDownloadJobsSchema[] = R"(
CREATE TABLE IF NOT EXISTS download_jobs (
  id INTEGER PRIMARY KEY,
  file_id TEXT NOT NULL,
  content_url TEXT NOT NULL,
  display_name TEXT NOT NULL,
  mime TEXT NOT NULL,
  kind TEXT NOT NULL,
  sha256 TEXT NOT NULL,
  variant TEXT NOT NULL DEFAULT 'original',
  size_bytes INTEGER NOT NULL,
  destination_path TEXT NOT NULL,
  downloaded_bytes INTEGER NOT NULL DEFAULT 0,
  status TEXT NOT NULL,
  attempts INTEGER NOT NULL DEFAULT 0,
  created_at_ms INTEGER NOT NULL,
  cache INTEGER NOT NULL DEFAULT 0,
  etag TEXT NOT NULL DEFAULT '',
  last_modified TEXT NOT NULL DEFAULT ''
)
)";

constexpr char kSaveJobSql[] = R"(
INSERT OR REPLACE INTO download_jobs
  (id, file_id, content_url, display_name, mime, kind, sha256, variant,
   size_bytes, destination_path, downloaded_bytes, status, attempts,
   created_at_ms, cache, etag, last_modified)
VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
)";

constexpr char kDeleteJobSql[] = "DELETE FROM download_jobs WHERE id = ?";
constexpr char kLoadPendingSql[] = R"(
SELECT id, file_id, content_url, display_name, mime, kind, sha256, variant,
       size_bytes, destination_path, downloaded_bytes, status, attempts,
       created_at_ms, cache, etag, last_modified
FROM download_jobs
WHERE status NOT IN ('completed', 'canceled')
ORDER BY id
)";

}  // namespace

class SQLiteDownloadStore::Core
    : public base::RefCountedThreadSafe<SQLiteDownloadStore::Core> {
 public:
  explicit Core(base::FilePath db_path) : db_path_(std::move(db_path)) {}

  void Initialize(BoolCallback callback);
  void SaveJob(DownloadJob job);
  void DeleteJob(int64_t job_id);
  void LoadPending(JobsCallback callback);

 private:
  friend class base::RefCountedThreadSafe<SQLiteDownloadStore::Core>;
  ~Core() = default;

  bool InitializeSync();
  bool CreateSchema();
  bool MigrateSchema();

  base::FilePath db_path_;
  sql::Database db_{sql::Database::Tag("VeloDownloads")};
  sql::MetaTable meta_table_;
  bool initialized_ = false;
};

void SQLiteDownloadStore::Core::Initialize(BoolCallback callback) {
  std::move(callback).Run(InitializeSync());
}

bool SQLiteDownloadStore::Core::InitializeSync() {
  if (initialized_) {
    return true;
  }
  if (db_path_.empty() || !base::CreateDirectory(db_path_.DirName())) {
    LOG(ERROR) << "[velo.download] cannot create download db directory";
    return false;
  }
  if (!db_.Open(db_path_)) {
    LOG(ERROR) << "[velo.download] cannot open download db";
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

bool SQLiteDownloadStore::Core::CreateSchema() {
  return db_.Execute(kDownloadJobsSchema) && MigrateSchema();
}

bool SQLiteDownloadStore::Core::MigrateSchema() {
  std::set<std::string> columns;
  sql::Statement statement(
      db_.GetUniqueStatement("PRAGMA table_info(download_jobs)"));
  while (statement.is_valid() && statement.Step()) {
    columns.insert(statement.ColumnString(1));
  }
  if (!columns.contains("cache") &&
      !db_.Execute(
          "ALTER TABLE download_jobs ADD COLUMN cache INTEGER NOT NULL DEFAULT 0")) {
    return false;
  }
  if (!columns.contains("etag") &&
      !db_.Execute(
          "ALTER TABLE download_jobs ADD COLUMN etag TEXT NOT NULL DEFAULT ''")) {
    return false;
  }
  if (!columns.contains("last_modified") &&
      !db_.Execute(
          "ALTER TABLE download_jobs ADD COLUMN last_modified TEXT NOT NULL DEFAULT ''")) {
    return false;
  }
  if (!columns.contains("variant") &&
      !db_.Execute(
          "ALTER TABLE download_jobs ADD COLUMN variant TEXT NOT NULL DEFAULT 'original'")) {
    return false;
  }
  return true;
}

void SQLiteDownloadStore::Core::SaveJob(DownloadJob job) {
  if (!InitializeSync() || job.id <= 0) {
    return;
  }
  sql::Statement statement(db_.GetUniqueStatement(kSaveJobSql));
  if (!statement.is_valid()) {
    return;
  }
  statement.BindInt64(0, job.id);
  statement.BindString(1, job.file_id);
  statement.BindString(2, job.content_url);
  statement.BindString(3, job.display_name);
  statement.BindString(4, job.mime);
  statement.BindString(5, job.kind);
  statement.BindString(6, job.sha256);
  statement.BindString(7, job.variant);
  statement.BindInt64(8, job.size_bytes);
  statement.BindString(9, job.destination_path);
  statement.BindInt64(10, job.downloaded_bytes);
  statement.BindString(11, job.status);
  statement.BindInt(12, job.attempts);
  statement.BindInt64(13, job.created_at_ms);
  statement.BindInt(14, job.cache ? 1 : 0);
  statement.BindString(15, job.etag);
  statement.BindString(16, job.last_modified);
  statement.Run();
}

void SQLiteDownloadStore::Core::DeleteJob(int64_t job_id) {
  if (!InitializeSync()) {
    return;
  }
  sql::Statement statement(db_.GetUniqueStatement(kDeleteJobSql));
  if (statement.is_valid()) {
    statement.BindInt64(0, job_id);
    statement.Run();
  }
}

void SQLiteDownloadStore::Core::LoadPending(JobsCallback callback) {
  std::vector<DownloadJob> jobs;
  if (InitializeSync()) {
    sql::Statement statement(db_.GetUniqueStatement(kLoadPendingSql));
    while (statement.is_valid() && statement.Step()) {
      DownloadJob job;
      job.id = statement.ColumnInt64(0);
      job.file_id = statement.ColumnString(1);
      job.content_url = statement.ColumnString(2);
      job.display_name = statement.ColumnString(3);
      job.mime = statement.ColumnString(4);
      job.kind = statement.ColumnString(5);
      job.sha256 = statement.ColumnString(6);
      job.variant = statement.ColumnString(7);
      job.size_bytes = statement.ColumnInt64(8);
      job.destination_path = statement.ColumnString(9);
      job.downloaded_bytes = statement.ColumnInt64(10);
      job.status = statement.ColumnString(11);
      job.attempts = statement.ColumnInt(12);
      job.created_at_ms = statement.ColumnInt64(13);
      job.cache = statement.ColumnInt(14) != 0;
      job.etag = statement.ColumnString(15);
      job.last_modified = statement.ColumnString(16);
      jobs.push_back(std::move(job));
    }
  }
  std::move(callback).Run(std::move(jobs));
}

SQLiteDownloadStore::SQLiteDownloadStore(base::FilePath db_path)
    : core_(base::MakeRefCounted<Core>(std::move(db_path))),
      task_runner_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE})) {}

SQLiteDownloadStore::~SQLiteDownloadStore() {
  if (task_runner_ && core_) {
    task_runner_->ReleaseSoon(FROM_HERE, std::move(core_));
  }
}

void SQLiteDownloadStore::Initialize(BoolCallback callback) {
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

void SQLiteDownloadStore::SaveJob(DownloadJob job) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, DownloadJob job) {
            core->SaveJob(std::move(job));
          },
          std::move(core), std::move(job)));
}

void SQLiteDownloadStore::DeleteJob(int64_t job_id) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, int64_t job_id) {
            core->DeleteJob(job_id);
          },
          std::move(core), job_id));
}

void SQLiteDownloadStore::LoadPending(JobsCallback callback) {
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
