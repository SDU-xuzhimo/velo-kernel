// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/upload/upload_manager.h"

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/location.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/time/time.h"
#include "base/task/bind_post_task.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "velo/core/services/net/http_transport.h"
#include "crypto/secure_hash.h"
#include "velo/core/services/net/upload_transport.h"

namespace velo {

namespace {

std::string WriteJson(const base::Value::Dict& dict) {
  std::optional<std::string> json = base::WriteJson(dict);
  return json ? *json : std::string("{}");
}

bool IsValidSha256(const std::string& value) {
  if (value.size() != 64) {
    return false;
  }
  return std::all_of(value.begin(), value.end(), [](char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
           (c >= 'A' && c <= 'F');
  });
}

std::string StripTrailingSlash(std::string value) {
  while (!value.empty() && value.back() == '/') {
    value.pop_back();
  }
  return value;
}

constexpr double kHashProgressWeight = 0.1;

std::string ComputeFileSha256(
    const base::FilePath& path,
    int64_t total_bytes,
    const UploadProgressCallback& progress) {
  base::File file(path, base::File::FLAG_OPEN | base::File::FLAG_READ);
  if (!file.IsValid()) {
    return {};
  }
  std::unique_ptr<crypto::SecureHash> hash =
      crypto::SecureHash::Create(crypto::SecureHash::SHA256);
  std::array<uint8_t, 64 * 1024> buffer;
  int64_t processed = 0;
  int64_t last_reported = 0;
  while (true) {
    std::optional<size_t> read = file.ReadAtCurrentPos(buffer);
    if (!read || *read == 0) {
      break;
    }
    hash->Update(base::span<const uint8_t>(buffer).first(*read));
    processed += static_cast<int64_t>(*read);
    if (progress &&
        (processed - last_reported >= 1024 * 1024 ||
         (total_bytes > 0 && processed >= total_bytes))) {
      last_reported = processed;
      progress.Run(processed, total_bytes);
    }
  }
  if (progress) {
    progress.Run(total_bytes > 0 ? total_bytes : processed,
                 total_bytes > 0 ? total_bytes : processed);
  }
  std::array<uint8_t, 32> digest;
  hash->Finish(digest);
  return base::HexEncode(digest);
}

bool IsTransientUploadResponse(const HttpResponse& response) {
  if (response.net_error != 0) {
    return true;
  }
  return response.status_code == 408 || response.status_code == 425 ||
         response.status_code == 429 ||
         (response.status_code >= 500 && response.status_code <= 599);
}

std::string ErrorCodeFromResponse(const HttpResponse& response) {
  std::optional<base::Value::Dict> root =
      base::JSONReader::ReadDict(response.body, base::JSON_PARSE_RFC);
  const base::Value::Dict* error = root ? root->FindDict("error") : nullptr;
  const std::string* code = error ? error->FindString("code") : nullptr;
  return code ? *code : std::string("upload_http_error");
}

}  // namespace

UploadManager::Job::Job() = default;
UploadManager::Job::~Job() = default;

UploadManager::UploadManager(HttpTransport* http,
                             UploadTransport* upload_transport,
                             SessionProvider* session,
                             EventDispatcher* dispatcher,
                             UploadStore* store,
                             std::string base_url)
    : http_(http),
      upload_transport_(upload_transport),
      session_(session),
      dispatcher_(dispatcher),
      store_(store),
      base_url_(StripTrailingSlash(std::move(base_url))) {
  retry_timer_.SetTaskRunner(base::SequencedTaskRunner::GetCurrentDefault());
}

UploadManager::~UploadManager() {
  retry_timer_.Stop();
  for (auto& [id, job] : jobs_) {
    if (job->active_request_id != 0 && upload_transport_) {
      upload_transport_->Cancel(job->active_request_id);
    }
  }
  jobs_.clear();
}

UploadManager::UploadId UploadManager::StartUpload(UploadSource source) {
  const UploadId upload_id = next_upload_id_++;
  auto job = std::make_unique<Job>();
  job->source = std::move(source);
  jobs_[upload_id] = std::move(job);
  Job* stored = FindJob(upload_id);

  if (!http_ || !upload_transport_ || !session_ || !dispatcher_ ||
      base_url_.empty()) {
    Fail(upload_id, "upload_unavailable", "Upload service is unavailable");
    return upload_id;
  }
  if (!session_->IsLoggedIn() || session_->session_token().empty()) {
    Fail(upload_id, "not_logged_in", "Not logged in");
    return upload_id;
  }
  if (stored->source.file_path.empty() || stored->source.size_bytes <= 0) {
    Fail(upload_id, "invalid_upload_source", "Invalid upload source");
    return upload_id;
  }
  if (stored->source.display_name.empty()) {
    stored->source.display_name =
        stored->source.file_path.BaseName().AsUTF8Unsafe();
  }
  if (stored->source.mime.empty()) {
    stored->source.mime = "application/octet-stream";
  }
  stored->created_at_ms = base::Time::Now().InMillisecondsSinceUnixEpoch();
  stored->hash_required = stored->source.sha256.empty();
  if (stored->source.sha256.empty()) {
    StartHash(upload_id);
    return upload_id;
  }
  if (!IsValidSha256(stored->source.sha256)) {
    Fail(upload_id, "invalid_upload_source", "Invalid SHA-256");
    return upload_id;
  }
  PersistJob(upload_id, "creating");
  CreateRemoteUpload(upload_id);
  return upload_id;
}

void UploadManager::StartHash(UploadId upload_id) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled) {
    return;
  }
  PersistJob(upload_id, "hashing");
  UploadProgressCallback progress = base::BindPostTask(
      base::SequencedTaskRunner::GetCurrentDefault(),
      base::BindRepeating(&UploadManager::OnHashProgress,
                          weak_factory_.GetWeakPtr(), upload_id));
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ComputeFileSha256, job->source.file_path,
                     job->source.size_bytes, std::move(progress)),
      base::BindPostTask(
          base::SequencedTaskRunner::GetCurrentDefault(),
          base::BindOnce(&UploadManager::OnHashComputed,
                         weak_factory_.GetWeakPtr(), upload_id)));
}

