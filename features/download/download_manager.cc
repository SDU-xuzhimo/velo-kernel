// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/download/download_manager.h"

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/task/bind_post_task.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/values.h"
#include "crypto/secure_hash.h"
#include "velo/features/download/download_cache.h"

namespace velo {

namespace {

constexpr int64_t kPersistProgressStep = 1024 * 1024;
constexpr int64_t kEmitProgressStep = 256 * 1024;
constexpr base::TimeDelta kMaxRetryDelay = base::Seconds(30);

std::string WriteJson(const base::Value::Dict& dict) {
  std::optional<std::string> json = base::WriteJson(dict);
  return json ? *json : std::string("{}");
}

std::string CacheKey(const std::string& file_id,
                     const std::string& variant) {
  return file_id + "\n" + variant;
}

base::FilePath CachePathFor(const base::FilePath& root,
                            const std::string& file_id,
                            const std::string& variant) {
  // Keep every variant in its own subdirectory. The old layout used
  // <file_id> for "original" and <file_id>/<variant> for other variants, so a
  // cached thumbnail created a directory at the exact path where the original
  // file had to be renamed, making original downloads fail.
  const std::string selected_variant =
      variant.empty() ? "original" : variant;
  return root.Append(base::FilePath::FromUTF8Unsafe(file_id))
      .Append(base::FilePath::FromUTF8Unsafe(selected_variant));
}

bool IsSafeFileId(const std::string& file_id) {
  return !file_id.empty() && file_id != "." && file_id != ".." &&
         file_id.find('/') == std::string::npos &&
         file_id.find('\\') == std::string::npos;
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

std::string ResolveUrl(const std::string& base_url,
                       const std::string& content_url) {
  if (content_url.rfind("http://", 0) == 0 ||
      content_url.rfind("https://", 0) == 0) {
    return content_url;
  }
  if (!content_url.empty() && content_url.front() == '/') {
    return base_url + content_url;
  }
  return base_url + "/" + content_url;
}

base::FilePath CacheMetadataPath(const base::FilePath& destination) {
  return destination.AddExtension(FILE_PATH_LITERAL("meta"));
}

std::string ReadCacheMetadata(const base::FilePath& path) {
  std::string json;
  if (!base::ReadFileToString(path, &json)) {
    return {};
  }
  return json;
}

std::string ComputeFileSha256(const base::FilePath& path) {
  base::File file(path, base::File::FLAG_OPEN | base::File::FLAG_READ);
  if (!file.IsValid()) {
    return {};
  }
  std::unique_ptr<crypto::SecureHash> hash =
      crypto::SecureHash::Create(crypto::SecureHash::SHA256);
  std::array<uint8_t, 64 * 1024> buffer;
  while (true) {
    std::optional<size_t> read = file.ReadAtCurrentPos(buffer);
    if (!read || *read == 0) {
      break;
    }
    hash->Update(base::span<const uint8_t>(buffer).first(*read));
  }
  std::array<uint8_t, 32> digest;
  hash->Finish(digest);
  return base::HexEncode(digest);
}

bool IsTransientHttpStatus(int status) {
  return status == 408 || status == 425 || status == 429 ||
         (status >= 500 && status <= 599);
}

bool IsTransientResponse(const HttpResponse& response) {
  if (response.net_error != 0) {
    return true;
  }
  return IsTransientHttpStatus(response.status_code);
}

std::string ErrorCodeFromResponse(const HttpResponse& response) {
  std::optional<base::Value::Dict> root =
      base::JSONReader::ReadDict(response.body, base::JSON_PARSE_RFC);
  const base::Value::Dict* error = root ? root->FindDict("error") : nullptr;
  const std::string* code = error ? error->FindString("code") : nullptr;
  return code ? *code : std::string("download_http_error");
}

struct PreparedPaths {
  bool ok = false;
  bool final_ready = false;
  bool partial_ready = false;
  int64_t partial_size = 0;
};

PreparedPaths PreparePaths(const base::FilePath& final_path,
                           const base::FilePath& partial_path,
                           int64_t expected_size) {
  PreparedPaths result;
  if (!base::CreateDirectory(final_path.DirName())) {
    return result;
  }
  const std::optional<int64_t> final_size = base::GetFileSize(final_path);
  if (final_size && *final_size == expected_size) {
    result.ok = true;
    result.final_ready = true;
    return result;
  }
  if (final_size) {
    base::DeleteFile(final_path);
  }

  std::optional<int64_t> partial_size = base::GetFileSize(partial_path);
  if (partial_size && (*partial_size < 0 || *partial_size > expected_size)) {
    base::DeleteFile(partial_path);
    partial_size = std::nullopt;
  }
  result.ok = true;
  result.partial_size = partial_size.value_or(0);
  result.partial_ready = result.partial_size == expected_size;
  return result;
}

}  // namespace

DownloadOptions::DownloadOptions() = default;
DownloadOptions::DownloadOptions(const DownloadOptions&) = default;
DownloadOptions& DownloadOptions::operator=(const DownloadOptions&) = default;
DownloadOptions::~DownloadOptions() = default;

DownloadManager::Job::Job() = default;
DownloadManager::Job::~Job() = default;

DownloadManager::DownloadManager(HttpTransport* http,
                                 DownloadTransport* download_transport,
                                 SessionProvider* session,
                                 EventDispatcher* dispatcher,
                                 DownloadStore* store,
                                 std::string base_url,
                                 DownloadOptions options)
    : options_(std::move(options)),
      http_(http),
      download_transport_(download_transport),
      session_(session),
      dispatcher_(dispatcher),
      store_(store),
      base_url_(StripTrailingSlash(std::move(base_url))) {
  if (options_.max_concurrent_downloads == 0) {
    options_.max_concurrent_downloads = 1;
  }
  if (options_.retry_base_delay <= base::TimeDelta()) {
    options_.retry_base_delay = base::Seconds(2);
  }
  retry_timer_.SetTaskRunner(base::SequencedTaskRunner::GetCurrentDefault());
  cache_timer_.SetTaskRunner(base::SequencedTaskRunner::GetCurrentDefault());
  if (options_.cache_maintenance_interval > base::TimeDelta()) {
    cache_timer_.Start(
        FROM_HERE, options_.cache_maintenance_interval,
        base::BindRepeating(&DownloadManager::OnCacheMaintenanceTimer,
                            weak_factory_.GetWeakPtr()));
  }
}

DownloadManager::~DownloadManager() {
  retry_timer_.Stop();
  cache_timer_.Stop();
  for (auto& [id, job] : jobs_) {
    if (job->active_request_id != 0 && download_transport_) {
      download_transport_->Cancel(job->active_request_id);
    }
  }
  jobs_.clear();
}

DownloadManager::DownloadId DownloadManager::StartDownload(
    DownloadRequest request) {
  if (session_ && session_->IsLoggedIn()) {
    SetAccount(session_->user().id);
  }
  if (request.variant.empty()) {
    request.variant = "original";
  }
  if (request.cache && IsSafeFileId(request.file_id) &&
      IsSafeFileId(request.variant)) {
    auto existing = cache_jobs_.find(
        CacheKey(request.file_id, request.variant));
    if (existing != cache_jobs_.end()) {
      Job* existing_job = FindJob(existing->second);
      if (existing_job) {
        if (existing_job->failed) {
          RetryDownload(existing->second);
        }
        return existing->second;
      }
      cache_jobs_.erase(existing);
    }
  }
  if (request.cache) {
    const base::FilePath cache_root = CacheRoot();
    if (IsSafeFileId(request.file_id) && !cache_root.empty()) {
      request.destination_path =
          CachePathFor(cache_root, request.file_id, request.variant);
    }
    if (request.content_url.empty() && IsSafeFileId(request.file_id) &&
        IsSafeFileId(request.variant)) {
      request.content_url = "/files/" + request.file_id +
                            "/content?variant=" + request.variant;
    }
  }

  const DownloadId download_id = next_download_id_++;
  auto job = std::make_unique<Job>();
  job->request = std::move(request);
  job->partial_path =
      job->request.destination_path.AddExtension(FILE_PATH_LITERAL("part"));
  job->created_at_ms = base::Time::Now().InMillisecondsSinceUnixEpoch();
  jobs_[download_id] = std::move(job);
  Job* stored = FindJob(download_id);

  if (!download_transport_ || !session_ || !dispatcher_ ||
      base_url_.empty()) {
    Fail(download_id, "download_unavailable", "Download service is unavailable");
    return download_id;
  }
  if (!session_->IsLoggedIn() || session_->session_token().empty()) {
    Fail(download_id, "not_logged_in", "Not logged in");
    return download_id;
  }
  if (stored->request.cache) {
    if (CacheRoot().empty() || !IsSafeFileId(stored->request.file_id) ||
        !IsSafeFileId(stored->request.variant) ||
        stored->request.content_url.empty()) {
      Fail(download_id, "invalid_download_request", "Invalid download request");
      return download_id;
    }
  } else if (stored->request.file_id.empty() ||
             stored->request.content_url.empty() ||
             stored->request.destination_path.empty() ||
             stored->request.size_bytes <= 0) {
    Fail(download_id, "invalid_download_request", "Invalid download request");
    return download_id;
  }
  if (!stored->request.sha256.empty() &&
      !IsValidSha256(stored->request.sha256)) {
    Fail(download_id, "invalid_download_request", "Invalid SHA-256");
    return download_id;
  }
  if (stored->request.display_name.empty()) {
    stored->request.display_name =
        stored->request.destination_path.BaseName().AsUTF8Unsafe();
  }
  if (stored->request.mime.empty()) {
    stored->request.mime = "application/octet-stream";
  }
  if (stored->request.cache && IsSafeFileId(stored->request.file_id) &&
      IsSafeFileId(stored->request.variant)) {
    cache_jobs_[CacheKey(stored->request.file_id, stored->request.variant)] =
        download_id;
  }

  if (stored->request.size_bytes <= 0) {
    LoadCacheMetadata(download_id);
    return download_id;
  }
  PersistJob(download_id, "queued");
  PrepareDownload(download_id);
  return download_id;
}

DownloadManager::DownloadId DownloadManager::StartCachedDownload(
    const std::string& file_id) {
  return StartCachedDownload(file_id, "original");
}

DownloadManager::DownloadId DownloadManager::StartCachedDownload(
    const std::string& file_id,
    const std::string& variant) {
  DownloadRequest request;
  request.file_id = file_id;
  request.variant = variant.empty() ? "original" : variant;
  request.cache = true;
  return StartDownload(std::move(request));
}

void DownloadManager::FetchMetadata(DownloadId download_id) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled) {
    return;
  }
  if (!http_ || !session_ || !session_->IsLoggedIn()) {
    Fail(download_id, "download_unavailable", "Download service is unavailable");
    return;
  }
  job->status = "fetching_metadata";
  PersistJob(download_id, "fetching_metadata");
  HttpRequest request;
  request.method = "GET";
  request.url = base_url_ + "/files/" + job->request.file_id;
  request.headers["Authorization"] =
      "Bearer " + session_->session_token();
  http_->Send(
      std::move(request),
      base::BindOnce(&DownloadManager::OnMetadataResponse,
                     weak_factory_.GetWeakPtr(), download_id));
}

