#include "old_game/progression/quest/gm_web_job/native_load_publication.h"
#include "old_data/db/character/gm_web_job/private_raw_load.h"
#include "old_game/progression/quest/gm_web_job/native_session_authority.h"
#include "old_game/progression/quest/gm_web_job/native_state_projection.h"
#include "old_game/progression/quest/gm_web_job/native_save_bridge.h"
#include "old_game/progression/quest/gm_reward_owner/achievement_projector.h"
#include "old_game/progression/quest/gm_reward_owner/exp_projector.h"
#include "old_game/progression/quest/account_quest_owner.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/achievement_runtime.h"
#include "old_game/player/core/title_book_runtime.h"
#include "old_game/player/core/character_dispatchers.h"
#include "old_game/economy/mall/quest_shop_runtime.h"
#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "old_game/world/region/game_world.h"
#include "old_data/db/character/load_etc_payload.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "common/manager/global_data.h"
#include "common/types/compressed_blob.h"
#include "common/manager/data_manager.h"
#include "old_data/PVF/pvp_mission/pvp_skill_tree_parameter_script.h"

#include <climits>
#include <chrono>
#include <cstring>
#include <ctime>
#include <limits>
#include <set>
#include <type_traits>

namespace gm_web_job {
namespace {
using namespace gm_reward_owner;

NativeLoadPublication* publication = 0;

// SIG_LOAD_ETC declares legacy constructor/destructor symbols. The transport
// snapshot owns only bytes, and its complete native assignment must remain
// trivial: a future container or nontrivial-assignment change fails this build.
struct FreshEtcWire { uint8_t bytes[84832u]; };
static_assert(sizeof(SIG_LOAD_ETC) == sizeof(FreshEtcWire), "fresh ETC wire size changed");
// The native GCC4.9 libstdc++ lacks the later std copy traits. Its equivalent
// compiler intrinsics check the byte DTO and complete legacy assignment.
static_assert(__is_pod(FreshEtcWire), "fresh ETC byte DTO must be trivial");
static_assert(__has_trivial_assign(SIG_LOAD_ETC),
    "fresh ETC may not contain an owning/native nontrivial copy assignment");


uint32_t NormalPrerequisites() {
  return (1u << gm_web_job_legacy::kCharacterBaseline) |
      (1u << gm_web_job_legacy::kInventoryBaseline) | (1u << gm_web_job_legacy::kQuestBaseline);
}


bool QueueFreshEtc(const Identity& current, const Bytes& bytes) {
  if (bytes.size() != sizeof(SIG_LOAD_ETC)) return false;
  BigStreamPool* pool = GlobalData::big_stream_pool();
  MsgQueueMgr* queues = GlobalData::msgq_mgr();
  if (!pool || !queues) return false;
  Stream* stream = pool->Acquire(__FILE__, __LINE__);
  if (!stream) return false;
  CStreamGuard guard(stream, true);
  if (!stream->enable_in(sizeof(SIG_LOAD_ETC) + 8u)) return false;
  *guard << 32;
  *guard << current.routing_user;
  void* body = guard.GetInBufferUntyped(sizeof(SIG_LOAD_ETC));
  if (!body) return false;
  std::memcpy(body, &bytes[0], bytes.size());
  // The original typed Inter receiver and dispatcher retain their error and
  // success0 semantics. Main Tick never invokes an old callback directly.
  return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}


uint64_t Now() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
}


bool Nonzero(const Digest& value) {
  for (unsigned i = 0; i < 32u; ++i) if (value.bytes[i]) return true;
  return false;
}


Digest CopyDigest(const uint8_t* value) {
  Digest result;
  std::memcpy(result.bytes, value, sizeof(result.bytes));
  return result;
}


uint8_t Section(uint16_t domain) {
  if (domain == kWallet) return gm_web_job_legacy::kInventoryBaseline;
  if (domain == kCharacterQuest) return gm_web_job_legacy::kQuestBaseline;
  if (domain == kCharacterInfo || domain == kCharacterStat) return gm_web_job_legacy::kCharacterBaseline;
  if (domain == kAccountQuestState) return gm_web_job_legacy::kAccountBaseline;
  return domain >= kQuestShop && domain <= kAchievement ? gm_web_job_legacy::kEtcBaseline : 0;
}


bool Inflate(const Cell& cell, size_t length, Bytes& bytes) {
  if (cell.kind != kBinary || cell.number || cell.binary.size() < 4u ||
      cell.binary.size() > 65535u || !length || length > 65535u) return false;
  bytes.resize(length);
  unsigned count = length;
  return uncompress_zip(reinterpret_cast<char*>(&bytes[0]), count,
      reinterpret_cast<const char*>(&cell.binary[0]), cell.binary.size()) == 1 && count == length;
}


bool Scalar(const Cell& value, uint8_t kind, int64_t low, uint64_t high) {
  if (value.kind != kind || !value.binary.empty()) return false;
  if (kind == kSigned) {
    const int64_t number = static_cast<int64_t>(value.number);
    return number >= low && (number < 0 || static_cast<uint64_t>(number) <= high);
  }
  return value.number <= high;
}


bool DateSeconds(const Cell& value, uint32_t& seconds) {
  if (value.kind != kBinary || value.number || value.binary.size() != 19u) return false;
  if (!std::memcmp(&value.binary[0], "0000-00-00 00:00:00", 19u)) { seconds = 0; return true; }
  char text[20] = {};
  std::memcpy(text, &value.binary[0], 19u);
  struct tm date = {};
  date.tm_isdst = -1;
  char* end = strptime(text, "%Y-%m-%d %H:%M:%S", &date);
  if (!end || *end) return false;
  const time_t stamp = mktime(&date);
  if (stamp < 0 || static_cast<uint64_t>(stamp) > INT_MAX) return false;
  char roundtrip[20] = {};
  if (strftime(roundtrip, sizeof(roundtrip), "%Y-%m-%d %H:%M:%S", &date) != 19u ||
      std::memcmp(text, roundtrip, 19u)) return false;
  seconds = stamp;
  return true;
}


bool ValidRawDomain(uint16_t domain, const std::vector<Cell>& cells) {
  if (domain == kWallet) return cells.size() == 1u && Scalar(cells[0], kUnsigned, 0, INT_MAX);
  if (domain == kQuestShop) return cells.size() == 2u && Scalar(cells[0], kUnsigned, 0, INT_MAX) &&
      Scalar(cells[1], kUnsigned, 0, 65535u);
  if (domain == kCharacterQuest) {
    if (cells.size() != 43u || cells[42].kind != kBinary || cells[42].number || cells[42].binary.size() != 40u)
      return false;
    for (unsigned i = 1; i < 42u; ++i) if (!Scalar(cells[i], kUnsigned, 0, UINT32_MAX)) return false;
    Bytes clear;
    if (!Inflate(cells[0], 30000u, clear)) return false;
    for (unsigned i = 0; i < clear.size(); ++i) if (clear[i] > 1u) return false;
    return true;
  }
  if (domain == kTitleBook || domain == kAchievement)
    return ValidateAchievementSnapshotRow(domain, cells) == kReady;
  if (domain == kAccountQuestState) {
    AccountQuestImage image;
    return DecodeAccountQuestImage(cells, image) && ValidAccountQuestImage(image);
  }
  DomainIntent row;
  row.domain = domain; row.expected = cells; row.desired = cells;
  if (ValidateExpDomain(row) != kReady) return false;
  if (domain == kCharacterInfo) {
    if (!Scalar(cells[1], kSigned, -128, 127u)) return false;
    const unsigned u16[] = {2, 3, 4, 5, 6, 7, 11, 12, 13, 19};
    for (unsigned i = 0; i < sizeof(u16) / sizeof(u16[0]); ++i)
      if (cells[u16[i]].number > 65535u) return false;
    const unsigned s16[] = {9, 10, 14, 15};
    for (unsigned i = 0; i < sizeof(s16) / sizeof(s16[0]); ++i)
      if (!Scalar(cells[s16[i]], kSigned, -32768, 32767u)) return false;
    return cells[20].number <= 255u && cells[21].number <= INT_MAX &&
        Scalar(cells[22], kSigned, -128, 127u) && Scalar(cells[23], kSigned, -128, 127u);
  }
  if (domain == kCharacterStat) {
    if (cells[1].number > INT_MAX || cells[2].number > 100u || cells[26].binary.size() != 16u) return false;
    const unsigned u16[] = {3, 4, 6, 32, 36};
    for (unsigned i = 0; i < sizeof(u16) / sizeof(u16[0]); ++i) if (cells[u16[i]].number > 65535u) return false;
    const unsigned s8[] = {0, 24, 28, 38, 39, 40};
    for (unsigned i = 0; i < sizeof(s8) / sizeof(s8[0]); ++i)
      if (!Scalar(cells[s8[i]], kSigned, -128, 127u)) return false;
    if (!Scalar(cells[25], kSigned, -32768, 32767u) || !Scalar(cells[27], kUnsigned, 0, 32767u) ||
        !Scalar(cells[33], kUnsigned, 0, 32767u) || cells[34].number > 255u ||
        cells[35].number > 1u || cells[41].number > 255u || cells[42].number > 255u) return false;
    const unsigned dates[] = {5, 18, 22, 31, 43}; uint32_t seconds = 0;
    for (unsigned i = 0; i < sizeof(dates) / sizeof(dates[0]); ++i)
      if (!DateSeconds(cells[dates[i]], seconds)) return false;
  }
  if (domain == kOrdinarySkill || domain == kFairPvpSkill) {
    Bytes commands;
    if (cells[7].kind != kNull && !Inflate(cells[7], 200u, commands)) return false;
  }
  return true;
}


struct PreparedRaw {
  SIG_LOAD_QUEST quest;
  SIG_LOAD_SKILL skill;
  stTitleBook title;
  stAchievement_DBData achievement;
  AccountQuestImage account;
  gm_reward_owner::AccountQuestCacheProjection account_cache;
  uint32_t dates[5];
  bool has_account;
  PreparedRaw() : has_account(false) {}
};


bool PrepareRaw(const Identity& current, const Digest& key, const Digest& hash,
    const std::map<uint16_t, std::vector<Cell> >& images, PreparedRaw& raw) {
  for (std::map<uint16_t, std::vector<Cell> >::const_iterator it = images.begin(); it != images.end(); ++it)
    if (!ValidRawDomain(it->first, it->second)) return false;
  const uint16_t skill_domain = images.count(kOrdinarySkill) ? kOrdinarySkill : kFairPvpSkill;
  const unsigned required[] = {kWallet, kQuestShop, kCharacterQuest, kCharacterInfo, kCharacterStat,
      skill_domain, kTitleBook, kAchievement};
  for (unsigned i = 0; i < sizeof(required) / sizeof(required[0]); ++i) if (!images.count(required[i])) return false;
  if (images.count(kOrdinarySkill) && images.count(kFairPvpSkill)) return false;
  const std::vector<Cell>& quest = images.find(kCharacterQuest)->second;
  raw.quest.charac_no = current.character_no; raw.quest.error_code = 0; raw.quest.raw_08 = 0;
  Bytes bytes;
  if (!Inflate(quest[0], 30000u, bytes)) return false;
  std::memcpy(raw.quest.clear_quest, &bytes[0], 30000u);
  for (unsigned i = 0; i < 20u; ++i) {
    raw.quest.play_quest[i] = quest[1u + i * 2u].number;
    raw.quest.play_quest_trigger[i] = quest[2u + i * 2u].number;
  }
  raw.quest.urgent_quest_index = quest[41].number;
  std::memcpy(raw.quest.quest_notify, &quest[42].binary[0], 40u);
  const std::vector<Cell>& skill = images.find(skill_domain)->second;
  raw.skill.charac_no = current.character_no; raw.skill.result = 0;
  raw.skill.remain_sp = skill[0].number; raw.skill.remain_sp_second = skill[1].number;
  raw.skill.remain_sfp_first = skill[2].number; raw.skill.remain_sfp_second = skill[3].number;
  raw.skill.script_version = skill[4].number;
  if (!Inflate(skill[5], 408u, bytes)) return false;
  std::memcpy(raw.skill.first_tree, &bytes[0], 408u);
  if (!Inflate(skill[6], 408u, bytes)) return false;
  std::memcpy(raw.skill.second_tree, &bytes[0], 408u);
  std::memset(raw.skill.skill_commands, 0, sizeof(raw.skill.skill_commands));
  if (skill[7].kind != kNull) {
    if (!Inflate(skill[7], sizeof(raw.skill.skill_commands), bytes)) return false;
    std::memcpy(raw.skill.skill_commands, &bytes[0], bytes.size());
  }
  const std::vector<Cell>& title = images.find(kTitleBook)->second;
  std::memset(&raw.title, 0, sizeof(raw.title));
  void* banks[] = {raw.title.category_0, raw.title.category_1, raw.title.category_2, raw.title.category_3};
  const size_t sizes[] = {sizeof(raw.title.category_0), sizeof(raw.title.category_1),
      sizeof(raw.title.category_2), sizeof(raw.title.category_3)};
  if (title[0].number) for (unsigned i = 0; i < 4u; ++i) {
    if (!Inflate(title[i + 1u], sizes[i], bytes)) return false;
    std::memcpy(banks[i], &bytes[0], sizes[i]);
  }
  std::memset(&raw.achievement, 0, sizeof(raw.achievement));
  const std::vector<Cell>& achievement = images.find(kAchievement)->second;
  if (achievement[0].number) {
    if (!Inflate(achievement[1], sizeof(raw.achievement.achievements), bytes)) return false;
    std::memcpy(raw.achievement.achievements, &bytes[0], bytes.size());
    while (raw.achievement.count < 512u && raw.achievement.achievements[raw.achievement.count].achievement_id)
      ++raw.achievement.count;
    if (!DateSeconds(achievement[2], raw.achievement.last_update_time)) return false;
  }
  const unsigned date_columns[] = {5, 18, 22, 31, 43};
  const std::vector<Cell>& stat = images.find(kCharacterStat)->second;
  for (unsigned i = 0; i < 5u; ++i) if (!DateSeconds(stat[date_columns[i]], raw.dates[i])) return false;
  if (images.count(kAccountQuestState)) {
    raw.has_account = true;
    if (!DecodeAccountQuestImage(images.find(kAccountQuestState)->second, raw.account) ||
        !BuildAccountQuestCacheProjection(current, raw.account, key, hash, raw.account_cache)) return false;
  }
  return true;
}


void ApplyInfoStat(CUser* user, const std::map<uint16_t, std::vector<Cell> >& images, const PreparedRaw& raw) {
  const std::vector<Cell>& d = images.find(kCharacterInfo)->second;
  _Charac_info::Fields& f = user->getCurCharacW()->fields_;
  _Additioal_info& a = f.additional_info_;
  f.level_ = d[0].number; f.grow_type_.growth_type = d[1].number;
  a.max_hp = d[2].number; a.max_mp = d[3].number; a.physical_attack = d[4].number;
  a.physical_defense = d[5].number; a.magical_attack = d[6].number; a.magical_defense = d[7].number;
  a.inventory_weight = d[8].number; a.hp_regen_speed = d[9].number; a.mp_regen_speed = d[10].number;
  a.move_speed = d[11].number; a.attack_speed = d[12].number; a.cast_speed = d[13].number;
  a.hit_recovery = d[14].number; a.jump_power = d[15].number; a.character_weight = d[16].number;
  std::memcpy(a.element_resist, &d[17].binary[0], 8u); std::memcpy(a.spec_property, &d[18].binary[0], 34u);
  f.maximum_premium_fatigue_ = d[19].number; f.guild_right_ = d[20].number;
  f.expert_job_ = d[21].number; f.skill_tree_index_ = d[22].number; f.event_character_grow_type_ = d[23].number;
  const std::vector<Cell>& s = images.find(kCharacterStat)->second;
  f.village_ = s[0].number; f.experience_ = s[1].number; f.stamina_ = s[2].number;
  f.fatigue_ = s[3].number; f.premium_fatigue_ = s[4].number; f.last_play_tick_ = raw.dates[0];
  f.used_fatigue_ = s[6].number; f.tutorial_flag_ = s[7].number;
  f.reliable_person_.InitTradeGold(s[8].number, s[9].number, s[10].number);
  f.help_abuse_ratio_ = s[11].number; f.help_abuse_experience_ = s[12].number;
  f.chaos_point_ = s[13].number; f.chaos_experience_ = s[14].number; f.chaos_mode_count_ = s[15].number;
  f.chaos_kill_count_ = s[16].number; f.chaos_die_count_ = s[17].number; f.chaos_die_time_ = raw.dates[1];
  f.assault_count_ = s[19].number; f.luck_point_ = s[20].number; f.dungeon_play_count_ = s[21].number;
  f.chaos_kill_time_ = raw.dates[2]; f.expert_job_experience_ = s[23].number; f.open_coin_flag_ = s[24].number;
  f.fatigue_battery_charging_ = s[25].number; std::memcpy(f.escalade_tutorial_flag_, &s[26].binary[0], 16u);
  f.power_war_point_ = s[27].number; f.previous_village_ = s[28].number;
  f.power_war_assault_count_ = s[29].number; f.power_war_victory_count_ = s[30].number;
  f.power_war_last_play_time_ = raw.dates[3]; f.fatigue_grownup_buff_ = s[32].number;
  f.emotion_ = s[33].number; f.exp_equip_slot_state_ = s[34].number; f.member_dungeon_flag_ = s[35].number;
  f.member_bonus_fatigue_ = s[36].number; f.last_play_dungeon_index_ = s[37].number;
  f.equipslot_flag_ = s[38].number; f.channel_equipslot_switch_ = s[39].number;
  f.expand_equipslot_switch_ = s[40].number; f.visible_flag_.visible_flag = s[41].number;
  f.growth_power_reward_ = s[42].number; f.chaos_response_time_late_ = raw.dates[4];
}


}  // namespace