void UploadManager::OnHashProgress(UploadId upload_id,
                                   int64_t processed_bytes,
                                   int64_t total_bytes) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled || total_bytes <= 0) {
    return;
  }
  const double phase_progress =
      std::clamp(static_cast<double>(processed_bytes) / total_bytes, 0.0, 1.0);
  EmitProgress(upload_id, "hashing", processed_bytes, total_bytes,
               phase_progress, phase_progress * kHashProgressWeight);
}

void UploadManager::OnHashComputed(UploadId upload_id, std::string sha256) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled) {
    return;
  }
  if (!IsValidSha256(sha256)) {
    Fail(upload_id, "hash_failed", "Failed to hash file");
    return;
  }
  job->source.sha256 = std::move(sha256);
  PersistJob(upload_id, "creating");
  CreateRemoteUpload(upload_id);
}

void UploadManager::RetryUpload(UploadId upload_id) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled) {
    return;
  }
  job->retry_count = 0;
  job->retry_at_ms = 0;
  job->failed = false;
  ContinueUpload(upload_id);
}

void UploadManager::ContinueUpload(UploadId upload_id) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled) {
    return;
  }
  if (job->source.sha256.empty()) {
    StartHash(upload_id);
  } else if (job->server_upload_id.empty()) {
    PersistJob(upload_id, "creating");
    CreateRemoteUpload(upload_id);
  } else {
    PersistJob(upload_id, "uploading");
    RequestResumeOffset(upload_id);
  }
}

