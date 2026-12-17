#include "old_game/progression/quest/gm_web_job/native_state_projection.h"
#include "old_game/progression/quest/gm_reward_owner/exp_projector.h"
#include "old_game/progression/quest/gm_reward_owner/native_projector.h"
#include "old_game/progression/quest/gm_reward_owner/account_quest_projector.h"
#include "old_game/progression/quest/account_quest_owner.h"
#include "old_game/progression/quest/gm_reward_owner/achievement_projector.h"
#include "old_game/progression/quest/gm_reward_owner/completion_projector.h"
#include "old_game/player/core/title_book_runtime.h"
#include "old_game/player/core/achievement_runtime.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/exchange_server_character_cache.h"
#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "old_game/economy/mall/quest_shop_runtime.h"
#include "common/manager/data_manager.h"
#include "common/types/compressed_blob.h"
#include "old_data/PVF/pvp_mission/pvp_skill_tree_parameter_script.h"

#include <climits>
#include <cstring>
#include <ctime>
#include <set>

namespace gm_web_job {
namespace {
using namespace gm_reward_owner;


Cell Raw(const void* bytes, size_t size) {
  const uint8_t* begin = static_cast<const uint8_t*>(bytes);
  return Cell::Binary(Bytes(begin, begin + size));
}


bool Unzip(const Cell& cell, size_t size, Bytes& out) {
  if (cell.kind != kBinary || cell.binary.size() < 4u || cell.binary.size() > 65535u ||
      size > 65535u)
    return false;
  out.resize(size);
  unsigned count = static_cast<unsigned>(size);
  return uncompress_zip(reinterpret_cast<char*>(&out[0]),
                        count,
                        reinterpret_cast<const char*>(&cell.binary[0]),
                        cell.binary.size()) == 1 &&
         count == size;
}


bool Compressed(const void* data, size_t size, const Cell& baseline, Cell& out) {
  Bytes before;
  if (!Unzip(baseline, size, before))
    return false;
  if (!std::memcmp(&before[0], data, size)) {
    out = baseline;
    return true;
  }
  Bytes bytes(size + size / 5u + 12u);
  unsigned count = bytes.size();
  if (compress_zip(
          reinterpret_cast<char*>(&bytes[0]), count, static_cast<const char*>(data), size) != 1 ||
      !count || count > bytes.size())
    return false;
  bytes.resize(count);
  out = Cell::Binary(bytes);
  return true;
}


bool Date(uint32_t value, const Cell& baseline, Cell& out) {
  if (baseline.kind != kBinary || baseline.binary.size() != 19u || value > INT_MAX)
    return false;
  const time_t epoch = value;
  struct tm local;
  char text[20] = {};
  if (!localtime_r(&epoch, &local) ||
      std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &local) != 19u)
    return false;
  // Native loaders map a zero DATETIME to Unix0. Preserve that exact old
  // persisted spelling only when it is unchanged; never repair its row.
  if (!value && !std::memcmp(&baseline.binary[0], "0000-00-00 00:00:00", 19u))
    out = baseline;
  else
    out = Raw(text, 19u);
  return true;
}


bool MutableColumn(uint16_t domain, size_t index) {
  if (domain == kWallet || domain == kQuestShop || domain == kCharacterQuest)
    return true;
  if (domain == kCharacterInfo)
    return index == 0u || (index >= 2u && index <= 18u);
  if (domain == kCharacterStat)
    return index == 1u || index == 2u || index == 21u || index == 25u || index == 32u;
  return (domain == kOrdinarySkill || domain == kFairPvpSkill) &&
         (index < 4u || index == 5u || index == 6u);
}


bool PreparedRows(const Intent& intent) {
  if (intent.encoding_version == 3u && !ValidateCompletionOnlyIntent(intent))
    return false;
  std::set<unsigned> seen;
  for (size_t i = 0; i < intent.domains.size(); ++i) {
    const DomainIntent& row = intent.domains[i];
    if (!seen.insert(row.domain).second)
      return false;
    if (row.domain == kTitleBook || row.domain == kAchievement) {
      if (intent.node_kind != 2u || ValidateAchievementDomain(row) != kReady)
        return false;
      continue;
    }
    if (row.domain == kAccountQuestState) {
      if (intent.scope != 2u || ValidateAccountQuestDomain(row) != kReady)
        return false;
      continue;
    }
    if (row.expected.size() != row.desired.size() || row.domain < kWallet ||
        row.domain > kFairPvpSkill)
      return false;
    const size_t count = row.domain == kWallet           ? 1u
                         : row.domain == kQuestShop      ? 2u
                         : row.domain == kCharacterQuest ? 43u
                         : row.domain == kCharacterInfo  ? 24u
                         : row.domain == kCharacterStat  ? 44u
                                                         : 8u;
    if (row.expected.size() != count)
      return false;
    if (row.domain >= kCharacterInfo && ValidateExpDomain(row) != kReady)
      return false;
    if (row.domain <= kCharacterQuest)
      for (size_t j = 0; j < count; ++j) {
        const bool binary = row.domain == kCharacterQuest && (j == 0u || j == 42u);
        const Cell* values[] = {&row.expected[j], &row.desired[j]};
        for (unsigned k = 0; k < 2u; ++k)
          if (values[k]->kind != (binary ? kBinary : kUnsigned) ||
              (binary ? values[k]->number != 0u
                      : values[k]->number > UINT32_MAX || !values[k]->binary.empty()))
            return false;
      }
    if (row.domain == kWallet && row.desired[0].number > INT_MAX)
      return false;
    if (row.domain == kQuestShop &&
        (row.desired[0].number > INT_MAX || row.desired[1].number > 65535u))
      return false;
    if (row.domain == kCharacterQuest &&
        (row.desired[42].binary.size() != 40u || row.expected[42].binary.size() != 40u))
      return false;
    if (row.domain == kCharacterInfo) {
      const unsigned narrow[] = {2, 3, 4, 5, 6, 7, 11, 12, 13};
      for (unsigned j = 0; j < sizeof(narrow) / sizeof(narrow[0]); ++j)
        if (row.desired[narrow[j]].number > 65535u)
          return false;
      const unsigned shorts[] = {9, 10, 14, 15};
      for (unsigned j = 0; j < sizeof(shorts) / sizeof(shorts[0]); ++j)
        if (static_cast<int64_t>(row.desired[shorts[j]].number) < -32768 ||
            static_cast<int64_t>(row.desired[shorts[j]].number) > 32767)
          return false;
    }
    if (row.domain == kCharacterStat &&
        (static_cast<int64_t>(row.desired[1].number) < 0 || row.desired[2].number > 100u ||
         static_cast<int64_t>(row.desired[25].number) < -32768 ||
         static_cast<int64_t>(row.desired[25].number) > 32767 || row.desired[32].number > 65535u))
      return false;
    for (size_t j = 0; j < row.expected.size(); ++j)
      if (!(row.expected[j] == row.desired[j]) && !MutableColumn(row.domain, j))
        return false;
    if (row.domain == kCharacterQuest) {
      Bytes clear;
      if (row.desired.size() != 43u || !Unzip(row.desired[0], 30000u, clear))
        return false;
      for (size_t j = 0; j < clear.size(); ++j)
        if (clear[j] > 1u)
          return false;
    }
  }
  return !seen.empty();
}


Result AccountCacheMatches(CUser* user, const std::vector<Cell>& cells) {
  AccountQuestImage expected;
  if (!DecodeAccountQuestImage(cells, expected))
    return kInvalid;
  uint64_t revision = 0;
  std::vector<AccountQuestCacheRecord> records;
  bool loaded = false, pending_load = false, pending_mutation = false;
  if (!account_quest::AccountQuestOwner::Instance().ReadPureAccountCache(
          user, revision, records, loaded, pending_load, pending_mutation) ||
      !loaded || pending_mutation)
    return kFencePending;
  if (revision != expected.owner_revision || records.size() != expected.states.size())
    return kConflict;
  for (size_t i = 0; i < records.size(); ++i) {
    const AccountQuestStateImage& state = expected.states[i];
    const AccountQuestCacheRecord& record = records[i];
    if (record.quest != state.quest || record.state != state.state ||
        record.trigger != state.trigger || record.revision != state.revision)
      return kConflict;
  }
  return kReady;
}


bool DecodeTitleImage(const std::vector<Cell>& cells, stTitleBook& output) {
  if (ValidateAchievementSnapshotRow(kTitleBook, cells) != kReady)
    return false;
  std::memset(&output, 0, sizeof(output));
  if (!cells[0].number)
    return true;
  uint8_t* banks[] = {&output.category_0[0][0],
                      &output.category_1[0][0],
                      &output.category_2[0][0],
                      &output.category_3[0][0]};
  const size_t sizes[] = {sizeof(output.category_0),
                          sizeof(output.category_1),
                          sizeof(output.category_2),
                          sizeof(output.category_3)};
  for (unsigned bank = 0; bank < 4u; ++bank) {
    Bytes raw;
    if (!Unzip(cells[bank + 1u], sizes[bank], raw))
      return false;
    std::memcpy(banks[bank], &raw[0], raw.size());
  }
  return true;
}


bool DecodeAchievementImage(const std::vector<Cell>& cells, stAchievement_DBData& output) {
  if (ValidateAchievementSnapshotRow(kAchievement, cells) != kReady)
    return false;
  std::memset(&output, 0, sizeof(output));
  if (!cells[0].number)
    return true;
  Bytes raw;
  if (!Unzip(cells[1], sizeof(output.achievements), raw))
    return false;
  std::memcpy(output.achievements, &raw[0], raw.size());
  for (unsigned index = 0; index < 512u; ++index)
    if (output.achievements[index].achievement_id)
      ++output.count;
  return true;
}


bool IsAccountQuest(uint32_t id) {
  Quest* quest = id && id < 30000u && G_CDataManager() ? G_CDataManager()->find_quest(id) : 0;
  return quest && quest->account_quest;
}


bool QuestPostimageWithAccountOverlay(CUser* user, const DomainIntent& row, UserQuest& output) {
  const UserQuest* live = user ? user->getCurCharacQuestR() : 0;
  Bytes clear;
  if (!live || row.desired.size() != 43u || !Unzip(row.desired[0], 30000u, clear))
    return false;
  UserQuest shadow = *live;
  std::memcpy(shadow.clear_quest.clear_quest, &clear[0], clear.size());
  for (uint32_t node = 1u; node < 30000u; ++node)
    if (IsAccountQuest(node))
      shadow.clear_quest.clear_quest[node] = live->clear_quest.clear_quest[node];
  for (unsigned slot = 0; slot < 20u; ++slot) {
    shadow.play_quest[slot] = row.desired[1u + slot * 2u].number;
    shadow.play_quest_trigger[slot] = row.desired[2u + slot * 2u].number;
  }
  for (unsigned slot = 0; slot < 20u; ++slot) {
    if (!IsAccountQuest(live->play_quest[slot]))
      continue;
    unsigned target = slot;
    if (shadow.play_quest[target]) {
      target = 0;
      while (target < 20u && shadow.play_quest[target])
        ++target;
      if (target == 20u)
        return false;
    }
    shadow.play_quest[target] = live->play_quest[slot];
    shadow.play_quest_trigger[target] = live->play_quest_trigger[slot];
  }
  shadow.urgent_quest_index = row.desired[41].number;
  if (IsAccountQuest(live->urgent_quest_index)) {
    if (shadow.urgent_quest_index != static_cast<uint32_t>(-1) && shadow.urgent_quest_index != 0u)
      return false;
    shadow.urgent_quest_index = live->urgent_quest_index;
  }
  std::memcpy(shadow.quest_notify, &row.desired[42].binary[0], 40u);
  output = shadow;
  return true;
}


} // namespace


