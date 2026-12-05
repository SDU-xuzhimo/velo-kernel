// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <utility>

#include "velo/features/messaging/user_profile.h"

namespace velo {

UserProfile::UserProfile() = default;
UserProfile::UserProfile(const UserProfile&) = default;
UserProfile& UserProfile::operator=(const UserProfile&) = default;
UserProfile::~UserProfile() = default;

UserProfileCache::UserProfileCache() = default;
UserProfileCache::~UserProfileCache() = default;

const UserProfile* UserProfileCache::Find(const std::string& user_id) const {
  auto it = profiles_.find(user_id);
  return it == profiles_.end() ? nullptr : &it->second;
}

bool UserProfileCache::NeedsRefresh(const std::string& user_id,
                                    int64_t now_ms) const {
  const UserProfile* profile = Find(user_id);
  if (!profile) {
    return true;
  }
  if (profile->checked_generation < generation_) {
    return true;
  }
  if (profile->last_checked_at <= 0) {
    return true;
  }
  return now_ms - profile->last_checked_at >= kRefreshIntervalMs;
}

bool UserProfileCache::Upsert(UserProfile profile, int64_t now_ms) {
  if (profile.user_id.empty()) {
    return false;
  }
  auto it = profiles_.find(profile.user_id);
  if (it == profiles_.end()) {
    profile.last_checked_at = now_ms;
    profile.checked_generation = generation_;
    profiles_.emplace(profile.user_id, std::move(profile));
    return true;
  }

  UserProfile& cached = it->second;
  // 网络响应可能乱序；版本更旧的资料不能覆盖更新的缓存。
  if (profile.profile_updated_at > 0 && cached.profile_updated_at > 0 &&
      profile.profile_updated_at < cached.profile_updated_at) {
    MarkChecked(cached.user_id, now_ms);
    return false;
  }

  const bool visible_changed = cached.display_name != profile.display_name ||
                               cached.avatar_file_id != profile.avatar_file_id;
  cached.display_name = std::move(profile.display_name);
  cached.avatar_file_id = std::move(profile.avatar_file_id);
  cached.profile_updated_at = profile.profile_updated_at;
  cached.last_checked_at = now_ms;
  cached.checked_generation = generation_;
  return visible_changed;
}

void UserProfileCache::MarkChecked(const std::string& user_id, int64_t now_ms) {
  auto it = profiles_.find(user_id);
  if (it == profiles_.end()) {
    return;
  }
  it->second.last_checked_at = now_ms;
  it->second.checked_generation = generation_;
}

void UserProfileCache::SetProfiles(std::vector<UserProfile> profiles) {
  for (UserProfile& profile : profiles) {
    if (profile.user_id.empty()) {
      continue;
    }
    // 磁盘数据只补空缺；若网络已经更新过同一用户，保留更新后的内存值。
    auto it = profiles_.find(profile.user_id);
    if (it != profiles_.end()) {
      continue;
    }
    profile.checked_generation = generation_;
    profiles_.emplace(profile.user_id, std::move(profile));
  }
}

void UserProfileCache::BumpGeneration() {
  ++generation_;
}

void UserProfileCache::Clear() {
  profiles_.clear();
  generation_ = 0;
}

}  // namespace velo