bool UploadManager::MaybeAutoRetry(UploadId upload_id,
                                   const HttpResponse& response,
                                   const std::string& code,
                                   const std::string& message) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled || !IsTransientUploadResponse(response) ||
      job->retry_count >= 3) {
    return false;
  }
  job->retry_count++;
  job->failed = false;
  job->status = "queued";
  base::TimeDelta delay = base::Seconds(2) *
                          (int64_t{1} << (job->retry_count - 1));
  if (delay > base::Seconds(30)) {
    delay = base::Seconds(30);
  }
  job->retry_at_ms =
      base::Time::Now().InMillisecondsSinceUnixEpoch() + delay.InMilliseconds();
  PersistJob(upload_id, "queued");
  EmitRetrying(upload_id, delay.InMilliseconds());
  ScheduleRetryTimer();
  return true;
}

void UploadManager::ScheduleRetryTimer() {
  retry_timer_.Stop();
  const int64_t now_ms = base::Time::Now().InMillisecondsSinceUnixEpoch();
  int64_t next_retry = 0;
  for (const auto& [id, job] : jobs_) {
    if (job->canceled || job->failed || job->status != "queued" ||
        job->retry_at_ms <= now_ms) {
      continue;
    }
    if (next_retry == 0 || job->retry_at_ms < next_retry) {
      next_retry = job->retry_at_ms;
    }
  }
  if (next_retry == 0) {
    return;
  }
  retry_timer_.Start(
      FROM_HERE, base::Milliseconds(next_retry - now_ms),
      base::BindOnce(&UploadManager::OnRetryTimer,
                     weak_factory_.GetWeakPtr()));
}

void UploadManager::OnRetryTimer() {
  const int64_t now_ms = base::Time::Now().InMillisecondsSinceUnixEpoch();
  std::vector<UploadId> due;
  for (const auto& [id, job] : jobs_) {
    if (!job->canceled && !job->failed && job->status == "queued" &&
        job->retry_at_ms != 0 && job->retry_at_ms <= now_ms) {
      due.push_back(id);
    }
  }
  for (UploadId id : due) {
    Job* job = FindJob(id);
    if (!job) {
      continue;
    }
    job->retry_at_ms = 0;
    ContinueUpload(id);
  }
  ScheduleRetryTimer();
}

void UploadManager::CancelUpload(UploadId upload_id) {
  Job* job = FindJob(upload_id);
  if (!job) {
    return;
  }
  job->canceled = true;
  if (job->active_request_id != 0 && upload_transport_) {
    upload_transport_->Cancel(job->active_request_id);
  }
  if (http_ && session_ && session_->IsLoggedIn() &&
      !job->server_upload_id.empty()) {
    HttpRequest request;
    request.method = "DELETE";
    request.url = base_url_ + "/uploads/" + job->server_upload_id;
    request.headers["Authorization"] =
        "Bearer " + session_->session_token();
    http_->Send(std::move(request), base::BindOnce([](HttpResponse) {}));
  }
  DeletePersistedJob(upload_id);
  jobs_.erase(upload_id);
  ScheduleRetryTimer();
  base::Value::Dict payload;
  payload.Set("upload_id", static_cast<double>(upload_id));
  dispatcher_->Dispatch("upload.canceled", WriteJson(payload));
}

UploadManager::Job* UploadManager::FindJob(UploadId upload_id) {
  auto it = jobs_.find(upload_id);
  return it == jobs_.end() ? nullptr : it->second.get();
}

void UploadManager::RestorePending() {
  if (!store_ || restore_started_) {
    return;
  }
  restore_started_ = true;
  store_->LoadPending(
      base::BindOnce(&UploadManager::OnPendingLoaded,
                     weak_factory_.GetWeakPtr()));
}

