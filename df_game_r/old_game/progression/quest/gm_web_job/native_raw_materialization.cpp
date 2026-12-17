#include "old_game/player/core/cuser.h"
#include "old_game/player/core/achievement_runtime.h"
#include "old_game/player/core/title_book_runtime.h"
#include "old_data/db/character/load_etc_payload.h"
#include "old_game/progression/quest/quest_state_runtime.h"

#include <cstring>
#include <map>

namespace {

bool DecodeRawCommands(const SIG_LOAD_SKILL& data, std::map<int, STSkillCommandData>& commands) {
  unsigned previous = 0;
  bool tail = false;
  for (unsigned slot = 0; slot < 50u; ++slot) {
    const uint8_t* raw = data.skill_commands[slot].raw;
    const uint32_t bits = static_cast<uint32_t>(raw[0]) | (static_cast<uint32_t>(raw[1]) << 8) |
        (static_cast<uint32_t>(raw[2]) << 16) | (static_cast<uint32_t>(raw[3]) << 24);
    if (!bits) { tail = true; continue; }
    const unsigned id = bits & 0x3fffu;
    const unsigned count = bits >> 29;
    if (tail || id <= previous || !count || count > 5u) return false;
    const uint32_t used_mask = ((1u << (count * 3u)) - 1u) << 14;
    if (bits & ~(0xe0003fffu | used_mask)) return false;
    STSkillCommandData value;
    value.word_00 = id;
    value.byte_02 = count;
    for (unsigned key = 0; key < count; ++key) value.raw_03[key] = (bits >> (14u + key * 3u)) & 7u;
    commands.insert(std::make_pair(static_cast<int>(id), value));
    previous = id;
  }
  return true;
}


}  // namespace


bool UserQuest::RebaseGmRaw(CUser* user, const SIG_LOAD_QUEST& payload) {
  if (!user || payload.error_code || !payload.charac_no ||
      user->getCurCharacNo() != static_cast<int>(payload.charac_no) ||
      user->getCurCharacQuestR() != this) return false;
  for (unsigned index = 0; index < 30000u; ++index)
    if (payload.clear_quest[index].clear_flag > 1u) return false;
  // Preserve every raw slot/trigger/notification byte, including fields a
  // new PVF no longer recognizes. Normal verification runs only after the
  // separately installed recovery/publication barrier permits it.
  std::memcpy(play_quest, payload.play_quest, sizeof(play_quest));
  std::memcpy(play_quest_trigger, payload.play_quest_trigger, sizeof(play_quest_trigger));
  std::memcpy(clear_quest.clear_quest, payload.clear_quest, sizeof(payload.clear_quest));
  urgent_quest_index = payload.urgent_quest_index;
  std::memcpy(quest_notify, payload.quest_notify, sizeof(quest_notify));
  return true;
}


bool CAchievement::RebaseGmRaw(CUser* user, const stAchievement_DBData& data) {
  if (!user || !user->getCurCharacR() || data.count > 512u ||
      user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(15)) != this) return false;
  std::map<unsigned int, stAchievement> next;
  for (unsigned index = 0; index < data.count; ++index) {
    const stAchievement& item = data.achievements[index];
    if (!item.achievement_id || !next.insert(std::make_pair(item.achievement_id, item)).second) return false;
  }
  // Validate/build before changing either field; fourth progress word and
  // unrelated persisted IDs survive. Keep old CData flags and the 0x28 ABI.
  owner_ = user;
  achievements_.swap(next);
  return true;
}


bool CAchievement::CopyGmRaw(stAchievement_DBData& output) const {
  if (achievements_.size() > 512u) return false;
  for (std::map<unsigned int, stAchievement>::const_iterator it = achievements_.begin();
      it != achievements_.end(); ++it)
    if (!it->first || it->second.achievement_id != it->first) return false;
  stAchievement_DBData staged;
  std::memset(&staged, 0, sizeof(staged));
  for (std::map<unsigned int, stAchievement>::const_iterator it = achievements_.begin();
      it != achievements_.end(); ++it) staged.achievements[staged.count++] = it->second;
  // The native object does not own SQL last_update_time. Preserve that column
  // through the attested Q6 image; getData() synthesizes current time.
  staged.last_update_time = 0;
  output = staged;
  return true;
}


bool CTitleBook::RebaseGmRaw(CUser* user, const stTitleBook& data) {
  if (!user || !user->getCurCharacR() ||
      user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(14)) != this) return false;
  owner_ = user;
  std::memcpy(&title_book_, &data, sizeof(title_book_));
  return true;
}


bool CUser::RebaseGmRawSkill(const SIG_LOAD_SKILL& data) {
  if (!PreflightGmRawSkill(data)) return false;
  std::map<int, STSkillCommandData> commands;
  if (!DecodeRawCommands(data, commands)) return false;
  static_assert(sizeof(skill_commands_) == sizeof(data.skill_commands),
      "private raw load must preserve the complete native fifty-command image");
  SkillSlot* skill = getCurCharacSkillR();
  skill->set_skill_slot(reinterpret_cast<char*>(const_cast<_Mastered_skill*>(data.first_tree)),
      reinterpret_cast<char*>(const_cast<_Mastered_skill*>(data.second_tree)), sizeof(data.first_tree));
  skill->set_remain_sp(data.remain_sp, data.remain_sp_second,
      data.remain_sfp_first, data.remain_sfp_second);
  std::memcpy(skill_commands_, data.skill_commands, sizeof(skill_commands_));
  getSkillCommand()->swap(commands);
  return true;
}


bool CUser::PreflightGmRawSkill(const SIG_LOAD_SKILL& data) const {
  if (!getCurCharacR() || !getCurCharacSkillR() || !getSkillCommand() || data.result ||
      data.charac_no != static_cast<unsigned>(getCurCharacNo()) ||
      data.remain_sp > 0x7fffffffu || data.remain_sp_second > 0x7fffffffu ||
      data.remain_sfp_first > 0x7fffffffu || data.remain_sfp_second > 0x7fffffffu) return false;
  std::map<int, STSkillCommandData> commands;
  return DecodeRawCommands(data, commands);
}


void CUserCharacInfo::BindGmRawSelection(_Charac_info* current, _Charac_info* tagged) {
  current_charac_ = current;
  tag_charac_ = tagged;
}


void CInventory::BindGmRawParent(CUser* user) {
  parent_ = user;
}


