// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/services/auth/session_json.h"

#include <utility>

#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/values.h"

namespace velo {

namespace {

base::Value::Dict UserToDict(const User& user) {
  base::Value::Dict dict;
  dict.Set("id", user.id);
  dict.Set("username", user.username);
  dict.Set("display_name", user.display_name);
  dict.Set("avatar_file_id", user.avatar_file_id);
  dict.Set("password_change_required", user.password_change_required);
  return dict;
}

base::Value::Dict DeviceToDict(const Device& device) {
  base::Value::Dict dict;
  dict.Set("id", device.id);
  dict.Set("name", device.name);
  dict.Set("platform", device.platform);
  return dict;
}

bool ParseUser(const base::Value::Dict& dict, User* user) {
  const std::string* id = dict.FindString("id");
  const std::string* username = dict.FindString("username");
  if (!id || !username) {
    return false;
  }
  user->id = *id;
  user->username = *username;
  const std::string* display_name = dict.FindString("display_name");
  user->display_name = display_name ? *display_name : std::string();
  const std::string* avatar_file_id = dict.FindString("avatar_file_id");
  user->avatar_file_id = avatar_file_id ? *avatar_file_id : std::string();
  user->password_change_required =
      dict.FindBool("password_change_required").value_or(false);
  return true;
}

bool ParseDevice(const base::Value::Dict& dict, Device* device) {
  const std::string* id = dict.FindString("id");
  const std::string* name = dict.FindString("name");
  const std::string* platform = dict.FindString("platform");
  if (!id || !name || !platform) {
    return false;
  }
  device->id = *id;
  device->name = *name;
  device->platform = *platform;
  return true;
}

}  // namespace

std::string SerializeStoredSession(const StoredSession& session) {
  base::Value::Dict root;
  root.Set("id", session.id);
  root.Set("token", session.token);
  root.Set("expires_at_ms", static_cast<double>(session.expires_at_ms));
  root.Set("absolute_expires_at_ms",
           static_cast<double>(session.absolute_expires_at_ms));
  root.Set("user", UserToDict(session.user));
  root.Set("device", DeviceToDict(session.device));
  std::optional<std::string> json = base::WriteJson(root);
  return json ? *json : std::string();
}

std::optional<StoredSession> DeserializeStoredSession(std::string_view json) {
  std::optional<base::Value::Dict> root =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (!root) {
    return std::nullopt;
  }

  const std::string* token = root->FindString("token");
  const std::optional<double> expires_at = root->FindDouble("expires_at_ms");
  const std::optional<double> absolute_expires_at =
      root->FindDouble("absolute_expires_at_ms");
  const base::Value::Dict* user = root->FindDict("user");
  const base::Value::Dict* device = root->FindDict("device");
  if (!token || token->empty() || !expires_at || !absolute_expires_at ||
      !user || !device) {
    return std::nullopt;
  }

  StoredSession session;
  if (const std::string* id = root->FindString("id")) {
    session.id = *id;
  }
  session.token = *token;
  session.expires_at_ms = static_cast<int64_t>(*expires_at);
  session.absolute_expires_at_ms = static_cast<int64_t>(*absolute_expires_at);
  if (!ParseUser(*user, &session.user) ||
      !ParseDevice(*device, &session.device)) {
    return std::nullopt;
  }
  return session;
}

}  // namespace velo