void DownloadManager::OnMetadataResponse(DownloadId download_id,
                                         HttpResponse response) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled) {
    return;
  }
  if (response.net_error != 0 || response.status_code != 200) {
    Fail(download_id, response.net_error != 0 ? "network_error"
                                              : ErrorCodeFromResponse(response),
         "Failed to fetch file metadata");
    return;
  }
  std::optional<base::Value::Dict> root =
      base::JSONReader::ReadDict(response.body, base::JSON_PARSE_RFC);
  const base::Value::Dict* file = root ? root->FindDict("file") : nullptr;
  if (!file) {
    Fail(download_id, "invalid_download_response", "Invalid metadata response");
    return;
  }
  if (const std::string* kind = file->FindString("kind")) {
    job->request.kind = *kind;
  }
  if (const std::string* name = file->FindString("original_name")) {
    job->request.display_name = *name;
  }

  const base::Value::Dict* selected = file;
  if (job->request.variant != "original") {
    selected = nullptr;
    const base::Value::List* variants = file->FindList("variants");
    if (variants) {
      for (const base::Value& value : *variants) {
        const base::Value::Dict* variant = value.GetIfDict();
        if (!variant) {
          continue;
        }
        const std::string* name = variant->FindString("variant");
        if (name && *name == job->request.variant) {
          selected = variant;
          break;
        }
      }
    }
    if (!selected) {
      Fail(download_id, "variant_not_found", "File variant not found");
      return;
    }
  }

  const std::optional<double> size = selected->FindDouble("size_bytes");
  if (!size || *size <= 0) {
    Fail(download_id, "invalid_download_response", "Invalid file size");
    return;
  }
  job->request.size_bytes = static_cast<int64_t>(*size);
  if (const std::string* selected_sha = selected->FindString("sha256")) {
    job->request.sha256 = *selected_sha;
  } else if (job->request.variant == "original") {
    if (const std::string* original_sha = file->FindString("sha256")) {
      job->request.sha256 = *original_sha;
    }
  }
  if (const std::string* selected_mime = selected->FindString("mime")) {
    job->request.mime = *selected_mime;
  } else if (const std::string* original_mime = file->FindString("mime")) {
    job->request.mime = *original_mime;
  }
  if (const std::string* url = selected->FindString("content_url")) {
    job->request.content_url = *url;
  } else {
    job->request.content_url = "/files/" + job->request.file_id +
                               "/content?variant=" + job->request.variant;
  }
  if (!job->request.sha256.empty() &&
      !IsValidSha256(job->request.sha256)) {
    Fail(download_id, "invalid_download_response", "Invalid SHA-256");
    return;
  }
  PersistJob(download_id, "queued");
  PrepareDownload(download_id);
}