void UploadManager::OnPendingLoaded(std::vector<UploadJob> pending) {
  for (UploadJob& record : pending) {
    if (record.id <= 0 || jobs_.find(record.id) != jobs_.end()) {
      continue;
    }
    // 崩溃包由 Java CrashUploader 在每次启动时重新排队，避免恢复旧任务
    // 造成同一个崩溃包被重复上传。
    if (base::StartsWith(record.display_name, "sktalk-crash-") ||
        record.source_path.find("/crash/") != std::string::npos) {
      store_->DeleteJob(record.id);
      continue;
    }
    next_upload_id_ = std::max<UploadId>(
        next_upload_id_, static_cast<UploadId>(record.id + 1));
    auto job = std::make_unique<Job>();
    job->source.file_path = base::FilePath::FromUTF8Unsafe(record.source_path);
    job->source.display_name = record.display_name;
    job->source.mime = record.mime;
    job->source.sha256 = record.sha256;
    job->source.size_bytes = record.size_bytes;
    job->server_upload_id = record.server_upload_id;
    job->chunk_size = record.chunk_size;
    job->offset = record.uploaded_bytes;
    job->status = record.status;
    job->attempts = record.attempts;
    job->hash_required = record.sha256.empty();
    job->created_at_ms = record.created_at_ms;
    job->expires_at_ms = record.expires_at_ms;
    Job* stored = job.get();
    jobs_[record.id] = std::move(job);
    if (stored->source.file_path.empty() || stored->source.size_bytes <= 0) {
      Fail(record.id, "invalid_upload_source", "Invalid upload source");
      continue;
    }
    if (stored->source.sha256.empty()) {
      StartHash(record.id);
    } else if (stored->server_upload_id.empty()) {
      PersistJob(record.id, "creating");
      CreateRemoteUpload(record.id);
    } else {
      PersistJob(record.id, "uploading");
      RequestResumeOffset(record.id);
    }
  }
}

void UploadManager::PersistJob(UploadId upload_id, const char* status) {
  Job* job = FindJob(upload_id);
  if (!store_ || !job) {
    return;
  }
  job->status = status;
  UploadJob record;
  record.id = static_cast<int64_t>(upload_id);
  record.source_path = job->source.file_path.AsUTF8Unsafe();
  record.display_name = job->source.display_name;
  record.mime = job->source.mime;
  record.sha256 = job->source.sha256;
  record.size_bytes = job->source.size_bytes;
  record.server_upload_id = job->server_upload_id;
  record.chunk_size = job->chunk_size;
  record.uploaded_bytes = job->offset;
  record.status = job->status;
  record.attempts = job->attempts;
  record.created_at_ms = job->created_at_ms;
  record.expires_at_ms = job->expires_at_ms;
  store_->SaveJob(std::move(record));
}

void UploadManager::DeletePersistedJob(UploadId upload_id) {
  if (store_) {
    store_->DeleteJob(static_cast<int64_t>(upload_id));
  }
}

void UploadManager::CreateRemoteUpload(UploadId upload_id) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled) {
    return;
  }
  base::Value::Dict body;
  body.Set("filename", job->source.display_name);
  body.Set("mime", job->source.mime);
  body.Set("size", static_cast<double>(job->source.size_bytes));
  body.Set("sha256", job->source.sha256);

  HttpRequest request;
  request.method = "POST";
  request.url = base_url_ + "/uploads";
  request.headers["Authorization"] =
      "Bearer " + session_->session_token();
  request.headers["Content-Type"] = "application/json";
  request.body = WriteJson(body);
  http_->Send(
      std::move(request),
      base::BindOnce(&UploadManager::OnCreateResponse,
                     weak_factory_.GetWeakPtr(), upload_id));
}

