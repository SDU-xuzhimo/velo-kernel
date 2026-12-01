// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_DOWNLOAD_DOWNLOAD_MANAGER_H_
#define VELO_FEATURES_DOWNLOAD_DOWNLOAD_MANAGER_H_

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/net/download_transport.h"
#include "velo/core/services/net/http_transport.h"
#include "velo/core/services/signaling/session_provider.h"
#include "velo/features/download/download.h"
#include "velo/features/download/download_store.h"

namespace velo {

struct DownloadOptions {
  DownloadOptions();
  DownloadOptions(const DownloadOptions&);
  DownloadOptions& operator=(const DownloadOptions&);
  ~DownloadOptions();

  size_t max_concurrent_downloads = 3;
  int32_t max_retries = 3;
  base::TimeDelta retry_base_delay = base::Seconds(2);
  base::FilePath cache_dir;
  int64_t max_cache_bytes = 512 * 1024 * 1024;
  base::TimeDelta cache_ttl = base::Days(30);
  base::TimeDelta cache_maintenance_interval = base::Minutes(30);
};

// 通用文件下载库：有界并发 + 自动退避重试 + Range/If-Range 续传 +
// 大小/SHA-256 校验 + 可选缓存淘汰，不感知头像/聊天附件。
class DownloadManager {
 public:
  using DownloadId = uint64_t;

  DownloadManager(HttpTransport* http,
                  DownloadTransport* download_transport,
                  SessionProvider* session,
                  EventDispatcher* dispatcher,
                  DownloadStore* store,
                  std::string base_url,
                  DownloadOptions options = {});
  DownloadManager(const DownloadManager&) = delete;
  DownloadManager& operator=(const DownloadManager&) = delete;
  ~DownloadManager();

  DownloadId StartDownload(DownloadRequest request);
  // 只需要 file_id：自动使用 cache_dir、请求服务端元数据并按 file_id 去重。
  DownloadId StartCachedDownload(const std::string& file_id);
  DownloadId StartCachedDownload(const std::string& file_id,
                                 const std::string& variant);
  void SetAccount(const std::string& account_id);
  void RetryDownload(DownloadId download_id);
  void CancelDownload(DownloadId download_id);
  // 取消所有缓存任务并删除本地缓存目录。
  void ClearCache();
  // 登录后调用，恢复本地未完成的下载任务。
  void RestorePending();

 private:
  struct Job {
    Job();
    ~Job();

    DownloadRequest request;
    base::FilePath partial_path;
    int64_t offset = 0;
    int64_t last_persisted_bytes = 0;
    int64_t last_emitted_bytes = 0;
    uint64_t active_request_id = 0;
    bool canceled = false;
    bool failed = false;
    bool active_slot = false;
    std::string status = "queued";
    int32_t attempts = 0;
    int32_t retry_count = 0;
    int64_t retry_at_ms = 0;
    int64_t created_at_ms = 0;
    std::string etag;
    std::string last_modified;
  };

  Job* FindJob(DownloadId download_id);
  void FetchMetadata(DownloadId download_id);
  void OnMetadataResponse(DownloadId download_id, HttpResponse response);
  void LoadCacheMetadata(DownloadId download_id);
  void OnCacheMetadataLoaded(DownloadId download_id, std::string json);
  void WriteCacheMetadata(DownloadId download_id);
  void ResetAccountState();
  void OnCacheCleared(bool deleted);
  base::FilePath CacheRoot() const;
  void PrepareDownload(DownloadId download_id);
  void OnPrepared(DownloadId download_id,
                  bool ok,
                  bool final_ready,
                  bool partial_ready,
                  int64_t partial_size);
  void QueueJob(DownloadId download_id);
  void ScheduleNext();
  void ScheduleRetryTimer();
  void OnRetryTimer();
  void StartNetwork(DownloadId download_id);
  void OnProgress(DownloadId download_id,
                  int64_t downloaded_bytes,
                  int64_t total_bytes);
  void OnResponse(DownloadId download_id, HttpResponse response);
  bool MaybeRetry(DownloadId download_id,
                  const std::string& code,
                  const std::string& message);
  void ReleaseActiveSlot(Job* job);
  void VerifyFile(DownloadId download_id,
                  const base::FilePath& path,
                  bool is_final);
  void OnFileSize(DownloadId download_id,
                  const base::FilePath& path,
                  bool is_final,
                  std::optional<int64_t> size);
  void OnHashComputed(DownloadId download_id,
                      const base::FilePath& path,
                      bool is_final,
                      std::string sha256);
  void OnDeletedForRetry(DownloadId download_id);
  void Finalize(DownloadId download_id,
                const base::FilePath& path,
                bool is_final);
  void OnFinalized(DownloadId download_id, bool ok);
  void Complete(DownloadId download_id);
  void PersistJob(DownloadId download_id, const char* status);
  void DeletePersistedJob(DownloadId download_id);
  void OnPendingLoaded(std::vector<DownloadJob> pending);
  void Fail(DownloadId download_id,
            const std::string& code,
            const std::string& message);
  void EmitProgress(DownloadId download_id);
  void EmitFailed(DownloadId download_id,
                  const std::string& code,
                  const std::string& message);
  void EmitRetrying(DownloadId download_id, int64_t delay_ms);
  void EvictCacheIfNeeded();
  void OnCacheMaintenanceTimer();

  DownloadOptions options_;
  raw_ptr<HttpTransport> http_;
  raw_ptr<DownloadTransport> download_transport_;
  raw_ptr<SessionProvider> session_;
  raw_ptr<EventDispatcher> dispatcher_;
  raw_ptr<DownloadStore> store_;
  std::string base_url_;
  std::map<DownloadId, std::unique_ptr<Job>> jobs_;
  std::map<std::string, DownloadId> cache_jobs_;
  std::string account_id_;
  DownloadId next_download_id_ = 1;
  size_t active_downloads_ = 0;
  bool scheduling_ = false;
  bool restore_started_ = false;
  base::OneShotTimer retry_timer_;
  base::RepeatingTimer cache_timer_;
  // 必须是最后一个成员。
  base::WeakPtrFactory<DownloadManager> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_FEATURES_DOWNLOAD_DOWNLOAD_MANAGER_H_