void DownloadManager::PrepareDownload(DownloadId download_id) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled) {
    return;
  }
  // 准备路径（建目录、续传检查、校验缓存）在后台线程完成前，任务不能被
  // ScheduleNext 当成可直接下载的 queued 任务启动，否则同一任务会同时存在
  // 网络请求和缓存命中完成，导致并发槽位泄漏。
  job->status = "preparing";
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&PreparePaths, job->request.destination_path,
                     job->partial_path, job->request.size_bytes),
      base::BindPostTask(
          base::SequencedTaskRunner::GetCurrentDefault(),
          base::BindOnce(
              [](base::WeakPtr<DownloadManager> owner, DownloadId download_id,
                 PreparedPaths prepared) {
                if (owner) {
                  owner->OnPrepared(download_id, prepared.ok,
                                    prepared.final_ready,
                                    prepared.partial_ready,
                                    prepared.partial_size);
                }
              },
              weak_factory_.GetWeakPtr(), download_id)));
}

void DownloadManager::OnPrepared(DownloadId download_id,
                                 bool ok,
                                 bool final_ready,
                                 bool partial_ready,
                                 int64_t partial_size) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled) {
    return;
  }
  if (!ok) {
    Fail(download_id, "download_directory_failed",
         "Cannot create download directory");
    return;
  }
  if (final_ready) {
    job->offset = job->request.size_bytes;
    PersistJob(download_id, "verifying");
    VerifyFile(download_id, job->request.destination_path, /*is_final=*/true);
    ScheduleNext();
    return;
  }
  job->offset = partial_size;
  job->last_persisted_bytes = partial_size;
  job->last_emitted_bytes = partial_size;
  if (partial_ready) {
    PersistJob(download_id, "verifying");
    VerifyFile(download_id, job->partial_path, /*is_final=*/false);
    ScheduleNext();
    return;
  }
  QueueJob(download_id);
}

