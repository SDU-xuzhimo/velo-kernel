// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_MESSAGING_USER_PROFILE_H_
#define VELO_FEATURES_MESSAGING_USER_PROFILE_H_

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace velo {

// 用户资料以 user_id 为 key；消息只保存 sender 快照作为 fallback。
struct UserProfile {
  UserProfile();
  UserProfile(const UserProfile&);
  UserProfile& operator=(const UserProfile&);
  ~UserProfile();

  std::string user_id;
  std::string display_name;
  std::string avatar_file_id;
  // 服务端资料版本，修改昵称/头像时单调递增。
  int64_t profile_updated_at = 0;
  // 客户端最近一次向服务端确认资料的时间。
  int64_t last_checked_at = 0;
  // 仅内存字段：资料是在哪一代连接上确认的。
  int64_t checked_generation = 0;
};

// 全局资料缓存。跨频道、跨 Fragment 复用，按 user_id 去重。
class UserProfileCache {
 public:
  UserProfileCache();
  UserProfileCache(const UserProfileCache&) = delete;
  UserProfileCache& operator=(const UserProfileCache&) = delete;
  ~UserProfileCache();

  // 即使版本没变，也定期回源一次，兜底旧服务端缺少版本字段的情况。
  static constexpr int64_t kRefreshIntervalMs = 10 * 60 * 1000;

  const UserProfile* Find(const std::string& user_id) const;
  bool NeedsRefresh(const std::string& user_id, int64_t now_ms) const;
  // 返回昵称或头像是否发生可见变化；版本只会前进，不会被旧响应覆盖。
  bool Upsert(UserProfile profile, int64_t now_ms);
  void MarkChecked(const std::string& user_id, int64_t now_ms);
  void SetProfiles(std::vector<UserProfile> profiles);
  void BumpGeneration();
  void Clear();

  int64_t generation() const { return generation_; }
  const std::map<std::string, UserProfile>& profiles() const {
    return profiles_;
  }

 private:
  std::map<std::string, UserProfile> profiles_;
  int64_t generation_ = 0;
};

}  // namespace velo

#endif  // VELO_FEATURES_MESSAGING_USER_PROFILE_H_
