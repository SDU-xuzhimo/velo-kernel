// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_VOICE_VOICE_JSON_H_
#define VELO_FEATURES_VOICE_VOICE_JSON_H_

#include <string>

#include "base/values.h"

#include <json.hpp>

namespace velo {

std::string JsonToString(const nlohmann::json& json);
bool JsonToValue(const nlohmann::json& json, base::Value* value);
bool JsonToDict(const nlohmann::json& json, base::Value::Dict* dict);
nlohmann::json ValueToJson(const base::Value& value);

}  // namespace velo

#endif  // VELO_FEATURES_VOICE_VOICE_JSON_H_
