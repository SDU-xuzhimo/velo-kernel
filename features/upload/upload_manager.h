// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_UPLOAD_UPLOAD_MANAGER_H_
#define VELO_FEATURES_UPLOAD_UPLOAD_MANAGER_H_

#include <cstdint>
#include <map>
#include <memory>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/net/http_transport.h"
#include "velo/core/services/net/upload_transport.h"
#include "velo/core/services/signaling/session_provider.h"
#include "velo/features/upload/upload.h"
#include "velo/features/upload/upload_store.h"

namespace velo {

// 通用文件上传库：create -> chunk upload -> complete。
// 不感知头像/聊天附件；调用方只拿 file_id。
class UploadManager {
 public:
  using UploadId = uint64_t;

  UploadManager(HttpTransport* http,
                UploadTransport* upload_transport,
                SessionProvider* session,
                EventDispatcher* dispatcher,
                UploadStore* store,
                std::string base_url);
  UploadManager(const UploadManager&) = delete;
  UploadManager& operator=(const UploadManager&) = delete;
  ~UploadManager();

  UploadId StartUpload(UploadSource source);
  void RetryUpload(UploadId upload_id);
  void CancelUpload(UploadId upload_id);
  // 登录后调用，恢复本地未完成的上传任务。
  void RestorePending();

 private:
  struct Job {
    Job();
    ~Job();

    UploadSource source;
    std::string server_upload_id;
    int64_t chunk_size = 0;
    int64_t offset = 0;
    int64_t chunk_start_offset = 0;
    uint64_t active_request_id = 0;
    bool canceled = false;
    bool failed = false;
    bool hash_required = false;
    std::string status = "queued";
    int32_t attempts = 0;
    int32_t retry_count = 0;
    int64_t retry_at_ms = 0;
    int64_t created_at_ms = 0;
    int64_t expires_at_ms = 0;
  };

  Job* FindJob(UploadId upload_id);
  void StartHash(UploadId upload_id);
  void OnHashProgress(UploadId upload_id,
                      int64_t processed_bytes,
                      int64_t total_bytes);
  void OnHashComputed(UploadId upload_id, std::string sha256);
  void ContinueUpload(UploadId upload_id);
  bool MaybeAutoRetry(UploadId upload_id,
                      const HttpResponse& response,
                      const std::string& code,
                      const std::string& message);
  void ScheduleRetryTimer();
  void OnRetryTimer();
  void PersistJob(UploadId upload_id, const char* status);
  void DeletePersistedJob(UploadId upload_id);
  void OnPendingLoaded(std::vector<UploadJob> jobs);
  void CreateRemoteUpload(UploadId upload_id);
  void OnCreateResponse(UploadId upload_id, HttpResponse response);
  void RequestResumeOffset(UploadId upload_id);
  void OnResumeResponse(UploadId upload_id, HttpResponse response);
  void HandleRemoteUploadGone(UploadId upload_id);
  void UploadNextChunk(UploadId upload_id);
  void OnUploadProgress(UploadId upload_id,
                        int64_t uploaded_bytes,
                        int64_t total_bytes);
  void OnChunkResponse(UploadId upload_id, HttpResponse response);
  void CompleteRemoteUpload(UploadId upload_id);
  void OnCompleteResponse(UploadId upload_id, HttpResponse response);
  void Fail(UploadId upload_id,
            const std::string& code,
            const std::string& message);
  void EmitProgress(UploadId upload_id,
                    const char* phase,
                    int64_t phase_done,
                    int64_t phase_total,
                    double phase_progress,
                    double overall_progress);
  void EmitRetrying(UploadId upload_id, int64_t delay_ms);
  void EmitFailed(UploadId upload_id,
                  const std::string& code,
                  const std::string& message);

  raw_ptr<HttpTransport> http_;
  raw_ptr<UploadTransport> upload_transport_;
  raw_ptr<SessionProvider> session_;
  raw_ptr<EventDispatcher> dispatcher_;
  raw_ptr<UploadStore> store_;
  std::string base_url_;
  std::map<UploadId, std::unique_ptr<Job>> jobs_;
  UploadId next_upload_id_ = 1;
  bool restore_started_ = false;
  base::OneShotTimer retry_timer_;
  // 必须是最后一个成员。
  base::WeakPtrFactory<UploadManager> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_FEATURES_UPLOAD_UPLOAD_MANAGER_H_
