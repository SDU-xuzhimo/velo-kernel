// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_OBSERVABILITY_LOGGING_ASYNC_FILE_WRITER_H_
#define VELO_OBSERVABILITY_LOGGING_ASYNC_FILE_WRITER_H_

#include <atomic>
#include <string>

#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "velo/observability/logging/log_sink.h"

namespace velo::vlog {

// 后台线程写文件的 sink：有界队列 + 大小轮转 + 保留期清理。
// 活动文件名形如 <prefix>-<pid>.log，轮转后变成 <prefix>-<pid>-<ts>.log。
class AsyncFileWriter : public LogSink {
 public:
  AsyncFileWriter(const base::FilePath& log_dir, const std::string& file_prefix);
  AsyncFileWriter(const AsyncFileWriter&) = delete;
  AsyncFileWriter& operator=(const AsyncFileWriter&) = delete;
  ~AsyncFileWriter() override;

  // LogSink：任意线程调用，只入队，不阻塞。
  void OnRecord(const LogRecord& record) override;

  // 请求把当前缓冲 flush 到磁盘。
  void Flush();

  void SetMaxFileSize(int64_t bytes) { max_file_size_ = bytes; }
  void SetRetention(base::TimeDelta max_age, int max_files) {
    max_age_ = max_age;
    max_rotated_files_ = max_files;
  }

  int64_t dropped_count() const { return dropped_count_.load(); }

 private:
  void OpenActiveFile();
  void WriteLineOnWriterThread(std::string line);
  void RotateIfNeeded(int64_t incoming);
  void CleanupOldFiles();
  base::FilePath ActivePath() const;

  scoped_refptr<base::SequencedTaskRunner> task_runner_;
  base::FilePath log_dir_;
  std::string file_prefix_;
  base::FilePath active_path_;
  base::File file_;
  int64_t current_size_ = 0;

  int64_t max_file_size_ = 5 * 1024 * 1024;
  int max_rotated_files_ = 5;
  base::TimeDelta max_age_ = base::Days(7);

  static constexpr int64_t kMaxPending = 10000;
  static constexpr int kFlushEvery = 100;

  std::atomic<int64_t> pending_count_{0};
  std::atomic<int64_t> dropped_count_{0};
  int unflushed_ = 0;  // 仅 writer 线程访问。
};

}  // namespace velo::vlog

#endif  // VELO_OBSERVABILITY_LOGGING_ASYNC_FILE_WRITER_H_
