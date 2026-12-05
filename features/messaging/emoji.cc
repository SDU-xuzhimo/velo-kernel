// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/messaging/emoji.h"

#include <utility>

namespace velo {

EmojiItem::EmojiItem() = default;
EmojiItem::EmojiItem(const EmojiItem&) = default;
EmojiItem& EmojiItem::operator=(const EmojiItem&) = default;
EmojiItem::~EmojiItem() = default;

EmojiPack::EmojiPack() = default;
EmojiPack::EmojiPack(const EmojiPack&) = default;
EmojiPack& EmojiPack::operator=(const EmojiPack&) = default;
EmojiPack::~EmojiPack() = default;

namespace {

constexpr char kYellowPackId[] = "qq_yellow";

void AddItem(EmojiPack* pack,
             const char* id,
             const char* name,
             const char* text) {
  EmojiItem item;
  item.pack_id = pack->id;
  item.item_id = id;
  item.name = name;
  item.text = text;
  pack->items.push_back(std::move(item));
}

}  // namespace

const EmojiCatalog& EmojiCatalog::Get() {
  static const EmojiCatalog* catalog = new EmojiCatalog();
  return *catalog;
}

EmojiCatalog::~EmojiCatalog() = default;

EmojiCatalog::EmojiCatalog() {
  EmojiPack pack;
  pack.id = kYellowPackId;
  pack.name = "小黄豆";
  pack.version = 1;
  AddItem(&pack, "001", "微笑", "😀");
  AddItem(&pack, "002", "呲牙", "😃");
  AddItem(&pack, "003", "大笑", "😄");
  AddItem(&pack, "004", "开心", "😁");
  AddItem(&pack, "005", "咧嘴", "😆");
  AddItem(&pack, "006", "汗", "😅");
  AddItem(&pack, "007", "笑哭", "😂");
  AddItem(&pack, "008", "笑翻", "🤣");
  AddItem(&pack, "009", "害羞", "😊");
  AddItem(&pack, "010", "天使", "😇");
  AddItem(&pack, "011", "呵呵", "🙂");
  AddItem(&pack, "012", "倒脸", "🙃");
  AddItem(&pack, "013", "眨眼", "😉");
  AddItem(&pack, "014", "舒服", "😌");
  AddItem(&pack, "015", "喜欢", "😍");
  AddItem(&pack, "016", "爱心眼", "🥰");
  AddItem(&pack, "017", "亲亲", "😘");
  AddItem(&pack, "018", "好吃", "😋");
  AddItem(&pack, "019", "吐舌", "😛");
  AddItem(&pack, "020", "调皮", "😝");
  AddItem(&pack, "021", "滑稽", "😜");
  AddItem(&pack, "022", "疯狂", "🤪");
  AddItem(&pack, "023", "挑眉", "🤨");
  AddItem(&pack, "024", "思考", "🧐");
  AddItem(&pack, "025", "书呆", "🤓");
  AddItem(&pack, "026", "酷", "😎");
  AddItem(&pack, "027", "庆祝", "🥳");
  AddItem(&pack, "028", "得意", "😏");
  AddItem(&pack, "029", "无语", "😒");
  AddItem(&pack, "030", "失望", "😞");
  AddItem(&pack, "031", "失落", "😔");
  AddItem(&pack, "032", "担心", "😟");
  AddItem(&pack, "033", "难过", "😕");
  AddItem(&pack, "034", "不开心", "🙁");
  AddItem(&pack, "035", "委屈", "☹️");
  AddItem(&pack, "036", "难受", "😣");
  AddItem(&pack, "037", "纠结", "😖");
  AddItem(&pack, "038", "累", "😫");
  AddItem(&pack, "039", "疲惫", "😩");
  AddItem(&pack, "040", "可怜", "🥺");
  AddItem(&pack, "041", "流泪", "😢");
  AddItem(&pack, "042", "大哭", "😭");
  AddItem(&pack, "043", "生气", "😤");
  AddItem(&pack, "044", "愤怒", "😠");
  AddItem(&pack, "045", "暴怒", "😡");
  AddItem(&pack, "046", "骂人", "🤬");
  AddItem(&pack, "047", "爆炸", "🤯");
  AddItem(&pack, "048", "脸红", "😳");
  AddItem(&pack, "049", "热", "🥵");
  AddItem(&pack, "050", "冷", "🥶");
  AddItem(&pack, "051", "惊恐", "😱");
  AddItem(&pack, "052", "害怕", "😨");
  AddItem(&pack, "053", "冷汗", "😰");
  AddItem(&pack, "054", "汗颜", "😥");
  AddItem(&pack, "055", "流汗", "😓");
  AddItem(&pack, "056", "抱抱", "🤗");
  AddItem(&pack, "057", "疑问", "🤔");
  AddItem(&pack, "058", "偷笑", "🤭");
  AddItem(&pack, "059", "嘘", "🤫");
  AddItem(&pack, "060", "说谎", "🤥");
  AddItem(&pack, "061", "沉默", "😶");
  AddItem(&pack, "062", "普通", "😐");
  AddItem(&pack, "063", "无语脸", "😑");
  AddItem(&pack, "064", "尴尬", "😬");
  AddItem(&pack, "065", "翻白眼", "🙄");
  AddItem(&pack, "066", "惊讶", "😯");
  AddItem(&pack, "067", "张嘴", "😦");
  AddItem(&pack, "068", "吃惊", "😧");
  AddItem(&pack, "069", "哦", "😮");
  AddItem(&pack, "070", "震惊", "😲");
  AddItem(&pack, "071", "困", "🥱");
  AddItem(&pack, "072", "睡觉", "😴");
  AddItem(&pack, "073", "流口水", "🤤");
  AddItem(&pack, "074", "打瞌睡", "😪");
  AddItem(&pack, "075", "晕", "😵");
  AddItem(&pack, "076", "闭嘴", "🤐");
  AddItem(&pack, "077", "醉", "🥴");
  AddItem(&pack, "078", "恶心", "🤢");
  AddItem(&pack, "079", "呕吐", "🤮");
  AddItem(&pack, "080", "喷嚏", "🤧");
  AddItem(&pack, "081", "口罩", "😷");
  AddItem(&pack, "082", "发烧", "🤒");
  AddItem(&pack, "083", "受伤", "🤕");
  AddItem(&pack, "084", "发财", "🤑");
  AddItem(&pack, "085", "牛仔", "🤠");
  AddItem(&pack, "086", "恶魔笑", "😈");
  AddItem(&pack, "087", "恶魔", "👿");
  AddItem(&pack, "088", "小丑", "🤡");
  AddItem(&pack, "089", "便便", "💩");
  AddItem(&pack, "090", "幽灵", "👻");
  AddItem(&pack, "091", "骷髅", "💀");
  AddItem(&pack, "092", "外星人", "👽");
  AddItem(&pack, "093", "怪物", "👾");
  AddItem(&pack, "094", "机器人", "🤖");
  AddItem(&pack, "095", "南瓜", "🎃");
  AddItem(&pack, "096", "小猫", "😺");
  AddItem(&pack, "097", "猫笑", "😸");
  AddItem(&pack, "098", "猫笑哭", "😹");
  AddItem(&pack, "099", "猫爱心", "😻");
  AddItem(&pack, "100", "猫坏笑", "😼");
  packs_.push_back(std::move(pack));
}

const EmojiPack* EmojiCatalog::FindPack(const std::string& pack_id) const {
  for (const EmojiPack& pack : packs_) {
    if (pack.id == pack_id) {
      return &pack;
    }
  }
  return nullptr;
}

const EmojiItem* EmojiCatalog::FindItem(const std::string& pack_id,
                                        const std::string& item_id) const {
  const EmojiPack* pack = FindPack(pack_id);
  if (!pack) {
    return nullptr;
  }
  for (const EmojiItem& item : pack->items) {
    if (item.item_id == item_id) {
      return &item;
    }
  }
  return nullptr;
}

std::string EmojiCatalog::EncodeToken(const std::string& pack_id,
                                      const std::string& item_id) const {
  if (!FindItem(pack_id, item_id)) {
    return std::string();
  }
  return "[emoji:" + pack_id + ":" + item_id + "]";
}

std::string EmojiCatalog::DisplayText(const std::string& body) const {
  std::string out;
  size_t pos = 0;
  while (pos < body.size()) {
    const size_t start = body.find("[emoji:", pos);
    if (start == std::string::npos) {
      out.append(body, pos, std::string::npos);
      break;
    }
    out.append(body, pos, start - pos);
    const size_t end = body.find(']', start + 7);
    if (end == std::string::npos) {
      out.append(body, start, std::string::npos);
      break;
    }
    const std::string token = body.substr(start + 7, end - start - 7);
    const size_t separator = token.find(':');
    if (separator == std::string::npos) {
      out.append(body, start, end - start + 1);
      pos = end + 1;
      continue;
    }
    const EmojiItem* item = FindItem(token.substr(0, separator),
                                     token.substr(separator + 1));
    if (item) {
      out.append(item->text);
    } else {
      out.append(body, start, end - start + 1);
    }
    pos = end + 1;
  }
  return out;
}

base::Value::Dict EmojiCatalog::ToValue() const {
  base::Value::List pack_list;
  for (const EmojiPack& pack : packs_) {
    base::Value::Dict pack_dict;
    pack_dict.Set("id", pack.id);
    pack_dict.Set("name", pack.name);
    pack_dict.Set("version", pack.version);
    pack_dict.Set("builtin", true);
    base::Value::List items;
    for (const EmojiItem& item : pack.items) {
      base::Value::Dict item_dict;
      item_dict.Set("id", item.item_id);
      item_dict.Set("name", item.name);
      item_dict.Set("text", item.text);
      item_dict.Set("asset", item.asset);
      items.Append(std::move(item_dict));
    }
    pack_dict.Set("items", std::move(items));
    pack_list.Append(std::move(pack_dict));
  }
  base::Value::Dict result;
  result.Set("packs", std::move(pack_list));
  return result;
}

}  // namespace velo