NativeFrozenIntentSink::~NativeFrozenIntentSink() {}


NativePrivateRawLoadBridge::~NativePrivateRawLoadBridge() {}


NativeRawStage::Read::Read() : nonce(0), size(0), complete(false) {}


NativeRawStage::NativeRawStage() : active_(false) {}


void NativeRawStage::Clear() {
  active_ = false; current_ = Identity(); accepted_ = Intent(); hash_ = Digest();
  reads_.clear(); images_.clear();
}


bool NativeRawStage::Begin(const Identity& current, const Intent& accepted, const Digest& hash, uint16_t skill_domain) {
  Bytes bytes; Digest actual;
  if (!ValidIdentity(current) || !SameOwner(current, accepted.accepted_identity) ||
      Validate(accepted) != kReady || !Encode(accepted, bytes) || !Hash(bytes, actual) || actual != hash ||
      (skill_domain != kOrdinarySkill && skill_domain != kFairPvpSkill)) return false;
  for (size_t i = 0; i < accepted.domains.size(); ++i)
    if ((accepted.domains[i].domain == kOrdinarySkill || accepted.domains[i].domain == kFairPvpSkill) &&
        accepted.domains[i].domain != skill_domain) return false;
  Clear(); active_ = true; current_ = current; accepted_ = accepted; hash_ = hash;
  const uint16_t required[] = {kWallet, kQuestShop, kCharacterQuest, kCharacterInfo, kCharacterStat,
      skill_domain, kTitleBook, kAchievement};
  for (unsigned i = 0; i < sizeof(required) / sizeof(required[0]); ++i) reads_[required[i]] = Read();
  if (accepted.scope == 2u) reads_[kAccountQuestState] = Read();
  return true;
}


