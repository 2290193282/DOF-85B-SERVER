#include "old_game/progression/quest/gm_reward_owner/completion_projector.h"
#include "old_game/progression/quest/gm_reward_owner/native_projector.h"
#include "old_game/progression/quest/gm_reward_owner/achievement_projector.h"
#include "old_game/progression/quest/gm_reward_owner/account_quest_projector.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/system_time.h"
#include "common/types/compressed_blob.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/quest/quest_runtime.h"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <limits>
#include <map>
#include <set>

namespace gm_reward_owner {
namespace {

const uint32_t kCompletionMagic = 0x33504347u; // GCP3
const uint8_t kPolicyHash[32] = {0x48, 0x48, 0x91, 0x95, 0xd9, 0x31, 0x07, 0xca, 0xd6, 0x1d, 0x1b,
                                 0x11, 0x0d, 0xd4, 0xd2, 0xf1, 0x53, 0x3e, 0x51, 0xc6, 0xf2, 0x22,
                                 0x71, 0x80, 0x0e, 0xa1, 0xcf, 0xc4, 0x8c, 0x9e, 0x59, 0xfe};


bool Nonzero(const Digest& hash) {
  for (unsigned i = 0u; i < 32u; ++i)
    if (hash.bytes[i])
      return true;
  return false;
}


void Number(Bytes& out, uint64_t value, unsigned n) {
  for (unsigned i = 0u; i < n; ++i)
    out.push_back(static_cast<uint8_t>(value >> (8u * i)));
}


class Reader {
public:


  explicit Reader(const Bytes& bytes) : bytes_(bytes), offset_(0u), good_(true) {
  }


  uint64_t Number(unsigned n) {
    if (!good_ || n > 8u || n > bytes_.size() - offset_) {
      good_ = false;
      return 0u;
    }
    uint64_t value = 0u;
    for (unsigned i = 0u; i < n; ++i)
      value |= static_cast<uint64_t>(bytes_[offset_++]) << (8u * i);
    return value;
  }


  bool Date(Bytes& out) {
    if (!good_ || 19u > bytes_.size() - offset_) {
      good_ = false;
      return false;
    }
    out.assign(bytes_.begin() + offset_, bytes_.begin() + offset_ + 19u);
    offset_ += 19u;
    return true;
  }