void UploadManager::OnCreateResponse(UploadId upload_id,
                                     HttpResponse response) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled) {
    return;
  }
  if (response.net_error != 0 || response.status_code != 201) {
    const std::string code = response.net_error != 0
                                 ? "network_error"
                                 : ErrorCodeFromResponse(response);
    if (MaybeAutoRetry(upload_id, response, code,
                       "Failed to create upload")) {
      return;
    }
    Fail(upload_id, code, "Failed to create upload");
    return;
  }
  std::optional<base::Value::Dict> root =
      base::JSONReader::ReadDict(response.body, base::JSON_PARSE_RFC);
  if (!root) {
    Fail(upload_id, "invalid_upload_response", "Invalid upload response");
    return;
  }
  const std::string* server_upload_id = root->FindString("upload_id");
  const std::optional<double> chunk_size = root->FindDouble("chunk_size");
  if (!server_upload_id || !chunk_size || *chunk_size <= 0) {
    Fail(upload_id, "invalid_upload_response", "Invalid upload response");
    return;
  }
  job->server_upload_id = *server_upload_id;
  job->chunk_size = static_cast<int64_t>(*chunk_size);
  PersistJob(upload_id, "uploading");
  UploadNextChunk(upload_id);
}

void UploadManager::RequestResumeOffset(UploadId upload_id) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled) {
    return;
  }
  HttpRequest request;
  request.method = "GET";
  request.url = base_url_ + "/uploads/" + job->server_upload_id;
  request.headers["Authorization"] =
      "Bearer " + session_->session_token();
  http_->Send(
      std::move(request),
      base::BindOnce(&UploadManager::OnResumeResponse,
                     weak_factory_.GetWeakPtr(), upload_id));
}

void UploadManager::OnResumeResponse(UploadId upload_id,
                                     HttpResponse response) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled) {
    return;
  }
  if (response.status_code == 404 || response.status_code == 410) {
    HandleRemoteUploadGone(upload_id);
    return;
  }
  if (response.net_error != 0 || response.status_code != 200) {
    const std::string code = response.net_error != 0
                                 ? "network_error"
                                 : ErrorCodeFromResponse(response);
    if (MaybeAutoRetry(upload_id, response, code,
                       "Failed to resume upload")) {
      return;
    }
    Fail(upload_id, code, "Failed to resume upload");
    return;
  }
  auto it = response.headers.find("x-upload-offset");
  if (it == response.headers.end()) {
    Fail(upload_id, "invalid_upload_response", "Missing upload offset");
    return;
  }
  int64_t offset = 0;
  if (!base::StringToInt64(it->second, &offset) || offset < 0 ||
      offset > job->source.size_bytes) {
    Fail(upload_id, "invalid_upload_response", "Invalid upload offset");
    return;
  }
  job->offset = offset;
  PersistJob(upload_id, "uploading");
  UploadNextChunk(upload_id);
}

void UploadManager::HandleRemoteUploadGone(UploadId upload_id) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled) {
    return;
  }
  if (job->attempts >= 3) {
    Fail(upload_id, "upload_remote_expired",
         "Remote upload expired and could not be recreated");
    return;
  }
  job->attempts++;
  job->server_upload_id.clear();
  job->chunk_size = 0;
  job->offset = 0;
  job->chunk_start_offset = 0;
  job->active_request_id = 0;
  PersistJob(upload_id, "creating");
  base::Value::Dict payload;
  payload.Set("upload_id", static_cast<double>(upload_id));
  payload.Set("attempt", job->attempts);
  dispatcher_->Dispatch("upload.recreating", WriteJson(payload));
  CreateRemoteUpload(upload_id);
}

void UploadManager::UploadNextChunk(UploadId upload_id) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled) {
    return;
  }
  if (job->offset >= job->source.size_bytes) {
    CompleteRemoteUpload(upload_id);
    return;
  }
  const int64_t remaining = job->source.size_bytes - job->offset;
  const int64_t length = std::min(job->chunk_size, remaining);
  if (length <= 0) {
    Fail(upload_id, "invalid_upload_size", "Invalid upload size");
    return;
  }

  FileUploadRequest request;
  request.method = "PUT";
  request.url = base_url_ + "/uploads/" + job->server_upload_id + "/content";
  request.headers["Authorization"] =
      "Bearer " + session_->session_token();
  request.headers["Content-Range"] =
      "bytes " + std::to_string(job->offset) + "-" +
      std::to_string(job->offset + length - 1) + "/" +
      std::to_string(job->source.size_bytes);
  request.file_path = job->source.file_path;
  request.content_type = "application/octet-stream";
  request.offset = static_cast<uint64_t>(job->offset);
  request.length = static_cast<uint64_t>(length);

  job->chunk_start_offset = job->offset;
  job->active_request_id = upload_transport_->UploadFile(
      std::move(request),
      base::BindRepeating(&UploadManager::OnUploadProgress,
                          weak_factory_.GetWeakPtr(), upload_id),
      base::BindOnce(&UploadManager::OnChunkResponse,
                     weak_factory_.GetWeakPtr(), upload_id));
}