bool NativeRawStage::Register(const gm_web_job_legacy::RecoveryLoadProof& proof, uint16_t domain, uint64_t nonce) {
  std::map<uint16_t, Read>::iterator it = reads_.find(domain);
  if (!active_ || it == reads_.end() || it->second.nonce || !nonce || !proof.permit_token ||
      proof.section != Section(domain) || !SameSession(proof.identity, current_) ||
      proof.entitlement_key != accepted_.entitlement_key || proof.payload_hash != hash_) return false;
  for (std::map<uint16_t, Read>::const_iterator old = reads_.begin(); old != reads_.end(); ++old)
    if (old->second.nonce == nonce) return false;
  it->second.proof = proof; it->second.nonce = nonce;
  return true;
}


bool NativeRawStage::Request(uint16_t domain, gm_web_job_raw::Message& output) const {
  std::map<uint16_t, Read>::const_iterator it = reads_.find(domain);
  if (!active_ || it == reads_.end() || !it->second.nonce || it->second.complete) return false;
  const Read& read = it->second;
  std::memset(&output, 0, sizeof(output));
  output.magic = gm_web_job_raw::kMagic; output.version = gm_web_job_raw::kVersion;
  output.operation = gm_web_job_raw::kReadDomain;
  output.identity = gm_reward_db::EncodeIdentity(current_);
  output.permit_token = read.proof.permit_token; output.section = read.proof.section; output.domain = domain;
  output.nonce = read.nonce;
  std::memcpy(output.entitlement_key, accepted_.entitlement_key.bytes, 32u);
  std::memcpy(output.accepted_hash, hash_.bytes, 32u);
  std::memcpy(output.snapshot_hash, read.snapshot_hash.bytes, 32u);
  output.payload_size = read.size; output.chunk_offset = read.bytes.size();
  return true;
}