gm_reward_owner::Result ReadNativeDomain(CUser* user,
                                         uint16_t domain,
                                         const std::vector<gm_reward_owner::Cell>& baseline,
                                         std::vector<gm_reward_owner::Cell>& out) {
  using namespace gm_reward_owner;
  if (!user || !user->getCurCharacR())
    return kIdentityMismatch;
  if (domain == kAccountQuestState) {
    const Result matched = AccountCacheMatches(user, baseline);
    if (matched == kReady)
      out = baseline;
    return matched;
  }
  if (domain == kTitleBook || domain == kAchievement) {
    if (ValidateAchievementSnapshotRow(domain, baseline) != kReady)
      return kInvalid;
    if (domain == kTitleBook) {
      CTitleBook* book = static_cast<CTitleBook*>(
          user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(14)));
      stTitleBook expected, current;
      if (!book || !DecodeTitleImage(baseline, expected))
        return kInvalid;
      book->getData(reinterpret_cast<char*>(&current));
      if (std::memcmp(&expected, &current, sizeof(expected)))
        return kConflict;
    } else {
      CAchievement* achievement = static_cast<CAchievement*>(
          user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(15)));
      stAchievement_DBData expected, current;
      if (!achievement || !DecodeAchievementImage(baseline, expected) ||
          !achievement->CopyGmRaw(current))
        return kInvalid;
      if (expected.count != current.count ||
          std::memcmp(expected.achievements, current.achievements, sizeof(expected.achievements)))
        return kConflict;
      // No native timestamp field exists: keep the independently verified
      // exact SQL datetime. Never synthesize the old getData() current time.
    }
    out = baseline;
    return kReady;
  }
  const _Charac_info::Fields& f = user->getCurCharacR()->fields_;
  std::vector<Cell> cells;
  if (domain == kWallet) {
    CInventory* inventory = user->getCurCharacInvenRefR();
    if (!inventory || inventory->get_money() < 0 || baseline.size() != 1u)
      return kInvalid;
    cells.push_back(Cell::Unsigned(inventory->get_money()));
  } else if (domain == kQuestShop) {
    CQuestShop* shop = static_cast<CQuestShop*>(
        user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(11)));
    if (!shop || baseline.size() != 2u || shop->getQp() < 0 || shop->getPiece() < 0 ||
        shop->getPiece() > 65535)
      return kInvalid;
    cells.push_back(Cell::Unsigned(shop->getQp()));
    cells.push_back(Cell::Unsigned(shop->getPiece()));
  } else if (domain == kCharacterQuest) {
    const UserQuest* live = user->getCurCharacQuestR();
    if (!live)
      return kInvalid;
    UserQuest canonical = *live;
    account_quest::AccountQuestOwner::Instance().RemoveAccountProjection(canonical);
    const UserQuest* quest = &canonical;
    Cell compressed;
    if (!quest || baseline.size() != 43u ||
        !Compressed(quest->clear_quest.getClearedQuest(), 30000u, baseline[0], compressed))
      return kInvalid;
    cells.push_back(compressed);
    for (unsigned i = 0; i < 20u; ++i) {
      cells.push_back(Cell::Unsigned(quest->play_quest[i]));
      cells.push_back(Cell::Unsigned(quest->play_quest_trigger[i]));
    }
    cells.push_back(Cell::Unsigned(quest->urgent_quest_index));
    cells.push_back(Raw(quest->quest_notify, 40u));
  } else if (domain == kCharacterInfo) {
    if (baseline.size() != 24u)
      return kInvalid;
    const _Additioal_info& a = f.additional_info_;
    cells = {Cell::Signed(f.level_),
             Cell::Signed(f.grow_type_.growth_type),
             Cell::Unsigned(a.max_hp),
             Cell::Unsigned(a.max_mp),
             Cell::Unsigned(a.physical_attack),
             Cell::Unsigned(a.physical_defense),
             Cell::Unsigned(a.magical_attack),
             Cell::Unsigned(a.magical_defense),
             Cell::Signed(a.inventory_weight),
             Cell::Signed(a.hp_regen_speed),
             Cell::Signed(a.mp_regen_speed),
             Cell::Unsigned(a.move_speed),
             Cell::Unsigned(a.attack_speed),
             Cell::Unsigned(a.cast_speed),
             Cell::Signed(a.hit_recovery),
             Cell::Signed(a.jump_power),
             Cell::Signed(a.character_weight),
             Raw(a.element_resist, 8u),
             Raw(a.spec_property, 34u),
             Cell::Signed(f.maximum_premium_fatigue_),
             Cell::Signed(f.guild_right_),
             Cell::Unsigned(f.expert_job_),
             Cell::Signed(f.skill_tree_index_),
             Cell::Signed(static_cast<int8_t>(f.event_character_grow_type_))};
  } else if (domain == kCharacterStat) {
    if (baseline.size() != 44u || baseline[26].kind != kBinary || baseline[26].binary.size() != 16u)
      return kUnsupported;
    cells = baseline;
    const int64_t values[] = {static_cast<int8_t>(f.village_),
                              static_cast<int32_t>(f.experience_),
                              f.stamina_,
                              f.fatigue_,
                              f.premium_fatigue_,
                              0,
                              f.used_fatigue_,
                              static_cast<int32_t>(f.tutorial_flag_),
                              f.reliable_person_.GetTradeGoldTotal(),
                              f.reliable_person_.GetTradeGoldTotalBillion(),
                              f.reliable_person_.GetTradeGoldDaily(),
                              static_cast<int32_t>(f.help_abuse_ratio_),
                              static_cast<int32_t>(f.help_abuse_experience_),
                              static_cast<uint32_t>(f.chaos_point_),
                              static_cast<uint32_t>(f.chaos_experience_),
                              static_cast<uint32_t>(f.chaos_mode_count_),
                              static_cast<uint32_t>(f.chaos_kill_count_),
                              static_cast<uint32_t>(f.chaos_die_count_),
                              0,
                              f.assault_count_,
                              f.luck_point_,
                              f.dungeon_play_count_,
                              0,
                              f.expert_job_experience_,
                              static_cast<int8_t>(f.open_coin_flag_),
                              f.fatigue_battery_charging_,
                              0,
                              static_cast<uint32_t>(f.power_war_point_),
                              static_cast<int8_t>(f.previous_village_),
                              f.power_war_assault_count_,
                              f.power_war_victory_count_,
                              0,
                              f.fatigue_grownup_buff_,
                              static_cast<uint32_t>(f.emotion_),
                              f.exp_equip_slot_state_,
                              f.member_dungeon_flag_,
                              static_cast<uint32_t>(f.member_bonus_fatigue_),
                              f.last_play_dungeon_index_,
                              static_cast<int8_t>(f.equipslot_flag_),
                              static_cast<int8_t>(f.channel_equipslot_switch_),
                              static_cast<int8_t>(f.expand_equipslot_switch_),
                              f.visible_flag_.visible_flag,
                              f.growth_power_reward_,
                              0};
    for (unsigned i = 0; i < 44u; ++i)
      if (ExpCellKind(domain, i) != kBinary)
        cells[i] = ExpCellKind(domain, i) == kSigned
                       ? Cell::Signed(values[i])
                       : Cell::Unsigned(static_cast<uint32_t>(values[i]));
    cells[26] = Raw(f.escalade_tutorial_flag_, 16u);
    const unsigned indices[] = {5, 18, 22, 31, 43};
    const uint32_t dates[] = {f.last_play_tick_,
                              static_cast<uint32_t>(f.chaos_die_time_),
                              static_cast<uint32_t>(f.chaos_kill_time_),
                              f.power_war_last_play_time_,
                              static_cast<uint32_t>(f.chaos_response_time_late_)};
    for (unsigned i = 0; i < 5u; ++i)
      if (!Date(dates[i], baseline[indices[i]], cells[indices[i]]))
        return kInvalid;
  } else if (domain == kOrdinarySkill || domain == kFairPvpSkill) {
    SkillSlot* skill = user->getCurCharacSkillR();
    if (!skill || baseline.size() != 8u || !G_CDataManager() ||
        !G_CDataManager()->get_pvp_skill_tree_parameter_script())
      return kInvalid;
    cells = baseline;
    const int points[] = {skill->get_remain_sp_at_index(ENUM_SKILL_TREE_0),
                          skill->get_remain_sp_at_index(ENUM_SKILL_TREE_1),
                          skill->get_remain_sfp_at_index(ENUM_SKILL_TREE_SFP_0),
                          skill->get_remain_sfp_at_index(ENUM_SKILL_TREE_SFP_1)};
    for (unsigned i = 0; i < 4u; ++i) {
      if (points[i] < 0)
        return kInvalid;
      cells[i] = Cell::Unsigned(points[i]);
    }
    cells[4] = Cell::Signed(
        static_cast<int8_t>(G_CDataManager()->get_pvp_skill_tree_parameter_script()->version));
    for (unsigned i = 0; i < 2u; ++i)
      if (!Compressed(skill->get_mastered_skill_tree(i ? ENUM_SKILL_TREE_1 : ENUM_SKILL_TREE_0),
                      408u,
                      baseline[5u + i],
                      cells[5u + i]))
        return kInvalid;
    if (baseline[7].kind == kNull)
      return kUnsupported; // A live default command list is not proof of SQL NULL.
    STSkillCommandData::STCommand commands[50];
    std::memset(commands, 0, sizeof(commands));
    user->get_skill_command_buf(commands);
    if (!Compressed(commands, sizeof(commands), baseline[7], cells[7]))
      return kInvalid;
  } else
    return kUnsupported;
  out.swap(cells);
  return kReady;
}