void DownloadManager::QueueJob(DownloadId download_id) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled || job->failed) {
    return;
  }
  job->status = "queued";
  job->retry_at_ms = 0;
  PersistJob(download_id, "queued");
  ScheduleNext();
}

void DownloadManager::ScheduleNext() {
  if (scheduling_) {
    return;
  }
  scheduling_ = true;
  const int64_t now_ms = base::Time::Now().InMillisecondsSinceUnixEpoch();
  while (active_downloads_ < options_.max_concurrent_downloads) {
    DownloadId next_id = 0;
    for (const auto& [id, job] : jobs_) {
      if (!job->canceled && !job->failed && !job->active_slot &&
          job->status == "queued" &&
          (job->retry_at_ms == 0 || job->retry_at_ms <= now_ms)) {
        next_id = id;
        break;
      }
    }
    if (next_id == 0) {
      break;
    }
    StartNetwork(next_id);
  }
  scheduling_ = false;
  ScheduleRetryTimer();
}

void DownloadManager::ReleaseActiveSlot(Job* job) {
  if (!job || !job->active_slot) {
    return;
  }
  job->active_slot = false;
  if (active_downloads_ > 0) {
    active_downloads_--;
  }
}

void DownloadManager::ScheduleRetryTimer() {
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
      base::BindOnce(&DownloadManager::OnRetryTimer,
                     weak_factory_.GetWeakPtr()));
}

void DownloadManager::OnRetryTimer() {
  const int64_t now_ms = base::Time::Now().InMillisecondsSinceUnixEpoch();
  std::vector<DownloadId> due;
  for (const auto& [id, job] : jobs_) {
    if (!job->canceled && !job->failed && job->status == "queued" &&
        job->retry_at_ms != 0 && job->retry_at_ms <= now_ms) {
      due.push_back(id);
    }
  }
  for (DownloadId id : due) {
    Job* job = FindJob(id);
    if (!job) {
      continue;
    }
    job->status = "preparing";
    job->retry_at_ms = 0;
    PrepareDownload(id);
  }
  ScheduleNext();
}

void DownloadManager::StartNetwork(DownloadId download_id) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled) {
    return;
  }
  if (job->offset >= job->request.size_bytes) {
    job->status = "verifying";
    PersistJob(download_id, "verifying");
    VerifyFile(download_id, job->partial_path, /*is_final=*/false);
    return;
  }

  FileDownloadRequest request;
  request.url = ResolveUrl(base_url_, job->request.content_url);
  request.headers["Authorization"] =
      "Bearer " + session_->session_token();
  request.file_path = job->partial_path;
  request.offset = job->offset;
  request.expected_size = job->request.size_bytes;
  if (job->offset > 0) {
    request.if_range =
        job->etag.empty() ? job->last_modified : job->etag;
  }

  job->status = "downloading";
  job->active_slot = true;
  active_downloads_++;
  LOG(INFO) << "[velo.download] start id=" << download_id
            << " active=" << active_downloads_
            << " max=" << options_.max_concurrent_downloads;
  job->active_request_id = download_transport_->DownloadFile(
      std::move(request),
      base::BindRepeating(&DownloadManager::OnProgress,
                          weak_factory_.GetWeakPtr(), download_id),
      base::BindOnce(&DownloadManager::OnResponse,
                     weak_factory_.GetWeakPtr(), download_id));
}

void DownloadManager::OnProgress(DownloadId download_id,
                                 int64_t downloaded_bytes,
                                 int64_t /*total_bytes*/) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled) {
    return;
  }
  if (downloaded_bytes < 0) {
    return;
  }
  job->offset = std::min(downloaded_bytes, job->request.size_bytes);
  if (job->offset - job->last_emitted_bytes >= kEmitProgressStep ||
      job->offset >= job->request.size_bytes) {
    job->last_emitted_bytes = job->offset;
    EmitProgress(download_id);
  }
  if (job->offset - job->last_persisted_bytes >= kPersistProgressStep ||
      job->offset >= job->request.size_bytes) {
    job->last_persisted_bytes = job->offset;
    PersistJob(download_id, "downloading");
  }
}

void DownloadManager::OnResponse(DownloadId download_id, HttpResponse response) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled) {
    return;
  }
  job->active_request_id = 0;
  ReleaseActiveSlot(job);

  auto etag = response.headers.find("etag");
  if (etag != response.headers.end() && !etag->second.empty()) {
    job->etag = etag->second;
  }
  auto last_modified = response.headers.find("last-modified");
  if (last_modified != response.headers.end() &&
      !last_modified->second.empty()) {
    job->last_modified = last_modified->second;
  }

  const int status = response.status_code;
  if (response.net_error != 0 || (status != 200 && status != 206)) {
    if (status == 416 && job->offset >= job->request.size_bytes) {
      PersistJob(download_id, "verifying");
      VerifyFile(download_id, job->partial_path, /*is_final=*/false);
      ScheduleNext();
      return;
    }
    const std::string code = response.net_error != 0
                                 ? "network_error"
                                 : ErrorCodeFromResponse(response);
    if (IsTransientResponse(response) &&
        MaybeRetry(download_id, code, "Transient download failure")) {
      return;
    }
    Fail(download_id, code, "Failed to download file");
    return;
  }

  PersistJob(download_id, "verifying");
  VerifyFile(download_id, job->partial_path, /*is_final=*/false);
  ScheduleNext();
}