bool NativeRawStage::Accept(const gm_web_job_raw::Message& reply) {
  if (!active_ || !gm_web_job_raw::ValidMessage(reply, current_.routing_user, true) ||
      reply.result != kReady + 1u || !SameSession(gm_reward_db::DecodeIdentity(reply.identity), current_) ||
      CopyDigest(reply.entitlement_key) != accepted_.entitlement_key || CopyDigest(reply.accepted_hash) != hash_)
    return false;
  std::map<uint16_t, Read>::iterator it = reads_.find(reply.domain);
  if (it == reads_.end()) return false;
  Read& read = it->second;
  if (!read.nonce || read.complete || reply.nonce != read.nonce || reply.permit_token != read.proof.permit_token ||
      reply.section != read.proof.section || reply.chunk_offset != read.bytes.size() ||
      !reply.payload_size || reply.payload_size > 131072u || !reply.chunk_size ||
      reply.chunk_size > reply.payload_size - reply.chunk_offset || !Nonzero(CopyDigest(reply.snapshot_hash))) return false;
  const Digest snapshot = CopyDigest(reply.snapshot_hash);
  if (read.size && (read.size != reply.payload_size || read.snapshot_hash != snapshot)) return false;
  if (!read.size) { read.size = reply.payload_size; read.snapshot_hash = snapshot; }
  read.bytes.insert(read.bytes.end(), reply.chunk, reply.chunk + reply.chunk_size);
  if (read.bytes.size() != read.size) return true;
  Digest actual; std::vector<Cell> cells;
  if (!Hash(read.bytes, actual) || actual != read.snapshot_hash ||
      !gm_web_job_db::DecodeCells(read.bytes, cells) || !ValidRawDomain(reply.domain, cells)) {
    read.bytes.clear(); read.size = 0; read.snapshot_hash = Digest(); return false;
  }
  for (size_t i = 0; i < accepted_.domains.size(); ++i) if (accepted_.domains[i].domain == reply.domain &&
      cells != accepted_.domains[i].expected && cells != accepted_.domains[i].desired) {
    read.bytes.clear(); read.size = 0; read.snapshot_hash = Digest(); return false;
  }
  read.cells = cells; read.complete = true; images_[reply.domain] = cells;
  Bytes().swap(read.bytes);
  return true;
}


