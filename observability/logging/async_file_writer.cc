// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/observability/logging/async_file_writer.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/process/process_handle.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/thread_pool.h"
#include "base/task/task_traits.h"
#include "velo/observability/logging/vlog_formatter.h"

namespace velo::vlog {

AsyncFileWriter::AsyncFileWriter(const base::FilePath& log_dir,
                                 const std::string& file_prefix)
    : log_dir_(log_dir), file_prefix_(file_prefix) {
  active_path_ = ActivePath();
  task_runner_ = base::ThreadPool::CreateSequencedTaskRunner(
      {base::TaskPriority::BEST_EFFORT,
       base::TaskShutdownBehavior::BLOCK_SHUTDOWN, base::MayBlock()});
  task_runner_->PostTask(
      FROM_HERE, base::BindOnce(&AsyncFileWriter::OpenActiveFile,
                                base::Unretained(this)));
}

AsyncFileWriter::~AsyncFileWriter() = default;

void AsyncFileWriter::OnRecord(const LogRecord& record) {
  // 有界队列：满了就丢弃（计数），绝不阻塞业务线程。
  const int64_t pending = pending_count_.fetch_add(1, std::memory_order_relaxed);
  if (pending >= kMaxPending) {
    pending_count_.fetch_sub(1, std::memory_order_relaxed);
    dropped_count_.fetch_add(1, std::memory_order_relaxed);
    return;
  }

  std::string line = FormatLogRecord(record);
  task_runner_->PostTask(
      FROM_HERE, base::BindOnce(&AsyncFileWriter::WriteLineOnWriterThread,
                                base::Unretained(this), std::move(line)));
}

void AsyncFileWriter::Flush() {
  task_runner_->PostTask(
      FROM_HERE, base::BindOnce(
                     [](AsyncFileWriter* self) {
                       if (self->file_.IsValid()) {
                         self->file_.Flush();
                       }
                     },
                     base::Unretained(this)));
}

base::FilePath AsyncFileWriter::ActivePath() const {
  return log_dir_.Append(file_prefix_ + "-" +
                         base::NumberToString(base::GetCurrentProcId()) +
                         ".log");
}

void AsyncFileWriter::OpenActiveFile() {
  base::CreateDirectory(log_dir_);
  file_.Initialize(active_path_,
                   base::File::FLAG_OPEN_ALWAYS | base::File::FLAG_WRITE |
                       base::File::FLAG_APPEND);
  current_size_ = file_.IsValid() ? file_.GetLength() : 0;
  LOG(INFO) << "[velo] vlog file "
            << (file_.IsValid() ? "opened: " : "FAILED: ")
            << active_path_.value() << " size=" << current_size_;
  CleanupOldFiles();
}

void AsyncFileWriter::WriteLineOnWriterThread(std::string line) {
  if (!file_.IsValid()) {
    OpenActiveFile();
  }
  if (!file_.IsValid()) {
    pending_count_.fetch_sub(1, std::memory_order_relaxed);
    return;
  }

  RotateIfNeeded(static_cast<int64_t>(line.size()));

  std::optional<size_t> written =
      file_.WriteAtCurrentPos(base::as_byte_span(line));
  if (written.has_value() && *written > 0) {
    current_size_ += static_cast<int64_t>(*written);
    ++unflushed_;
    if (unflushed_ >= kFlushEvery) {
      file_.Flush();
      unflushed_ = 0;
    }
  }

  pending_count_.fetch_sub(1, std::memory_order_relaxed);
}

void AsyncFileWriter::RotateIfNeeded(int64_t incoming) {
  if (current_size_ == 0 || current_size_ + incoming <= max_file_size_) {
    return;
  }

  file_.Flush();
  file_.Close();

  base::FilePath rotated = active_path_.InsertBeforeExtensionASCII(
      "-" + base::NumberToString(base::Time::Now().InMillisecondsSinceUnixEpoch()));
  base::Move(active_path_, rotated);

  OpenActiveFile();
}

void AsyncFileWriter::CleanupOldFiles() {
  const base::Time now = base::Time::Now();
  std::vector<std::pair<base::FilePath, base::Time>> files;

  base::FileEnumerator enumerator(log_dir_, /*recursive=*/false,
                                  base::FileEnumerator::FILES,
                                  file_prefix_ + "-*");
  for (base::FilePath path = enumerator.Next(); !path.empty();
       path = enumerator.Next()) {
    if (path == active_path_) {
      continue;
    }
    files.emplace_back(path, enumerator.GetInfo().GetLastModifiedTime());
  }

  std::sort(files.begin(), files.end(),
            [](const auto& a, const auto& b) { return a.second < b.second; });

  const int to_delete = static_cast<int>(files.size()) - max_rotated_files_;
  for (size_t i = 0; i < files.size(); ++i) {
    const bool too_old = (now - files[i].second) > max_age_;
    const bool exceed_count = static_cast<int>(i) < to_delete;
    if (too_old || exceed_count) {
      base::DeleteFile(files[i].first);
    }
  }
}

}  // namespace velo::vlog