void UploadManager::OnUploadProgress(UploadId upload_id,
                                     int64_t uploaded_bytes,
                                     int64_t /*total_bytes*/) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled) {
    return;
  }
  const int64_t current =
      std::min(job->source.size_bytes,
               job->chunk_start_offset + uploaded_bytes);
  const double phase_progress =
      job->source.size_bytes > 0
          ? std::clamp(static_cast<double>(current) / job->source.size_bytes,
                       0.0, 1.0)
          : 0.0;
  const double hash_weight =
      job->hash_required ? kHashProgressWeight : 0.0;
  EmitProgress(upload_id, "uploading", current, job->source.size_bytes,
               phase_progress,
               hash_weight + (1.0 - hash_weight) * phase_progress);
}

void UploadManager::OnChunkResponse(UploadId upload_id,
                                    HttpResponse response) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled) {
    return;
  }
  job->active_request_id = 0;
  if (response.status_code == 404 || response.status_code == 410) {
    HandleRemoteUploadGone(upload_id);
    return;
  }
  std::optional<base::Value::Dict> root =
      base::JSONReader::ReadDict(response.body, base::JSON_PARSE_RFC);
  if (response.net_error != 0 ||
      (response.status_code != 200 && response.status_code != 409)) {
    const std::string code = response.net_error != 0
                                 ? "network_error"
                                 : ErrorCodeFromResponse(response);
    if (MaybeAutoRetry(upload_id, response, code,
                       "Failed to upload chunk")) {
      return;
    }
    Fail(upload_id, code, "Failed to upload chunk");
    return;
  }
  const std::optional<double> uploaded_bytes =
      root ? root->FindDouble("uploaded_bytes") : std::nullopt;
  if (!uploaded_bytes || *uploaded_bytes < 0) {
    Fail(upload_id, "invalid_upload_response", "Invalid upload response");
    return;
  }
  const int64_t new_offset = static_cast<int64_t>(*uploaded_bytes);
  if (new_offset > job->source.size_bytes) {
    Fail(upload_id, "invalid_upload_response", "Invalid upload offset");
    return;
  }
  if (response.status_code == 409 && new_offset <= job->offset) {
    Fail(upload_id, "upload_offset_mismatch", "Upload offset mismatch");
    return;
  }
  job->offset = new_offset;
  PersistJob(upload_id, "uploading");
  UploadNextChunk(upload_id);
}

void UploadManager::CompleteRemoteUpload(UploadId upload_id) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled) {
    return;
  }
  PersistJob(upload_id, "completing");
  HttpRequest request;
  request.method = "POST";
  request.url =
      base_url_ + "/uploads/" + job->server_upload_id + "/complete";
  request.headers["Authorization"] =
      "Bearer " + session_->session_token();
  http_->Send(
      std::move(request),
      base::BindOnce(&UploadManager::OnCompleteResponse,
                     weak_factory_.GetWeakPtr(), upload_id));
}