bool DownloadManager::MaybeRetry(DownloadId download_id,
                                 const std::string& code,
                                 const std::string& message) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled) {
    return false;
  }
  if (job->retry_count >= options_.max_retries) {
    return false;
  }
  job->retry_count++;
  const int64_t multiplier = int64_t{1} << std::min(job->retry_count - 1, 10);
  base::TimeDelta delay = options_.retry_base_delay * multiplier;
  if (delay > kMaxRetryDelay) {
    delay = kMaxRetryDelay;
  }
  job->status = "queued";
  job->failed = false;
  job->retry_at_ms =
      base::Time::Now().InMillisecondsSinceUnixEpoch() + delay.InMilliseconds();
  PersistJob(download_id, "queued");
  EmitRetrying(download_id, delay.InMilliseconds());
  LOG(INFO) << "[velo.download] retry id=" << download_id
            << " attempt=" << job->retry_count << " code=" << code
            << " delay_ms=" << delay.InMilliseconds() << " message=" << message;
  ScheduleNext();
  return true;
}

void DownloadManager::VerifyFile(DownloadId download_id,
                                 const base::FilePath& path,
                                 bool is_final) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled) {
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(
          [](base::FilePath path) { return base::GetFileSize(path); },
          path),
      base::BindPostTask(
          base::SequencedTaskRunner::GetCurrentDefault(),
          base::BindOnce(&DownloadManager::OnFileSize,
                         weak_factory_.GetWeakPtr(), download_id, path,
                         is_final)));
}

void DownloadManager::OnFileSize(DownloadId download_id,
                                 const base::FilePath& path,
                                 bool is_final,
                                 std::optional<int64_t> size) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled) {
    return;
  }
  if (!size || *size != job->request.size_bytes) {
    Fail(download_id, "download_size_mismatch", "Download size mismatch");
    return;
  }
  if (job->request.sha256.empty()) {
    Finalize(download_id, path, is_final);
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ComputeFileSha256, path),
      base::BindPostTask(
          base::SequencedTaskRunner::GetCurrentDefault(),
          base::BindOnce(&DownloadManager::OnHashComputed,
                         weak_factory_.GetWeakPtr(), download_id, path,
                         is_final)));
}

void DownloadManager::OnHashComputed(DownloadId download_id,
                                     const base::FilePath& path,
                                     bool is_final,
                                     std::string sha256) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled) {
    return;
  }
  if (!IsValidSha256(sha256) ||
      !base::EqualsCaseInsensitiveASCII(sha256, job->request.sha256)) {
    if (job->attempts >= 1) {
      Fail(download_id, "download_hash_mismatch", "SHA-256 mismatch");
      return;
    }
    job->attempts++;
    job->offset = 0;
    job->failed = false;
    PersistJob(download_id, "queued");
    base::ThreadPool::PostTaskAndReply(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(
            [](base::FilePath path) { base::DeleteFile(path); }, path),
        base::BindPostTask(
            base::SequencedTaskRunner::GetCurrentDefault(),
            base::BindOnce(&DownloadManager::OnDeletedForRetry,
                           weak_factory_.GetWeakPtr(), download_id)));
    return;
  }
  Finalize(download_id, path, is_final);
}

void DownloadManager::OnDeletedForRetry(DownloadId download_id) {
  PrepareDownload(download_id);
}

void DownloadManager::Finalize(DownloadId download_id,
                               const base::FilePath& path,
                               bool is_final) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled) {
    return;
  }
  if (is_final) {
    Complete(download_id);
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(
          [](base::FilePath from, base::FilePath to) {
            base::File::Error error = base::File::FILE_OK;
            return base::ReplaceFile(from, to, &error);
          },
          path, job->request.destination_path),
      base::BindPostTask(
          base::SequencedTaskRunner::GetCurrentDefault(),
          base::BindOnce(&DownloadManager::OnFinalized,
                         weak_factory_.GetWeakPtr(), download_id)));
}

void DownloadManager::OnFinalized(DownloadId download_id, bool ok) {
  Job* job = FindJob(download_id);
  if (!job) {
    return;
  }
  if (!ok) {
    // 同一目标可能已被另一个恢复任务完成；先验证最终文件，再报错。
    VerifyFile(download_id, job->request.destination_path, /*is_final=*/true);
    return;
  }
  Complete(download_id);
}

