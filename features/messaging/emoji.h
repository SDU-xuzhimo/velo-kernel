// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_MESSAGING_EMOJI_H_
#define VELO_FEATURES_MESSAGING_EMOJI_H_

#include <string>
#include <vector>

#include "base/values.h"

namespace velo {

// 内置表情项。asset 为空时使用 text 作为平台字体渲染的兜底。
struct EmojiItem {
  EmojiItem();
  EmojiItem(const EmojiItem&);
  EmojiItem& operator=(const EmojiItem&);
  ~EmojiItem();

  std::string pack_id;
  std::string item_id;
  std::string name;
  std::string text;
  std::string asset;
};

struct EmojiPack {
  EmojiPack();
  EmojiPack(const EmojiPack&);
  EmojiPack& operator=(const EmojiPack&);
  ~EmojiPack();

  std::string id;
  std::string name;
  int version = 1;
  std::vector<EmojiItem> items;
};

// 内置表情目录。消息 body 用 [emoji:pack:id] token 存储，
// 渲染时由平台根据 EmojiItem 决定显示字体字符或图片资源。
class EmojiCatalog {
 public:
  static const EmojiCatalog& Get();

  EmojiCatalog(const EmojiCatalog&) = delete;
  EmojiCatalog& operator=(const EmojiCatalog&) = delete;
  ~EmojiCatalog();

  const EmojiPack* FindPack(const std::string& pack_id) const;
  const EmojiItem* FindItem(const std::string& pack_id,
                            const std::string& item_id) const;
  const std::vector<EmojiPack>& packs() const { return packs_; }

  // 返回 [emoji:pack:id]；不存在的表情返回空字符串。
  std::string EncodeToken(const std::string& pack_id,
                          const std::string& item_id) const;
  // 把 body 中的合法 emoji token 替换为可显示的文本。
  std::string DisplayText(const std::string& body) const;
  // 供 Java UI 构建表情面板。
  base::Value::Dict ToValue() const;

 private:
  EmojiCatalog();

  std::vector<EmojiPack> packs_;
};

}  // namespace velo

#endif  // VELO_FEATURES_MESSAGING_EMOJI_H_