bool NativeRawStage::Complete() const {
  if (!active_ || reads_.empty() || images_.size() != reads_.size()) return false;
  for (std::map<uint16_t, Read>::const_iterator it = reads_.begin(); it != reads_.end(); ++it)
    if (!it->second.complete) return false;
  return true;
}


bool NativeRawStage::ReadyFor(const Identity& identity, const Digest& key, const Digest& hash) const {
  return active_ && SameSession(identity, current_) && accepted_.entitlement_key == key && hash_ == hash;
}


const std::map<uint16_t, std::vector<gm_reward_owner::Cell> >& NativeRawStage::Images() const {
  return images_;
}


NativeLoadPublication::State::State() : phase(kRecovering), materialized(false), pure_selection(true),
    started_sections(0), completed_sections(0), retry_after(0), fresh_etc_queued(false), owner_pair_nonce(0),
    owner_pair_size(0), owner_pair_pending(false), owner_pair_ready(false) {}


NativeLoadPublication::NativeLoadPublication(Owner& owner, NativePrivateRawLoadBridge& bridge)
    : owner_(owner), bridge_(bridge), sequence_(0) {}


bool NativeLoadPublication::Matched(CUser* user, const State& state) const {
  uint64_t uid = 0; Identity current;
  return owner_.IsOwnerThread() && state.phase != kDetached && user && ResolveNativeAuthenticatedUid(user, uid) &&
      CaptureLiveSession(user, uid, owner_.Epoch(user), current) && SameSession(current, state.identity);
}


bool NativeLoadPublication::BeginSelection(CUser* user, const MSG_CHARAC_SELECT& selection) {
  if (!owner_.Enabled() || !owner_.IsOwnerThread() || !user || user->get_state() != 2 ||
      !user->isLocked4DataLoad() || !user->getCurCharacR()) return false;
  std::map<CUser*, State>::const_iterator old = states_.find(user);
  if (old != states_.end() && old->second.phase != kDetached) return false;
  if (!owner_.BeginRecovery(user)) return false;
  uint64_t uid = 0; State state;
  if (!ResolveNativeAuthenticatedUid(user, uid) || !CaptureLiveSession(user, uid, owner_.Epoch(user), state.identity)) {
    owner_.Detach(user); return false;
  }
  state.selection = selection;
  states_[user] = state;
  return true;
}


bool NativeLoadPublication::AcceptedFrozen(CUser* user, const Identity& current, const Intent& accepted, const Digest& hash) {
  std::map<CUser*, State>::iterator it = states_.find(user);
  if (it == states_.end() || !Matched(user, it->second) || it->second.phase != kRecovering ||
      !SameSession(current, it->second.identity)) return false;
  State& state = it->second;
  if (!state.raw.ReadyFor(current, accepted.entitlement_key, hash)) {
    const uint16_t skill_domain = G_GameWorld() && G_GameWorld()->IsPvPSkilTreeChannel() ? kFairPvpSkill : kOrdinarySkill;
    if (!state.raw.Begin(current, accepted, hash, skill_domain)) return false;
    state.materialized = false;
    const uint16_t domains[] = {kWallet, kQuestShop, kCharacterQuest, kCharacterInfo, kCharacterStat,
        skill_domain, kTitleBook, kAchievement, kAccountQuestState};
    for (unsigned i = 0; i < sizeof(domains) / sizeof(domains[0]); ++i) {
      if (domains[i] == kAccountQuestState && accepted.scope != 2u) continue;
      gm_web_job_legacy::RecoveryLoadProof proof;
      if (sequence_ == std::numeric_limits<uint64_t>::max() ||
          !bridge_.CopyPrivateRawLoadProof(current, accepted.entitlement_key, hash, Section(domains[i]), proof) ||
          !state.raw.Register(proof, domains[i], ++sequence_)) { state.raw.Clear(); return false; }
    }
  }
  if (state.materialized) return true;
  if (state.raw.Complete()) return Materialize(user, state, accepted, hash);
  state.retry_after = Now() + 1000u;
  for (uint16_t domain = kWallet; domain <= kAccountQuestState; ++domain) {
    gm_web_job_raw::Message request;
    if (state.raw.Request(domain, request) &&
        (request.chunk_offset || bridge_.RegisterPrivateRawRead(request))) (void)gm_web_job_raw::Queue(request);
  }
  return false;
}