gm_reward_owner::Result ValidateNativeProjection(CUser* user,
                                                 const gm_reward_owner::Intent& intent) {
  using namespace gm_reward_owner;
  if (!user || !PreparedRows(intent))
    return kUnsupported;
  for (size_t i = 0; i < intent.domains.size(); ++i) {
    const DomainIntent& row = intent.domains[i];
    if (row.domain == kTitleBook || row.domain == kAchievement) {
      std::vector<Cell> old, desired;
      const Result first = ReadNativeDomain(user, row.domain, row.expected, old);
      if (first != kReady && ReadNativeDomain(user, row.domain, row.desired, desired) != kReady)
        return first;
      continue;
    }
    if (row.domain == kAccountQuestState) {
      const Result old = AccountCacheMatches(user, row.expected);
      if (old != kReady && AccountCacheMatches(user, row.desired) != kReady)
        return old;
      continue;
    }
    std::vector<Cell> current;
    const Result read = ReadNativeDomain(user, row.domain, row.expected, current);
    if (read != kReady)
      return read;
    if (current != row.expected && current != row.desired)
      return kConflict;
    if (row.domain == kWallet && !carry_gold::CanMutateWallet(user))
      return kFencePending;
  }
  return kReady;
}


gm_reward_owner::Result ApplyNativeProjection(CUser* user, const gm_reward_owner::Intent& intent) {
  using namespace gm_reward_owner;
  const Result valid = ValidateNativeProjection(user, intent);
  if (valid != kReady)
    return valid;
  if (intent.encoding_version == 3u) {
    const DomainIntent& row = intent.domains[0];
    if (row.domain == kCharacterQuest) {
      UserQuest projected;
      if (!QuestPostimageWithAccountOverlay(user, row, projected))
        return kInvalid;
      *user->getCurCharacQuestR() = projected;
      return kReady;
    }
    if (row.domain == kAchievement) {
      stAchievement_DBData projected;
      CAchievement* achievement = static_cast<CAchievement*>(
          user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(15)));
      if (!achievement || !DecodeAchievementImage(row.desired, projected))
        return kInvalid;
      return achievement->RebaseGmRaw(user, projected) ? kReady : kConflict;
    }
    // AccountQuestOwner applies the independently authorized complete cache
    // image after this stage; no character reward field is acquired here.
    return row.domain == kAccountQuestState ? kReady : kInvalid;
  }

  struct Prepared {
    Bytes clear, first, second;
    stTitleBook title;
    stAchievement_DBData achievement;
    UserQuest quest;
  };

  std::vector<Prepared> prepared(intent.domains.size());
  for (size_t i = 0; i < intent.domains.size(); ++i) {
    const DomainIntent& row = intent.domains[i];
    if (row.domain == kTitleBook &&
        (!DecodeTitleImage(row.desired, prepared[i].title) ||
         !user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(14))))
      return kInvalid;
    if (row.domain == kAchievement &&
        (!DecodeAchievementImage(row.desired, prepared[i].achievement) ||
         !user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(15))))
      return kInvalid;
    if (row.domain == kCharacterQuest &&
        !QuestPostimageWithAccountOverlay(user, row, prepared[i].quest))
      return kInvalid;
    if ((row.domain == kOrdinarySkill || row.domain == kFairPvpSkill) &&
        (!Unzip(row.desired[5], 408u, prepared[i].first) ||
         !Unzip(row.desired[6], 408u, prepared[i].second)))
      return kInvalid;
  }
  // Only the wallet primitive can reject; run it before every other write.
  for (size_t i = 0; i < intent.domains.size(); ++i)
    if (intent.domains[i].domain == kWallet)
      if (!user->getCurCharacInvenRefR()->set_money(intent.domains[i].desired[0].number))
        return kFencePending;
  _Charac_info::Fields& f = user->getCurCharacW()->fields_;
  for (size_t i = 0; i < intent.domains.size(); ++i) {
    const DomainIntent& row = intent.domains[i];
    const std::vector<Cell>& d = row.desired;
    if (row.domain == kTitleBook) {
      CTitleBook* book = static_cast<CTitleBook*>(
          user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(14)));
      if (!book->RebaseGmRaw(user, prepared[i].title))
        return kConflict;
    } else if (row.domain == kAchievement) {
      CAchievement* achievement = static_cast<CAchievement*>(
          user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(15)));
      if (!achievement->RebaseGmRaw(user, prepared[i].achievement))
        return kConflict;
    } else if (row.domain == kQuestShop) {
      CQuestShop* shop = static_cast<CQuestShop*>(
          user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(11)));
      shop->setQp(d[0].number);
      shop->setPiece(d[1].number);
    } else if (row.domain == kCharacterQuest) {
      UserQuest* quest = user->getCurCharacQuestR();
      *quest = prepared[i].quest;
    } else if (row.domain == kCharacterInfo) {
      _Additioal_info& a = f.additional_info_;
      f.level_ = d[0].number;
      a.max_hp = d[2].number;
      a.max_mp = d[3].number;
      a.physical_attack = d[4].number;
      a.physical_defense = d[5].number;
      a.magical_attack = d[6].number;
      a.magical_defense = d[7].number;
      a.inventory_weight = d[8].number;
      a.hp_regen_speed = d[9].number;
      a.mp_regen_speed = d[10].number;
      a.move_speed = d[11].number;
      a.attack_speed = d[12].number;
      a.cast_speed = d[13].number;
      a.hit_recovery = d[14].number;
      a.jump_power = d[15].number;
      a.character_weight = d[16].number;
      std::memcpy(a.element_resist, &d[17].binary[0], 8u);
      std::memcpy(a.spec_property, &d[18].binary[0], 34u);
    } else if (row.domain == kCharacterStat) {
      f.experience_ = d[1].number;
      f.stamina_ = d[2].number;
      f.dungeon_play_count_ = d[21].number;
      f.fatigue_battery_charging_ = d[25].number;
      f.fatigue_grownup_buff_ = d[32].number;
    } else if (row.domain == kOrdinarySkill || row.domain == kFairPvpSkill) {
      SkillSlot* skill = user->getCurCharacSkillR();
      skill->set_skill_slot(reinterpret_cast<char*>(&prepared[i].first[0]),
                            reinterpret_cast<char*>(&prepared[i].second[0]),
                            408);
      skill->set_remain_sp_at_index(d[0].number, ENUM_SKILL_TREE_0);
      skill->set_remain_sp_at_index(d[1].number, ENUM_SKILL_TREE_1);
      skill->set_remain_sfp_at_index(d[2].number, ENUM_SKILL_TREE_SFP_0);
      skill->set_remain_sfp_at_index(d[3].number, ENUM_SKILL_TREE_SFP_1);
    }
  }
  return ValidateNativeProjection(user, intent);
}


bool InvalidateNativeCharacterCache(CUser* user, const gm_reward_owner::Identity& identity) {
  if (!gm_reward_owner::MatchesLiveSession(
          user, identity.authenticated_uid, identity.character_epoch, identity))
    return false;
  exchange_server::CCacheCharacterMgr* manager = exchange_server::GetInstanceCacheCharacterMgr();
  if (!manager)
    return false;
  CACHE_CHARACTER_TYPE* old = 0;
  const int found = manager->GetCacheCharacter(identity.character_no, &old, true);
  if (found != 0 && found != 1)
    return false;
  if (found == 1 && (!old || exchange_server::FreeCharacterMemory(old) != 1))
    return false;
  user->SetValidLastLoginCharac(false);
  user->SetLoadRentalInfoFromExchange(false);
  return true;
}


} // namespace gm_web_job