void DownloadManager::Complete(DownloadId download_id) {
  Job* job = FindJob(download_id);
  if (!job) {
    return;
  }
  // 正常情况下 Complete 发生在 OnResponse 释放槽位之后；这里再兜底一次，
  // 防止缓存命中完成与在途网络请求重叠时永久占用并发槽位。
  if (job->active_request_id != 0 && download_transport_) {
    download_transport_->Cancel(job->active_request_id);
    job->active_request_id = 0;
  }
  ReleaseActiveSlot(job);
  DownloadedFile file;
  file.file_id = job->request.file_id;
  file.mime = job->request.mime;
  file.kind = job->request.kind;
  file.variant = job->request.variant;
  file.size_bytes = job->request.size_bytes;
  file.sha256 = job->request.sha256;
  file.local_path = job->request.destination_path;

  base::Value::Dict payload;
  payload.Set("download_id", static_cast<double>(download_id));
  base::Value::Dict file_value;
  file_value.Set("id", file.file_id);
  file_value.Set("mime", file.mime);
  file_value.Set("kind", file.kind);
  file_value.Set("variant", file.variant);
  file_value.Set("size_bytes", static_cast<double>(file.size_bytes));
  file_value.Set("sha256", file.sha256);
  file_value.Set("local_path", file.local_path.AsUTF8Unsafe());
  payload.Set("file", std::move(file_value));
  dispatcher_->Dispatch("download.completed", WriteJson(payload));

  if (job->request.cache) {
    WriteCacheMetadata(download_id);
    EvictCacheIfNeeded();
  }
  if (job->request.cache && IsSafeFileId(job->request.file_id) &&
      IsSafeFileId(job->request.variant)) {
    auto it = cache_jobs_.find(
        CacheKey(job->request.file_id, job->request.variant));
    if (it != cache_jobs_.end() && it->second == download_id) {
      cache_jobs_.erase(it);
    }
  }
  DeletePersistedJob(download_id);
  jobs_.erase(download_id);
  ScheduleNext();
}

void DownloadManager::RetryDownload(DownloadId download_id) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled) {
    return;
  }
  ReleaseActiveSlot(job);
  if (job->active_request_id != 0 && download_transport_) {
    download_transport_->Cancel(job->active_request_id);
    job->active_request_id = 0;
  }
  job->failed = false;
  job->attempts++;
  job->retry_count = 0;
  job->retry_at_ms = 0;
  job->status = "queued";
  PersistJob(download_id, "queued");
  if (job->request.size_bytes <= 0) {
    LoadCacheMetadata(download_id);
    return;
  }
  PrepareDownload(download_id);
  ScheduleNext();
}

void DownloadManager::ClearCache() {
  // CacheRoot() is account-scoped; make sure the current account is known even
  // when no download has happened in this process yet.
  if (session_ && session_->IsLoggedIn()) {
    SetAccount(session_->user().id);
  }
  std::vector<DownloadId> cache_ids;
  cache_ids.reserve(jobs_.size());
  for (const auto& [id, job] : jobs_) {
    if (job->request.cache) {
      cache_ids.push_back(id);
    }
  }
  for (DownloadId id : cache_ids) {
    CancelDownload(id);
  }
  // Clear every account's cache under the cache directory, not only the
  // currently active account. The UI action means "free local media cache".
  const base::FilePath cache_root = options_.cache_dir;
  if (cache_root.empty()) {
    OnCacheCleared(false);
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(
          [](base::FilePath path) { return base::DeletePathRecursively(path); },
          cache_root),
      base::BindPostTask(
          base::SequencedTaskRunner::GetCurrentDefault(),
          base::BindOnce(&DownloadManager::OnCacheCleared,
                         weak_factory_.GetWeakPtr())));
}

void DownloadManager::OnCacheCleared(bool deleted) {
  base::Value::Dict payload;
  payload.Set("deleted", deleted);
  dispatcher_->Dispatch("download.cache.cleared", WriteJson(payload));
}

void DownloadManager::CancelDownload(DownloadId download_id) {
  Job* job = FindJob(download_id);
  if (!job) {
    return;
  }
  job->canceled = true;
  if (job->active_request_id != 0 && download_transport_) {
    download_transport_->Cancel(job->active_request_id);
    job->active_request_id = 0;
  }
  ReleaseActiveSlot(job);
  base::FilePath partial_path = job->partial_path;
  base::ThreadPool::PostTask(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
      base::BindOnce([](base::FilePath path) { base::DeleteFile(path); },
                     std::move(partial_path)));
  if (job->request.cache && IsSafeFileId(job->request.file_id) &&
      IsSafeFileId(job->request.variant)) {
    auto it = cache_jobs_.find(
        CacheKey(job->request.file_id, job->request.variant));
    if (it != cache_jobs_.end() && it->second == download_id) {
      cache_jobs_.erase(it);
    }
  }
  DeletePersistedJob(download_id);
  jobs_.erase(download_id);
  ScheduleNext();

  base::Value::Dict payload;
  payload.Set("download_id", static_cast<double>(download_id));
  dispatcher_->Dispatch("download.canceled", WriteJson(payload));
}

DownloadManager::Job* DownloadManager::FindJob(DownloadId download_id) {
  auto it = jobs_.find(download_id);
  return it == jobs_.end() ? nullptr : it->second.get();
}

void DownloadManager::RestorePending() {
  if (!store_ || restore_started_) {
    return;
  }
  restore_started_ = true;
  store_->LoadPending(
      base::BindOnce(&DownloadManager::OnPendingLoaded,
                     weak_factory_.GetWeakPtr()));
}