bool NativeLoadPublication::Materialize(CUser* user, State& state, const Intent& accepted, const Digest& hash) {
  if (!Matched(user, state) || state.phase != kRecovering || !state.raw.Complete() ||
      !state.raw.ReadyFor(state.identity, accepted.entitlement_key, hash) ||
      !user->getCurCharacInvenR() || !user->getCurCharacSkillR() || !user->getCurCharacQuestR() ||
      !carry_gold::CanMutateWallet(user)) return false;
  PreparedRaw raw;
  if (!PrepareRaw(state.identity, accepted.entitlement_key, hash, state.raw.Images(), raw) ||
      !user->PreflightGmRawSkill(raw.skill) || !G_CDataManager() ||
      !G_CDataManager()->get_pvp_skill_tree_parameter_script() ||
      static_cast<uint8_t>(G_CDataManager()->get_pvp_skill_tree_parameter_script()->version) != raw.skill.script_version)
    return false;
  CTitleBook* title = static_cast<CTitleBook*>(user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(14)));
  CAchievement* achievement = static_cast<CAchievement*>(user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(15)));
  CQuestShop* shop = static_cast<CQuestShop*>(user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(11)));
  if (!title || !achievement || !shop) return false;
  UserQuest shadow = *user->getCurCharacQuestR();
  std::memcpy(shadow.play_quest, raw.quest.play_quest, sizeof(shadow.play_quest));
  std::memcpy(shadow.play_quest_trigger, raw.quest.play_quest_trigger, sizeof(shadow.play_quest_trigger));
  std::memcpy(shadow.clear_quest.clear_quest, raw.quest.clear_quest, 30000u);
  shadow.urgent_quest_index = raw.quest.urgent_quest_index;
  std::memcpy(shadow.quest_notify, raw.quest.quest_notify, sizeof(shadow.quest_notify));
  if (raw.has_account && !account_quest::AccountQuestOwner::Instance().PreflightPureRebaseAccountWithQuest(
      user, raw.account_cache, *this, shadow)) return false;
  // All raw domains, object references, canonical codecs and the complete
  // account projection have passed before the first selected-field write.
  if (!user->getCurCharacInvenR()->set_money(state.raw.Images().find(kWallet)->second[0].number)) return false;
  ApplyInfoStat(user, state.raw.Images(), raw);
  const std::vector<Cell>& qp = state.raw.Images().find(kQuestShop)->second;
  shop->setQp(qp[0].number); shop->setPiece(qp[1].number);
  if (!user->getCurCharacQuestR()->RebaseGmRaw(user, raw.quest) || !user->RebaseGmRawSkill(raw.skill) ||
      !title->RebaseGmRaw(user, raw.title) || !achievement->RebaseGmRaw(user, raw.achievement) ||
      (raw.has_account && !account_quest::AccountQuestOwner::Instance().PureRebaseAccountWithQuest(
          user, raw.account_cache, *this, shadow))) { state.phase = kBlocked; return false; }
  if (!Matched(user, state) || ValidateNativeProjection(user, accepted) != kReady) { state.phase = kBlocked; return false; }
  state.materialized = true;
  return true;
}


bool NativeLoadPublication::OnPrivateRawReply(CUser* user, const gm_web_job_raw::Message& reply) {
  std::map<CUser*, State>::iterator it = states_.find(user);
  if (reply.operation == gm_web_job_raw::kReadRecoveryOwnerPair) {
    return it != states_.end() && Matched(user, it->second) && it->second.phase == kRecovering &&
        AcceptOwnerPair(it->second, reply);
  }
  if (it == states_.end() || !Matched(user, it->second) || it->second.phase != kRecovering ||
      it->second.materialized || !it->second.raw.Accept(reply)) return false;
  gm_web_job_raw::Message next;
  if (it->second.raw.Request(reply.domain, next)) (void)gm_web_job_raw::Queue(next);
  return true;
}


bool NativeLoadPublication::QueueOwnerPair(State& state) {
  if (!state.owner_pair_pending || !state.owner_pair_nonce || !state.owner_pair_proof.permit_token) return false;
  gm_web_job_raw::Message request;
  std::memset(&request, 0, sizeof(request));
  request.magic = gm_web_job_raw::kMagic; request.version = gm_web_job_raw::kVersion;
  request.operation = gm_web_job_raw::kReadRecoveryOwnerPair;
  request.identity = gm_reward_db::EncodeIdentity(state.identity);
  request.permit_token = state.owner_pair_proof.permit_token; request.nonce = state.owner_pair_nonce;
  request.payload_size = state.owner_pair_size; request.chunk_offset = state.owner_pair_bytes.size();
  std::memcpy(request.snapshot_hash, state.owner_pair_hash.bytes, 32u);
  return (request.chunk_offset || bridge_.RegisterPrivateOwnerPairRead(request)) && gm_web_job_raw::Queue(request);
}


bool NativeLoadPublication::AcceptOwnerPair(State& state, const gm_web_job_raw::Message& reply) {
  if (!state.owner_pair_pending || !gm_web_job_raw::ValidMessage(reply, state.identity.routing_user, true) ||
      reply.operation != gm_web_job_raw::kReadRecoveryOwnerPair || reply.result != kReady + 1u ||
      !SameSession(gm_reward_db::DecodeIdentity(reply.identity), state.identity) ||
      reply.permit_token != state.owner_pair_proof.permit_token || reply.nonce != state.owner_pair_nonce ||
      reply.chunk_offset != state.owner_pair_bytes.size() || !reply.payload_size || reply.payload_size > 1024u ||
      !Nonzero(CopyDigest(reply.snapshot_hash))) return false;
  const Digest snapshot = CopyDigest(reply.snapshot_hash);
  if (state.owner_pair_size && (state.owner_pair_size != reply.payload_size || state.owner_pair_hash != snapshot)) return false;
  if (!state.owner_pair_size) { state.owner_pair_size = reply.payload_size; state.owner_pair_hash = snapshot; }
  state.owner_pair_bytes.insert(state.owner_pair_bytes.end(), reply.chunk, reply.chunk + reply.chunk_size);
  if (state.owner_pair_bytes.size() != state.owner_pair_size) return QueueOwnerPair(state);
  Digest actual; gm_web_job_db::OwnerStateFacts facts;
  if (!Hash(state.owner_pair_bytes, actual) || actual != state.owner_pair_hash ||
      !gm_web_job_db::DecodeOwnerState(state.owner_pair_bytes, facts) || !SameOwner(facts.owner, state.identity)) {
    state.owner_pair_pending = false; state.owner_pair_ready = false;
    state.owner_pair_bytes.clear(); state.owner_pair_size = 0; state.owner_pair_hash = Digest();
    state.retry_after = Now() + 1000u;
    return false;
  }
  state.owner_pair_facts = facts;
  state.owner_pair_pending = false; state.owner_pair_ready = true;
  state.retry_after = Now() + 1000u;
  return true;
}