  bool Done() const {
    return good_ && offset_ == bytes_.size();
  }


private:
  const Bytes& bytes_;
  size_t offset_;
  bool good_;
};


bool Date(const Bytes& date) {
  if (date.size() != 19u)
    return false;
  for (unsigned i = 0u; i < 19u; ++i) {
    const uint8_t delimiter = i == 4u || i == 7u     ? '-'
                              : i == 10u             ? ' '
                              : i == 13u || i == 16u ? ':'
                                                     : 0u;
    if (delimiter ? date[i] != delimiter : date[i] < '0' || date[i] > '9')
      return false;
  }
  const unsigned year =
      (date[0] - '0') * 1000u + (date[1] - '0') * 100u + (date[2] - '0') * 10u + date[3] - '0';
  const unsigned month = (date[5] - '0') * 10u + date[6] - '0',
                 day = (date[8] - '0') * 10u + date[9] - '0';
  const unsigned hour = (date[11] - '0') * 10u + date[12] - '0',
                 minute = (date[14] - '0') * 10u + date[15] - '0';
  const unsigned second = (date[17] - '0') * 10u + date[18] - '0';
  const unsigned days[] = {31u, 28u, 31u, 30u, 31u, 30u, 31u, 31u, 30u, 31u, 30u, 31u};
  if (year < 1000u || !month || month > 12u || !day || hour > 23u || minute > 59u || second > 59u)
    return false;
  return day <= days[month - 1u] +
                    (month == 2u && (year % 400u == 0u || (year % 4u == 0u && year % 100u != 0u))
                         ? 1u
                         : 0u);
}


bool ValidRule(const CompletionRule& rule) {
  if (!rule.node_id || rule.node_id >= 30000u || (rule.node_kind != 1u && rule.node_kind != 2u) ||
      (rule.scope != 1u && rule.scope != 2u) || !rule.character_level ||
      rule.character_level > 85u || rule.minimum_level > 85u ||
      rule.character_level < rule.minimum_level || rule.local_hour > 23u ||
      !Date(rule.completion_time) || rule.account_collisions.size() > 32u)
    return false;
  if (rule.local_hour != (rule.completion_time[11] - '0') * 10u + rule.completion_time[12] - '0')
    return false;
  if (rule.node_kind == 2u &&
      (rule.scope != 1u || rule.repeatable || rule.urgent ||
       ((rule.node_id == 6531u || rule.node_id == 6539u) && rule.character_level <= 69u) ||
       (rule.node_id == 6596u && rule.local_hour <= 20u)))
    return false;
  if (rule.scope == 2u && (rule.node_kind != 1u || rule.repeatable || rule.urgent))
    return false;
  if (rule.scope != 2u && !rule.account_collisions.empty())
    return false;
  uint32_t previous = 0u;
  for (size_t i = 0u; i < rule.account_collisions.size(); ++i) {
    const uint32_t node = rule.account_collisions[i];
    if (!node || node >= 30000u || node == rule.node_id || node <= previous)
      return false;
    previous = node;
  }
  return true;
}


uint32_t Read32(const Bytes& raw, size_t offset) {
  return static_cast<uint32_t>(raw[offset]) | (static_cast<uint32_t>(raw[offset + 1u]) << 8u) |
         (static_cast<uint32_t>(raw[offset + 2u]) << 16u) |
         (static_cast<uint32_t>(raw[offset + 3u]) << 24u);
}


Result
Achievement(const CompletionRule& rule, const std::vector<Cell>& expected, DomainIntent& out) {
  if (ValidateAchievementSnapshotRow(kAchievementDomain, expected) != kReady)
    return kInvalid;
  Bytes raw(6144u, 0u);
  unsigned size = raw.size();
  if (expected[0].number && (uncompress_zip(reinterpret_cast<char*>(&raw[0]),
                                            size,
                                            reinterpret_cast<const char*>(&expected[1].binary[0]),
                                            expected[1].binary.size()) != 1 ||
                             size != raw.size()))
    return kInvalid;
  std::map<uint32_t, Bytes> records;
  for (unsigned offset = 0u; offset < raw.size(); offset += 12u) {
    const uint32_t node = Read32(raw, offset);
    if (node)
      records[node] = Bytes(raw.begin() + offset, raw.begin() + offset + 12u);
  }
  if (records.count(rule.node_id)) {
    bool progress = false;
    for (unsigned i = 4u; i < 10u; ++i)
      progress = progress || records[rule.node_id][i] != 0u;
    if (!progress)
      return kHistoricalUnconfirmed;
  } else if (records.size() == 512u)
    return kUnsupported;
  Bytes record = records.count(rule.node_id) ? records[rule.node_id] : Bytes(12u, 0u);
  for (unsigned i = 0u; i < 4u; ++i)
    record[i] = static_cast<uint8_t>(rule.node_id >> (8u * i));
  std::fill(record.begin() + 4u, record.begin() + 10u, 0u);
  records[rule.node_id] = record;
  raw.assign(6144u, 0u);
  unsigned offset = 0u;
  for (std::map<uint32_t, Bytes>::const_iterator i = records.begin(); i != records.end();
       ++i, offset += 12u)
    std::copy(i->second.begin(), i->second.end(), raw.begin() + offset);
  Bytes zip(7384u);
  size = zip.size();
  if (compress_zip(reinterpret_cast<char*>(&zip[0]),
                   size,
                   reinterpret_cast<const char*>(&raw[0]),
                   raw.size()) != 1 ||
      !size || size > zip.size())
    return kInvalid;
  zip.resize(size);
  DomainIntent value;
  value.domain = kAchievementDomain;
  value.expected = expected;
  value.desired.push_back(Cell::Unsigned(1u));
  value.desired.push_back(Cell::Binary(zip));
  value.desired.push_back(Cell::Binary(rule.completion_time));
  out = value;
  return kReady;
}


Result Account(const Identity& identity,
               const CompletionRule& rule,
               const std::vector<Cell>& expected,
               DomainIntent& out) {
  AccountQuestImage before;
  if (!DecodeAccountQuestImage(expected, before) ||
      before.owner_revision >= std::numeric_limits<uint64_t>::max() - 1u)
    return kInvalid;
  for (size_t i = 0u; i < before.states.size(); ++i)
    if (before.states[i].state == 2u) {
      if (before.states[i].quest == rule.node_id)
        return kHistoricalUnconfirmed;
      if (std::binary_search(rule.account_collisions.begin(),
                             rule.account_collisions.end(),
                             before.states[i].quest))
        return kConflict;
    }
  AccountQuestImage after = before;
  size_t slot = 0u;
  while (slot < after.states.size() && after.states[slot].quest != rule.node_id)
    ++slot;
  if (slot == after.states.size() && slot == 512u)
    return kUnsupported;
  if (!after.owner_present) {
    after.owner_present = true;
    after.owner_created = rule.completion_time;
  }
  after.owner_revision = before.owner_revision + 1u;
  after.owner_updated = rule.completion_time;
  AccountQuestStateImage state;
  if (slot < after.states.size())
    state = after.states[slot];
  else
    state.created = rule.completion_time;
  state.quest = rule.node_id;
  state.state = 2u;
  state.trigger = 0u;
  state.revision = after.owner_revision;
  state.last_character = identity.character_no;
  state.updated = rule.completion_time;
  state.cleared_present = true;
  state.cleared = rule.completion_time;
  if (slot < after.states.size())
    after.states[slot] = state;
  else {
    size_t position = 0u;
    while (position < after.states.size() && after.states[position].quest < rule.node_id)
      ++position;
    after.states.insert(after.states.begin() + position, state);
  }
  DomainIntent value;
  value.domain = kAccountQuestDomain;
  value.expected = expected;
  if (!EncodeAccountQuestImage(after, value.desired))
    return kInvalid;
  out = value;
  return kReady;
}


} // namespace


CompletionRule::CompletionRule()
    : node_id(0u), node_kind(0u), scope(0u), repeatable(false), urgent(false), character_level(0u),
      minimum_level(0u), local_hour(0u), completion_time(), account_collisions() {
}


bool CompletionOnlyRuleHash(Digest& out) {
  std::memcpy(out.bytes, kPolicyHash, sizeof(kPolicyHash));
  return true;
}


bool IsCompletionOnlyRuleHash(const Digest& hash) {
  return !std::memcmp(hash.bytes, kPolicyHash, sizeof(kPolicyHash));
}


Result
CaptureCompletionRule(CUser* user, const Identity& identity, uint16_t node, CompletionRule& out) {
  if (!MatchesLiveSession(user, identity.authenticated_uid, identity.character_epoch, identity))
    return kIdentityMismatch;
  Quest* quest = G_CDataManager() && node && node < 30000u ? G_CDataManager()->find_quest(node) : 0;
  if (!quest || quest->minimum_level < 0)
    return kInvalid;
  CompletionRule rule;
  rule.node_id = node;
  rule.node_kind = quest->quest_grade == 7 ? 2u : 1u;
  rule.scope = quest->account_quest ? 2u : 1u;
  rule.repeatable = quest->isRepeatableQuest();
  rule.urgent = quest->quest_grade == 8;
  rule.character_level = user->get_charac_level();
  rule.minimum_level = quest->minimum_level;
  if (rule.scope == 2u)
    for (std::set<int>::const_iterator i = quest->account_collision_quest_indices.begin();
         i != quest->account_collision_quest_indices.end();
         ++i) {
      if (*i <= 0 || *i >= 30000 || *i == node)
        return kInvalid;
      rule.account_collisions.push_back(*i);
    }
  const time_t seconds = GlobalData::s_systemTime_.getCurSec();
  struct tm local = {};
  char date[20] = {};
  if (seconds <= 0 || !localtime_r(&seconds, &local) ||
      std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", &local) != 19u)
    return kInvalid;
  rule.local_hour = local.tm_hour;
  rule.completion_time.assign(date, date + 19u);
  if (!ValidRule(rule))
    return kUnsupported;
  out = rule;
  return kReady;
}


bool EncodeCompletionRule(const CompletionRule& rule, Bytes& out) {
  if (!ValidRule(rule))
    return false;
  Bytes bytes;
  Number(bytes, kCompletionMagic, 4u);
  Number(bytes, 1u, 2u);
  Number(bytes, rule.node_id, 4u);
  Number(bytes, rule.node_kind, 1u);
  Number(bytes, rule.scope, 1u);
  Number(bytes, rule.repeatable, 1u);
  Number(bytes, rule.urgent, 1u);
  Number(bytes, rule.character_level, 4u);
  Number(bytes, rule.minimum_level, 4u);
  Number(bytes, rule.local_hour, 1u);
  bytes.insert(bytes.end(), rule.completion_time.begin(), rule.completion_time.end());
  Number(bytes, rule.account_collisions.size(), 1u);
  for (size_t i = 0u; i < rule.account_collisions.size(); ++i)
    Number(bytes, rule.account_collisions[i], 4u);
  out = bytes;
  return true;
}


bool DecodeCompletionRule(const Bytes& bytes, CompletionRule& out) {
  if (bytes.size() < 43u || bytes.size() > 171u)
    return false;
  Reader reader(bytes);
  CompletionRule rule;
  if (reader.Number(4u) != kCompletionMagic || reader.Number(2u) != 1u)
    return false;
  rule.node_id = reader.Number(4u);
  rule.node_kind = reader.Number(1u);
  rule.scope = reader.Number(1u);
  const uint64_t repeatable = reader.Number(1u), urgent = reader.Number(1u);
  if (repeatable > 1u || urgent > 1u)
    return false;
  rule.repeatable = repeatable == 1u;
  rule.urgent = urgent == 1u;
  rule.character_level = reader.Number(4u);
  rule.minimum_level = reader.Number(4u);
  rule.local_hour = reader.Number(1u);
  if (!reader.Date(rule.completion_time))
    return false;
  const uint64_t count = reader.Number(1u);
  if (count > 32u)
    return false;
  for (size_t i = 0u; i < count; ++i)
    rule.account_collisions.push_back(reader.Number(4u));
  Bytes canonical;
  if (!reader.Done() || !EncodeCompletionRule(rule, canonical) || canonical != bytes)
    return false;
  out = rule;
  return true;
}


std::string CompletionOnlyPeriod(const Digest& job, bool repeatable) {
  if (!repeatable)
    return "";
  const char hex[] = "0123456789abcdef";
  std::string period("gm-request:");
  for (unsigned i = 0u; i < 32u; ++i) {
    period += hex[job.bytes[i] >> 4u];
    period += hex[job.bytes[i] & 15u];
  }
  return period;
}


Result ProjectCompletionOnly(const Identity& identity,
                             const CompletionRule& rule,
                             const std::vector<Cell>& expected,
                             DomainIntent& out) {
  if (!ValidIdentity(identity) || !ValidRule(rule))
    return kInvalid;
  if (rule.node_kind == 2u)
    return Achievement(rule, expected, out);
  if (rule.scope == 2u)
    return Account(identity, rule, expected, out);
  // Reject malformed cell metadata rather than normalizing it away.
  if (expected.size() != 43u)
    return kInvalid;
  for (size_t i = 0u; i < expected.size(); ++i) {
    if (i == 0u || i == 42u) {
      if (expected[i].kind != kBinary || expected[i].number || expected[i].binary.empty() ||
          expected[i].binary.size() > 65535u)
        return kInvalid;
    } else if (expected[i].kind != kUnsigned || expected[i].number > 0xffffffffu ||
               !expected[i].binary.empty())
      return kInvalid;
  }
  return ProjectCharacterQuest(expected, rule.node_id, rule.repeatable, rule.urgent, out);
}


bool ValidateCompletionOnlyIntent(const Intent& intent) {
  if (intent.encoding_version != 3u || !IsCompletionOnlyRuleHash(intent.rule_hash) ||
      !ValidIdentity(intent.accepted_identity) || !Nonzero(intent.job_key) ||
      !Nonzero(intent.plan_hash) || !Nonzero(intent.pvf_hash) ||
      intent.expected_owner_revision == std::numeric_limits<uint64_t>::max() ||
      !intent.normal_tail_audited || !intent.explicit_choices_validated ||
      intent.domains.size() != 1u || !intent.mails.empty() || !intent.effects.empty())
    return false;
  CompletionRule rule;
  if (!DecodeCompletionRule(intent.completion_rule, rule) || rule.node_id != intent.node_id ||
      rule.node_kind != intent.node_kind || rule.scope != intent.scope ||
      intent.period != CompletionOnlyPeriod(intent.job_key, rule.repeatable))
    return false;
  const uint32_t required = rule.scope == 2u ? kAccountQuest : kQuestCompletion;
  Digest entitlement;
  DomainIntent exact;
  return intent.required_effects == required && intent.covered_effects == required &&
         EntitlementKey(intent.accepted_identity,
                        intent.scope,
                        intent.node_kind,
                        intent.node_id,
                        intent.period,
                        entitlement) &&
         entitlement == intent.entitlement_key &&
         ProjectCompletionOnly(intent.accepted_identity, rule, intent.domains[0].expected, exact) ==
             kReady &&
         exact.domain == intent.domains[0].domain && exact.expected == intent.domains[0].expected &&
         exact.desired == intent.domains[0].desired;
}


} // namespace gm_reward_owner