void DownloadManager::OnPendingLoaded(std::vector<DownloadJob> pending) {
  for (DownloadJob& record : pending) {
    if (record.id <= 0 || jobs_.find(record.id) != jobs_.end() ||
        (record.cache &&
         cache_jobs_.find(CacheKey(record.file_id, record.variant)) !=
             cache_jobs_.end())) {
      continue;
    }
    next_download_id_ = std::max<DownloadId>(
        next_download_id_, static_cast<DownloadId>(record.id + 1));
    auto job = std::make_unique<Job>();
    job->request.file_id = record.file_id;
    job->request.content_url = record.content_url;
    job->request.display_name = record.display_name;
    job->request.mime = record.mime;
    job->request.kind = record.kind;
    job->request.sha256 = record.sha256;
    job->request.variant = record.variant;
    job->request.size_bytes = record.size_bytes;
    job->request.destination_path =
        base::FilePath::FromUTF8Unsafe(record.destination_path);
    if (job->request.cache && IsSafeFileId(record.file_id) &&
        IsSafeFileId(job->request.variant) && !CacheRoot().empty()) {
      job->request.destination_path = CachePathFor(
          CacheRoot(), record.file_id, job->request.variant);
    }
    job->partial_path =
        job->request.destination_path.AddExtension(FILE_PATH_LITERAL("part"));
    job->offset = record.downloaded_bytes;
    job->last_persisted_bytes = record.downloaded_bytes;
    job->last_emitted_bytes = record.downloaded_bytes;
    job->status = record.status;
    job->attempts = record.attempts;
    job->created_at_ms = record.created_at_ms;
    job->request.cache = record.cache;
    job->etag = record.etag;
    job->last_modified = record.last_modified;
    Job* stored = job.get();
    jobs_[record.id] = std::move(job);
    if (stored->request.cache && IsSafeFileId(stored->request.file_id) &&
        IsSafeFileId(stored->request.variant)) {
      cache_jobs_[CacheKey(stored->request.file_id,
                           stored->request.variant)] = record.id;
    }

    if (stored->request.file_id.empty() ||
        stored->request.content_url.empty() ||
        stored->request.destination_path.empty()) {
      Fail(record.id, "invalid_download_request", "Invalid download request");
      continue;
    }
    if (stored->request.size_bytes <= 0) {
      LoadCacheMetadata(record.id);
      continue;
    }
    PrepareDownload(record.id);
  }
}

void DownloadManager::PersistJob(DownloadId download_id, const char* status) {
  Job* job = FindJob(download_id);
  if (!store_ || !job) {
    return;
  }
  job->status = status;
  DownloadJob record;
  record.id = static_cast<int64_t>(download_id);
  record.file_id = job->request.file_id;
  record.content_url = job->request.content_url;
  record.display_name = job->request.display_name;
  record.mime = job->request.mime;
  record.kind = job->request.kind;
  record.sha256 = job->request.sha256;
  record.variant = job->request.variant;
  record.size_bytes = job->request.size_bytes;
  record.destination_path = job->request.destination_path.AsUTF8Unsafe();
  record.downloaded_bytes = job->offset;
  record.status = job->status;
  record.attempts = job->attempts;
  record.created_at_ms = job->created_at_ms;
  record.cache = job->request.cache;
  record.etag = job->etag;
  record.last_modified = job->last_modified;
  store_->SaveJob(std::move(record));
}

void DownloadManager::DeletePersistedJob(DownloadId download_id) {
  if (store_) {
    store_->DeleteJob(static_cast<int64_t>(download_id));
  }
}

void DownloadManager::Fail(DownloadId download_id,
                           const std::string& code,
                           const std::string& message) {
  Job* job = FindJob(download_id);
  if (!job || job->failed) {
    return;
  }
  if (job->active_request_id != 0 && download_transport_) {
    download_transport_->Cancel(job->active_request_id);
    job->active_request_id = 0;
  }
  ReleaseActiveSlot(job);
  job->failed = true;
  job->status = "failed";
  PersistJob(download_id, "failed");
  EmitFailed(download_id, code, message);
  ScheduleNext();
}

void DownloadManager::EmitProgress(DownloadId download_id) {
  Job* job = FindJob(download_id);
  if (!job) {
    return;
  }
  base::Value::Dict payload;
  payload.Set("download_id", static_cast<double>(download_id));
  payload.Set("downloaded_bytes", static_cast<double>(job->offset));
  payload.Set("total_bytes", static_cast<double>(job->request.size_bytes));
  dispatcher_->Dispatch("download.progress", WriteJson(payload));
}

void DownloadManager::EmitRetrying(DownloadId download_id, int64_t delay_ms) {
  base::Value::Dict payload;
  payload.Set("download_id", static_cast<double>(download_id));
  payload.Set("delay_ms", static_cast<double>(delay_ms));
  dispatcher_->Dispatch("download.retrying", WriteJson(payload));
}

void DownloadManager::EvictCacheIfNeeded() {
  const base::FilePath cache_root = CacheRoot();
  if (cache_root.empty() ||
      (options_.max_cache_bytes <= 0 &&
       options_.cache_ttl <= base::TimeDelta())) {
    return;
  }
  std::vector<base::FilePath> protected_paths;
  for (const auto& [id, job] : jobs_) {
    if (!job->request.cache) {
      continue;
    }
    protected_paths.push_back(job->request.destination_path);
    protected_paths.push_back(
        CacheMetadataPath(job->request.destination_path));
    protected_paths.push_back(job->partial_path);
    protected_paths.push_back(
        job->partial_path.AddExtension(FILE_PATH_LITERAL("range")));
  }
  base::ThreadPool::PostTask(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
      base::BindOnce(&EnforceDownloadCache, cache_root,
                     options_.max_cache_bytes, options_.cache_ttl,
                     std::move(protected_paths)));
}