bool NativeLoadPublication::RecoveryReleased(CUser* user, const Identity& current) {
  std::map<CUser*, State>::iterator it = states_.find(user);
  if (it == states_.end() || !Matched(user, it->second) || !SameSession(current, it->second.identity) ||
      (it->second.phase != kRecovering && it->second.phase != kResumeReady)) return false;
  State& state = it->second;
  if (state.phase == kResumeReady) return true;
  if (state.owner_pair_ready) {
    // QueryPending(currentB) being empty says nothing about A's account
    // fence. Only the separate actual owner-pair SELECT permits publication.
    if (!state.owner_pair_facts.CanPrepare() || state.owner_pair_facts.account.pending ||
        state.owner_pair_facts.character.pending || state.owner_pair_facts.foreign_account_pending) {
      if (state.retry_after > Now()) return false;
      state.owner_pair_ready = false;
    } else {
      state.raw.Clear(); state.phase = kResumeReady;
      return true;
    }
  }
  if (!state.owner_pair_pending) {
    if (state.retry_after > Now()) return false;
    if (sequence_ == std::numeric_limits<uint64_t>::max() ||
        !bridge_.CopyPrivateOwnerPairProof(current, state.owner_pair_proof) ||
        !SameSession(state.owner_pair_proof.identity, current) || state.owner_pair_proof.section != 0u ||
        !state.owner_pair_proof.permit_token || Nonzero(state.owner_pair_proof.entitlement_key) ||
        Nonzero(state.owner_pair_proof.payload_hash)) return false;
    state.owner_pair_nonce = ++sequence_; state.owner_pair_pending = true;
    state.owner_pair_size = 0; state.owner_pair_hash = Digest(); state.owner_pair_bytes.clear();
  }
  state.retry_after = Now() + 1000u;
  (void)QueueOwnerPair(state);
  return false;
}


bool NativeLoadPublication::PendingRecipient(CUser* user, uint32_t& recipient) const {
  recipient = 0;
  std::map<CUser*, State>::const_iterator it = states_.find(user);
  if (it == states_.end() || !Matched(user, it->second) || it->second.phase != kRecovering ||
      !SameOwner(it->second.owner_pair_facts.owner, it->second.identity) ||
      !it->second.owner_pair_facts.foreign_account_pending ||
      !it->second.owner_pair_facts.account.pending || !it->second.owner_pair_facts.pending_character_no ||
      it->second.owner_pair_facts.pending_character_no == it->second.identity.character_no) return false;
  recipient = it->second.owner_pair_facts.pending_character_no;
  return true;
}


bool NativeLoadPublication::Authorize(CUser* user, const gm_reward_owner::AccountQuestCacheProjection& projection) const {
  std::map<CUser*, State>::const_iterator it = states_.find(user);
  if (it == states_.end() || !Matched(user, it->second) || it->second.phase != kRecovering ||
      !it->second.raw.Complete() || !it->second.raw.ReadyFor(projection.current_identity,
          projection.entitlement_key, projection.step_hash) || !it->second.raw.Images().count(kAccountQuestState)) return false;
  AccountQuestImage image; AccountQuestCacheProjection expected;
  if (!DecodeAccountQuestImage(it->second.raw.Images().find(kAccountQuestState)->second, image) ||
      !BuildAccountQuestCacheProjection(it->second.identity, image, projection.entitlement_key,
          projection.step_hash, expected) || expected.snapshot_hash != projection.snapshot_hash ||
      expected.account_revision != projection.account_revision || expected.records.size() != projection.records.size()) return false;
  for (size_t i = 0; i < expected.records.size(); ++i) {
    const AccountQuestCacheRecord& a = expected.records[i]; const AccountQuestCacheRecord& b = projection.records[i];
    if (a.quest != b.quest || a.state != b.state || a.trigger != b.trigger || a.revision != b.revision) return false;
  }
  return true;
}


bool NativeLoadPublication::AllowOrdinaryLoad(CUser* user, uint8_t section, uint32_t character) {
  std::map<CUser*, State>::iterator it = states_.find(user);
  if (it == states_.end() || !Matched(user, it->second) || it->second.phase != kNormalLoading ||
      !owner_.CanPublishCharacterLoad(user) || character != it->second.identity.character_no ||
      section < gm_web_job_legacy::kCharacterBaseline || section > gm_web_job_legacy::kEtcBaseline) return false;
  const uint32_t bit = 1u << section;
  if (it->second.started_sections & bit) return false;
  if (section == gm_web_job_legacy::kEtcBaseline &&
      (it->second.completed_sections & NormalPrerequisites()) != NormalPrerequisites()) return false;
  it->second.started_sections |= bit;
  return true;
}


bool NativeLoadPublication::DeferOrdinaryEtc(CUser* user, const SIG_LOAD_ETC& payload) {
  std::map<CUser*, State>::iterator it = states_.find(user);
  if (it == states_.end() || !Matched(user, it->second) || it->second.phase != kNormalLoading ||
      !owner_.CanPublishCharacterLoad(user)) return true;
  State& state = it->second;
  if (payload.account_id != state.identity.member_id || payload.charac_no != state.identity.character_no ||
      payload.tag_charac_no != state.selection.tag_character_no) return true;
  if (state.started_sections & (1u << gm_web_job_legacy::kEtcBaseline)) return true;
  if (!state.fresh_etc.empty()) {
    if (state.fresh_etc.size() != sizeof(payload) ||
        std::memcmp(&state.fresh_etc[0], &payload, sizeof(payload))) { state.phase = kBlocked; return true; }
    if (!state.fresh_etc_queued) return true;
    // Only a full-session-bound requeued fresh image may consume this copy.
    state.fresh_etc.clear(); state.fresh_etc_queued = false;
    return false;
  }
  if ((state.completed_sections & NormalPrerequisites()) == NormalPrerequisites()) return false;
  if (payload.result) return true;
  const uint8_t* begin = reinterpret_cast<const uint8_t*>(&payload);
  state.fresh_etc.assign(begin, begin + sizeof(payload));
  state.retry_after = 0;
  return true;
}


