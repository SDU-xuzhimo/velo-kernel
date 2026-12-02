// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/support/support_client.h"

#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/values.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/signaling/session_provider.h"

namespace velo {

namespace {

std::string WriteJson(const base::Value::Dict& dict) {
  std::optional<std::string> json = base::WriteJson(dict);
  return json ? *json : std::string("{}");
}

std::string TrimTrailingSlash(std::string url) {
  while (!url.empty() && url.back() == '/') {
    url.pop_back();
  }
  return url;
}

}  // namespace

SupportClient::SupportClient(HttpTransport* transport,
                             SessionProvider* session,
                             EventDispatcher* dispatcher,
                             std::string base_url)
    : transport_(transport),
      session_(session),
      dispatcher_(dispatcher),
      base_url_(TrimTrailingSlash(std::move(base_url))) {}

SupportClient::~SupportClient() = default;

void SupportClient::SubmitLog(const std::string& file_id,
                              const std::string& app_version,
                              const std::string& platform,
                              const std::string& note) {
  if (!session_ || !session_->IsLoggedIn() ||
      session_->session_token().empty()) {
    EmitError("not_logged_in", "Not logged in");
    return;
  }
  if (!transport_ || base_url_.empty() || file_id.empty()) {
    EmitError("invalid_request", "Invalid support log request");
    return;
  }

  base::Value::Dict body;
  body.Set("file_id", file_id);
  body.Set("app_version", app_version);
  body.Set("platform", platform);
  if (!note.empty()) {
    body.Set("note", note);
  }

  HttpRequest request;
  request.method = "POST";
  request.url = base_url_ + "/support/logs";
  request.body = WriteJson(body);
  request.follow_redirects = false;
  request.headers["Accept"] = "application/json";
  request.headers["Content-Type"] = "application/json";
  request.headers["Authorization"] =
      "Bearer " + session_->session_token();
  transport_->Send(
      std::move(request),
      base::BindOnce(&SupportClient::OnResponse,
                     weak_factory_.GetWeakPtr(), file_id));
}

void SupportClient::SubmitCrash(const std::string& file_id,
                                const std::string& kind,
                                const std::string& app_version,
                                const std::string& platform,
                                const std::string& device,
                                const std::string& process_type,
                                int64_t crash_time_ms,
                                const std::string& signature) {
  if (!session_ || !session_->IsLoggedIn() ||
      session_->session_token().empty()) {
    EmitCrashError("not_logged_in", "Not logged in");
    return;
  }
  if (!transport_ || base_url_.empty() || file_id.empty()) {
    EmitCrashError("invalid_request", "Invalid crash report request");
    return;
  }

  base::Value::Dict body;
  body.Set("file_id", file_id);
  body.Set("kind", kind);
  body.Set("app_version", app_version);
  body.Set("platform", platform);
  body.Set("device", device);
  body.Set("process_type", process_type);
  body.Set("crash_time_ms", static_cast<double>(crash_time_ms));
  if (!signature.empty()) {
    body.Set("signature", signature);
  }

  HttpRequest request;
  request.method = "POST";
  request.url = base_url_ + "/support/crashes";
  request.body = WriteJson(body);
  // Native minidump symbolization can take longer than the default API timeout.
  request.timeout_seconds = 180;
  request.follow_redirects = false;
  request.headers["Accept"] = "application/json";
  request.headers["Content-Type"] = "application/json";
  request.headers["Authorization"] = "Bearer " + session_->session_token();
  transport_->Send(std::move(request),
                   base::BindOnce(&SupportClient::OnCrashResponse,
                                  weak_factory_.GetWeakPtr(), file_id));
}

void SupportClient::OnCrashResponse(const std::string& file_id,
                                    HttpResponse response) {
  if (response.net_error != 0) {
    EmitCrashError("network_error", "Network request failed");
    return;
  }
  if (response.status_code < 200 || response.status_code >= 300) {
    std::string code = "http_error";
    std::string message = "Crash report request failed";
    std::optional<base::Value::Dict> root =
        base::JSONReader::ReadDict(response.body, base::JSON_PARSE_RFC, 4);
    if (root) {
      const base::Value::Dict* error = root->FindDict("error");
      if (error) {
        if (const std::string* value = error->FindString("code")) {
          code = *value;
        }
        if (const std::string* value = error->FindString("message")) {
          message = *value;
        }
      }
    }
    EmitCrashError(code, message);
    return;
  }

  base::Value::Dict payload;
  payload.Set("file_id", file_id);
  std::optional<base::Value::Dict> root =
      base::JSONReader::ReadDict(response.body, base::JSON_PARSE_RFC, 4);
  if (root) {
    const base::Value::Dict* crash = root->FindDict("crash");
    if (crash) {
      if (const std::string* id = crash->FindString("id")) {
        payload.Set("id", *id);
      }
      if (const std::string* status =
              crash->FindString("symbolization_status")) {
        payload.Set("symbolization_status", *status);
      }
      if (crash->FindBool("has_stack").value_or(false)) {
        payload.Set("has_stack", true);
      }
    }
  }
  dispatcher_->Dispatch("support.crash.uploaded", WriteJson(payload));
}

void SupportClient::EmitCrashError(const std::string& code,
                                   const std::string& message) {
  base::Value::Dict payload;
  payload.Set("code", code);
  payload.Set("message", message);
  dispatcher_->Dispatch("support.crash.error", WriteJson(payload));
}

void SupportClient::OnResponse(const std::string& file_id,
                               HttpResponse response) {
  if (response.net_error != 0) {
    EmitError("network_error", "Network request failed");
    return;
  }
  if (response.status_code < 200 || response.status_code >= 300) {
    std::string code = "http_error";
    std::string message = "Support log request failed";
    std::optional<base::Value::Dict> root = base::JSONReader::ReadDict(
        response.body, base::JSON_PARSE_RFC, 4);
    if (root) {
      const base::Value::Dict* error = root->FindDict("error");
      if (error) {
        if (const std::string* value = error->FindString("code")) {
          code = *value;
        }
        if (const std::string* value = error->FindString("message")) {
          message = *value;
        }
      }
    }
    EmitError(code, message);
    return;
  }

  base::Value::Dict payload;
  payload.Set("file_id", file_id);
  std::optional<base::Value::Dict> root =
      base::JSONReader::ReadDict(response.body, base::JSON_PARSE_RFC, 4);
  if (root) {
    const base::Value::Dict* log = root->FindDict("log");
    if (log) {
      if (const std::string* id = log->FindString("id")) {
        payload.Set("id", *id);
      }
    }
  }
  dispatcher_->Dispatch("support.log.uploaded", WriteJson(payload));
}

void SupportClient::EmitError(const std::string& code,
                              const std::string& message) {
  base::Value::Dict payload;
  payload.Set("code", code);
  payload.Set("message", message);
  dispatcher_->Dispatch("support.log.error", WriteJson(payload));
}

}  // namespace velo
