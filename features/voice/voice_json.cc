// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/voice/voice_json.h"

#include <optional>

#include "base/json/json_reader.h"
#include "base/json/json_writer.h"

namespace velo {

std::string JsonToString(const nlohmann::json& json) {
  return json.dump();
}

bool JsonToValue(const nlohmann::json& json, base::Value* value) {
  if (!value) {
    return false;
  }
  std::optional<base::Value> parsed =
      base::JSONReader::Read(JsonToString(json), base::JSON_PARSE_RFC);
  if (!parsed) {
    return false;
  }
  *value = std::move(*parsed);
  return true;
}

bool JsonToDict(const nlohmann::json& json, base::Value::Dict* dict) {
  if (!dict) {
    return false;
  }
  std::optional<base::Value::Dict> parsed =
      base::JSONReader::ReadDict(JsonToString(json), base::JSON_PARSE_RFC);
  if (!parsed) {
    return false;
  }
  *dict = std::move(*parsed);
  return true;
}

nlohmann::json ValueToJson(const base::Value& value) {
  std::optional<std::string> text = base::WriteJson(value);
  if (!text) {
    return nlohmann::json::object();
  }
  nlohmann::json parsed = nlohmann::json::parse(*text, nullptr, false);
  if (parsed.is_discarded()) {
    return nlohmann::json::object();
  }
  return parsed;
}

}  // namespace velo