void DownloadManager::OnCacheMaintenanceTimer() {
  EvictCacheIfNeeded();
}

base::FilePath DownloadManager::CacheRoot() const {
  if (account_id_.empty() || options_.cache_dir.empty() ||
      !IsSafeFileId(account_id_)) {
    return {};
  }
  return options_.cache_dir.Append(
      base::FilePath::FromUTF8Unsafe(account_id_));
}

void DownloadManager::SetAccount(const std::string& account_id) {
  if (account_id_ == account_id) {
    return;
  }
  ResetAccountState();
  account_id_ = account_id;
  restore_started_ = false;
  if (!account_id_.empty()) {
    EvictCacheIfNeeded();
  }
}

void DownloadManager::ResetAccountState() {
  retry_timer_.Stop();
  for (auto& [id, job] : jobs_) {
    if (job->active_request_id != 0 && download_transport_) {
      download_transport_->Cancel(job->active_request_id);
      job->active_request_id = 0;
    }
    DeletePersistedJob(id);
    base::FilePath partial = job->partial_path;
    base::ThreadPool::PostTask(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
        base::BindOnce([](base::FilePath path) { base::DeleteFile(path); },
                       std::move(partial)));
  }
  jobs_.clear();
  cache_jobs_.clear();
  active_downloads_ = 0;
}

void DownloadManager::LoadCacheMetadata(DownloadId download_id) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled) {
    return;
  }
  // 元数据读取完成前同样保持 preparing，避免被其他任务的 ScheduleNext
  // 提前以 size_bytes == 0 启动。
  job->status = "preparing";
  const base::FilePath metadata_path =
      CacheMetadataPath(job->request.destination_path);
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ReadCacheMetadata, metadata_path),
      base::BindPostTask(
          base::SequencedTaskRunner::GetCurrentDefault(),
          base::BindOnce(&DownloadManager::OnCacheMetadataLoaded,
                         weak_factory_.GetWeakPtr(), download_id)));
}

void DownloadManager::OnCacheMetadataLoaded(DownloadId download_id,
                                            std::string json) {
  Job* job = FindJob(download_id);
  if (!job || job->canceled) {
    return;
  }
  std::optional<base::Value::Dict> root =
      json.empty() ? std::nullopt
                   : base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (!root) {
    FetchMetadata(download_id);
    return;
  }
  if (const std::string* variant = root->FindString("variant")) {
    if (*variant != job->request.variant) {
      FetchMetadata(download_id);
      return;
    }
  }
  const std::optional<double> size = root->FindDouble("size_bytes");
  const std::string* content_url = root->FindString("content_url");
  if (!size || *size <= 0 || !content_url) {
    FetchMetadata(download_id);
    return;
  }
  job->request.size_bytes = static_cast<int64_t>(*size);
  job->request.content_url = *content_url;
  if (const std::string* sha = root->FindString("sha256")) {
    job->request.sha256 = *sha;
  }
  if (const std::string* mime = root->FindString("mime")) {
    job->request.mime = *mime;
  }
  if (const std::string* kind = root->FindString("kind")) {
    job->request.kind = *kind;
  }
  if (const std::string* name = root->FindString("display_name")) {
    job->request.display_name = *name;
  }
  if (const std::string* etag = root->FindString("etag")) {
    job->etag = *etag;
  }
  if (const std::string* modified = root->FindString("last_modified")) {
    job->last_modified = *modified;
  }
  PersistJob(download_id, "queued");
  PrepareDownload(download_id);
}

void DownloadManager::WriteCacheMetadata(DownloadId download_id) {
  Job* job = FindJob(download_id);
  if (!job || !job->request.cache) {
    return;
  }
  base::Value::Dict metadata;
  metadata.Set("size_bytes", static_cast<double>(job->request.size_bytes));
  metadata.Set("sha256", job->request.sha256);
  metadata.Set("mime", job->request.mime);
  metadata.Set("kind", job->request.kind);
  metadata.Set("variant", job->request.variant);
  metadata.Set("content_url", job->request.content_url);
  metadata.Set("display_name", job->request.display_name);
  metadata.Set("etag", job->etag);
  metadata.Set("last_modified", job->last_modified);
  std::optional<std::string> json = base::WriteJson(metadata);
  if (!json) {
    return;
  }
  const base::FilePath path =
      CacheMetadataPath(job->request.destination_path);
  base::ThreadPool::PostTask(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
      base::BindOnce(
          [](base::FilePath path, std::string json) {
            if (!base::WriteFile(path, json)) {
              LOG(WARNING) << "[velo.download] cannot write cache metadata";
            }
          },
          path, std::move(*json)));
}

void DownloadManager::EmitFailed(DownloadId download_id,
                                 const std::string& code,
                                 const std::string& message) {
  base::Value::Dict payload;
  payload.Set("download_id", static_cast<double>(download_id));
  payload.Set("code", code);
  payload.Set("message", message);
  dispatcher_->Dispatch("download.failed", WriteJson(payload));
}

}  // namespace velo