bool NativeLoadPublication::CompleteOrdinaryLoad(CUser* user, uint8_t section) {
  std::map<CUser*, State>::iterator it = states_.find(user);
  if (it == states_.end() || !Matched(user, it->second) || it->second.phase != kNormalLoading ||
      section < 1u || section > 4u || !(it->second.started_sections & (1u << section))) return false;
  it->second.completed_sections |= 1u << section;
  if (section == gm_web_job_legacy::kEtcBaseline) {
    it->second.phase = kPublished;
    if (!NormalReady(user, it->second.identity) || !RegisterNativeLegacySaveOwner(user, it->second.identity)) {
      it->second.phase = kBlocked;
      return false;
    }
  }
  return true;
}


bool NativeLoadPublication::NormalReady(CUser* user, const Identity& current) const {
  std::map<CUser*, State>::const_iterator it = states_.find(user);
  const uint32_t all = NormalPrerequisites() | (1u << gm_web_job_legacy::kEtcBaseline);
  return owner_.IsOwnerThread() && it != states_.end() && it->second.phase == kPublished &&
      (it->second.completed_sections & all) == all && Matched(user, it->second) &&
      SameSession(current, it->second.identity);
}


bool NativeLoadPublication::ConsumePureSelection(CUser* user) {
  std::map<CUser*, State>::iterator it = states_.find(user);
  if (it == states_.end() || !Matched(user, it->second) || it->second.phase != kNormalLoading ||
      !it->second.pure_selection) return false;
  it->second.pure_selection = false;
  return true;
}


void NativeLoadPublication::Tick() {
  if (!owner_.IsOwnerThread()) return;
  for (std::map<CUser*, State>::iterator it = states_.begin(); it != states_.end(); ++it) {
    State& state = it->second;
    if (!Matched(it->first, state)) continue;
    if (state.phase == kResumeReady && owner_.CanPublishCharacterLoad(it->first)) {
      state.phase = kNormalLoading;
      DisPatcher_SelectCharac dispatcher;
      if (dispatcher.ContinueAfterExpertJobRecovery(it->first, state.selection) != 0) state.phase = kBlocked;
    }
    if (state.phase == kNormalLoading && !state.fresh_etc.empty() && !state.fresh_etc_queued &&
        (state.completed_sections & NormalPrerequisites()) == NormalPrerequisites() &&
        state.retry_after <= Now()) {
      state.retry_after = Now() + 1000u;
      if (QueueFreshEtc(state.identity, state.fresh_etc)) state.fresh_etc_queued = true;
    }
  }
}


void NativeLoadPublication::Detached(const Identity& current) {
  if (!owner_.IsOwnerThread()) return;
  for (std::map<CUser*, State>::iterator it = states_.begin(); it != states_.end(); ++it)
    if (SameSession(current, it->second.identity)) {
      it->second.phase = kDetached; it->second.raw.Clear(); it->second.materialized = false;
      it->second.fresh_etc.clear(); it->second.fresh_etc_queued = false;
      it->second.owner_pair_pending = false; it->second.owner_pair_ready = false; it->second.owner_pair_bytes.clear();
    }
}


bool ConfigureNativeLoadPublication(NativeLoadPublication& value) {
  if (publication) return false;
  publication = &value;
  return true;
}


bool NativeLoadPublicationInstalled() {
  Owner* owner = Instance();
  return publication && owner && owner->Enabled() && &publication->owner_ == owner;
}


bool NativeLoadPublicationNormalReady(CUser* user, const Identity& current) {
  return publication && publication->NormalReady(user, current);
}


bool NativeLoadPublicationPendingRecipient(CUser* user, uint32_t& recipient) {
  recipient = 0;
  return publication && publication->PendingRecipient(user, recipient);
}


bool BeginNativeLoadSelection(CUser* user, const MSG_CHARAC_SELECT& selection) {
  Owner* owner = Instance();
  return !owner || !owner->Enabled() || (publication && publication->BeginSelection(user, selection));
}


bool AllowNativeOrdinaryLoad(CUser* user, uint8_t section, uint32_t character) {
  Owner* owner = Instance();
  return !owner || !owner->Enabled() || (publication && publication->AllowOrdinaryLoad(user, section, character));
}


bool DeferNativeOrdinaryEtc(CUser* user, const SIG_LOAD_ETC& payload) {
  Owner* owner = Instance();
  return owner && owner->Enabled() && (!publication || publication->DeferOrdinaryEtc(user, payload));
}


bool CompleteNativeOrdinaryLoad(CUser* user, uint8_t section) {
  Owner* owner = Instance();
  return !owner || !owner->Enabled() || (publication && publication->CompleteOrdinaryLoad(user, section));
}


bool ConsumeNativePureSelection(CUser* user) {
  return publication && publication->ConsumePureSelection(user);
}


void TickNativeLoadPublication() {
  if (publication) publication->Tick();
}


int InterPrivateRawLoad::dispatch_sig(CUser* user, char* payload, int size) {
  if (!publication || !user || !payload || size != static_cast<int>(sizeof(gm_web_job_raw::Message))) return 0;
  gm_web_job_raw::Message reply;
  std::memcpy(&reply, payload, sizeof(reply));
  (void)publication->OnPrivateRawReply(user, reply);
  return 0;
}


}  // namespace gm_web_job