void UploadManager::OnCompleteResponse(UploadId upload_id,
                                       HttpResponse response) {
  Job* job = FindJob(upload_id);
  if (!job || job->canceled) {
    return;
  }
  if (response.status_code == 404 || response.status_code == 410) {
    HandleRemoteUploadGone(upload_id);
    return;
  }
  if (response.net_error != 0 || response.status_code != 201) {
    const std::string code = response.net_error != 0
                                 ? "network_error"
                                 : ErrorCodeFromResponse(response);
    if (MaybeAutoRetry(upload_id, response, code,
                       "Failed to complete upload")) {
      return;
    }
    Fail(upload_id, code, "Failed to complete upload");
    return;
  }
  std::optional<base::Value::Dict> root =
      base::JSONReader::ReadDict(response.body, base::JSON_PARSE_RFC);
  const base::Value::Dict* file = root ? root->FindDict("file") : nullptr;
  const std::string* file_id = file ? file->FindString("id") : nullptr;
  if (!file_id) {
    Fail(upload_id, "invalid_upload_response", "Invalid upload response");
    return;
  }

  UploadedFile uploaded;
  uploaded.id = *file_id;
  if (const std::string* mime = file->FindString("mime")) {
    uploaded.mime = *mime;
  }
  if (const std::string* kind = file->FindString("kind")) {
    uploaded.kind = UploadKindFromString(*kind);
  }
  if (std::optional<double> size = file->FindDouble("size_bytes")) {
    uploaded.size_bytes = static_cast<int64_t>(*size);
  }
  if (const std::string* sha256 = file->FindString("sha256")) {
    uploaded.sha256 = *sha256;
  }
  if (const std::string* url = file->FindString("content_url")) {
    uploaded.content_url = *url;
  }

  base::Value::Dict payload;
  payload.Set("upload_id", static_cast<double>(upload_id));
  base::Value::Dict file_value;
  file_value.Set("id", uploaded.id);
  file_value.Set("mime", uploaded.mime);
  file_value.Set("kind", UploadKindToString(uploaded.kind));
  file_value.Set("size_bytes", static_cast<double>(uploaded.size_bytes));
  file_value.Set("sha256", uploaded.sha256);
  file_value.Set("content_url", uploaded.content_url);
  payload.Set("file", std::move(file_value));
  dispatcher_->Dispatch("upload.completed", WriteJson(payload));
  DeletePersistedJob(upload_id);
  jobs_.erase(upload_id);
}

void UploadManager::Fail(UploadId upload_id,
                         const std::string& code,
                         const std::string& message) {
  Job* job = FindJob(upload_id);
  if (!job || job->failed) {
    return;
  }
  job->failed = true;
  job->active_request_id = 0;
  job->status = "failed";
  PersistJob(upload_id, "failed");
  EmitFailed(upload_id, code, message);
}

void UploadManager::EmitProgress(UploadId upload_id,
                                 const char* phase,
                                 int64_t phase_done,
                                 int64_t phase_total,
                                 double phase_progress,
                                 double overall_progress) {
  Job* job = FindJob(upload_id);
  if (!job) {
    return;
  }
  base::Value::Dict payload;
  payload.Set("upload_id", static_cast<double>(upload_id));
  payload.Set("phase", phase);
  payload.Set("uploaded_bytes", static_cast<double>(phase_done));
  payload.Set("total_bytes", static_cast<double>(phase_total));
  payload.Set("phase_progress", phase_progress);
  payload.Set("overall_progress", overall_progress);
  dispatcher_->Dispatch("upload.progress", WriteJson(payload));
}

void UploadManager::EmitRetrying(UploadId upload_id, int64_t delay_ms) {
  base::Value::Dict payload;
  payload.Set("upload_id", static_cast<double>(upload_id));
  payload.Set("delay_ms", static_cast<double>(delay_ms));
  dispatcher_->Dispatch("upload.retrying", WriteJson(payload));
}

void UploadManager::EmitFailed(UploadId upload_id,
                               const std::string& code,
                               const std::string& message) {
  base::Value::Dict payload;
  payload.Set("upload_id", static_cast<double>(upload_id));
  payload.Set("code", code);
  payload.Set("message", message);
  dispatcher_->Dispatch("upload.failed", WriteJson(payload));
}

}  // namespace velo
