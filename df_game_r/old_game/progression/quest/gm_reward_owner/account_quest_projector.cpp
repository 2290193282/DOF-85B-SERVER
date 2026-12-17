#include "old_game/progression/quest/gm_reward_owner/account_quest_projector.h"
#include "old_game/progression/quest/gm_reward_owner/completion_projector.h"
#include "old_game/progression/quest/gm_reward_owner/exp_projector.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/system_time.h"
#include "old_data/db/mail/mailbox_payload.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/mail/gm_native_mail.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/quest/account_quest_owner.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/progression/quest/quest_reward_selection_policy.h"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <limits>
#include <map>
#include <set>

namespace gm_reward_owner {
namespace {

const uint32_t kImageMagic = 0x31495141u; // AQI1
const uint32_t kRuleMagic = 0x31525141u; // AQR1
const uint32_t kManifestMagic = 0x314d5141u; // AQM1

void Number(Bytes& out, uint64_t value, unsigned n) {
    for (unsigned i = 0u; i < n; ++i) out.push_back(static_cast<uint8_t>(value >> (8u * i)));
}


void Raw(Bytes& out, const void* raw, size_t n) {
    const uint8_t* p = static_cast<const uint8_t*>(raw); out.insert(out.end(), p, p + n);
}


class Reader {
public:
    explicit Reader(const Bytes& b) : bytes_(b), offset_(0u), valid_(true) {}
    uint64_t Read(unsigned n) {
        if (!valid_ || n > 8u || n > bytes_.size() - offset_) { valid_ = false; return 0u; }
        uint64_t value = 0u;
        for (unsigned i = 0u; i < n; ++i) value |= static_cast<uint64_t>(bytes_[offset_++]) << (8u * i);
        return value;
    }
    bool ReadRaw(void* out, size_t n) {
        if (!valid_ || n > bytes_.size() - offset_) { valid_ = false; return false; }
        if (n) std::memcpy(out, &bytes_[offset_], n); offset_ += n; return true;
    }
    bool DateBytes(Bytes& out) {
        out.resize(19u); return ReadRaw(&out[0], out.size());
    }
    bool Done() const { return valid_ && offset_ == bytes_.size(); }
private:
    const Bytes& bytes_; size_t offset_; bool valid_;
};


bool Nonzero(const uint8_t* p, size_t n) {
    for (size_t i = 0u; i < n; ++i) if (p[i]) return true;
    return false;
}


bool Date(const Bytes& date, bool allow_zero) {
    if (date.size() != 19u) return false;
    for (unsigned i = 0u; i < 19u; ++i) {
        const uint8_t delimiter = i == 4u || i == 7u ? '-' : i == 10u ? ' ' : i == 13u || i == 16u ? ':' : 0u;
        if (delimiter ? date[i] != delimiter : date[i] < '0' || date[i] > '9') return false;
    }
    const unsigned year = (date[0] - '0') * 1000u + (date[1] - '0') * 100u + (date[2] - '0') * 10u + date[3] - '0';
    const unsigned month = (date[5] - '0') * 10u + date[6] - '0', day = (date[8] - '0') * 10u + date[9] - '0';
    const unsigned hour = (date[11] - '0') * 10u + date[12] - '0', minute = (date[14] - '0') * 10u + date[15] - '0';
    const unsigned second = (date[17] - '0') * 10u + date[18] - '0';
    if (!year && !month && !day && !hour && !minute && !second) return allow_zero;
    const unsigned days[12] = {31u, 28u, 31u, 30u, 31u, 30u, 31u, 31u, 30u, 31u, 30u, 31u};
    if (year < 1000u || !month || month > 12u || !day || hour > 23u || minute > 59u || second > 59u) return false;
    return day <= days[month - 1u] + (month == 2u && (year % 400u == 0u || (year % 4u == 0u && year % 100u != 0u)) ? 1u : 0u);
}


bool Cleared(const AccountQuestImage& image, uint32_t quest) {
    for (size_t i = 0u; i < image.states.size(); ++i) if (image.states[i].quest == quest) return image.states[i].state == 2u;
    return false;
}


bool ValidRule(const AccountQuestRule& rule) {
    if (!rule.quest || rule.quest >= 30000u || !rule.multiplier || rule.multiplier > 0x7fffffffu || !Date(rule.completion_time, false) ||
        rule.collisions.size() > 32u || rule.rewards.items.size() > 512u || rule.rewards.basic.experience < 0 || rule.rewards.basic.gold < 0 ||
        rule.rewards.basic.quest_points < 0 || rule.rewards.basic.quest_pieces < 0 || rule.rewards.basic.premium_bonus_experience < 0 ||
        rule.rewards.basic.seria_bonus_experience < 0 || rule.rewards.raw_selection < -1) return false;
    uint32_t previous = 0u;
    for (size_t i = 0u; i < rule.collisions.size(); ++i) {
        const uint32_t value = rule.collisions[i];
        if (!value || value >= 30000u || value == rule.quest || value <= previous) return false; previous = value;
    }
    for (size_t i = 0u; i < rule.rewards.items.size(); ++i)
        if (!rule.rewards.items[i].item_id || rule.rewards.items[i].item_id > 0x7fffffffu || !rule.rewards.items[i].count || rule.rewards.items[i].count > 0x7fffffffu) return false;
    if (rule.equipment_items.size() > 512u) return false;
    previous = 0u;
    for (size_t i = 0u; i < rule.equipment_items.size(); ++i) {
        if (!rule.equipment_items[i] || rule.equipment_items[i] <= previous) return false;
        bool found = false;
        for (size_t n = 0u; n < rule.rewards.items.size(); ++n) if (rule.rewards.items[n].item_id == rule.equipment_items[i]) found = true;
        if (!found) return false; previous = rule.equipment_items[i];
    }
    return true;
}


bool EncodeRule(const AccountQuestRule& rule, Bytes& bytes) {
    if (!ValidRule(rule)) return false;
    bytes.clear(); Number(bytes, kRuleMagic, 4u); Number(bytes, 1u, 2u); Number(bytes, rule.quest, 4u); Number(bytes, rule.multiplier, 4u);
    Raw(bytes, &rule.completion_time[0], 19u); Number(bytes, rule.collisions.size(), 1u);
    for (size_t i = 0u; i < rule.collisions.size(); ++i) Number(bytes, rule.collisions[i], 4u);
    const int32_t values[] = {rule.rewards.basic.experience, rule.rewards.basic.gold, rule.rewards.basic.quest_points,
        rule.rewards.basic.quest_pieces, rule.rewards.basic.premium_bonus_experience, rule.rewards.basic.seria_bonus_experience};
    for (unsigned i = 0u; i < 6u; ++i) Number(bytes, values[i], 4u);
    Number(bytes, rule.rewards.gold, 8u); Number(bytes, static_cast<uint32_t>(rule.rewards.raw_selection), 4u);
    Number(bytes, rule.rewards.items.size(), 2u);
    for (size_t i = 0u; i < rule.rewards.items.size(); ++i) { Number(bytes, rule.rewards.items[i].item_id, 4u); Number(bytes, rule.rewards.items[i].count, 8u); }
    Number(bytes, rule.equipment_items.size(), 2u);
    for (size_t i = 0u; i < rule.equipment_items.size(); ++i) Number(bytes, rule.equipment_items[i], 4u);
    return bytes.size() <= 8192u;
}


bool ManifestKey(const Identity& id, uint32_t quest, Digest& key) {
    Digest entitlement;
    if (!EntitlementKey(id, 2u, 1u, quest, "", entitlement)) return false;
    Bytes bytes; const char tag[] = "CN12-GM-ACCOUNT-QUEST-RULE-V1";
    Raw(bytes, tag, sizeof(tag) - 1u); Raw(bytes, entitlement.bytes, 32u); return Hash(bytes, key);
}


bool SameEffect(const EffectIntent& a, const EffectIntent& b) {
    return a.kind == b.kind && a.business_key == b.business_key && a.payload_hash == b.payload_hash && a.payload == b.payload &&
        a.owner_projection_hash == b.owner_projection_hash && a.owner_projection == b.owner_projection;
}


bool Token(const Intent& intent, MailIntent& mail) {
    if (!Hash(mail.request, mail.payload_hash)) return false;
    Bytes bytes; Raw(bytes, "GM-QUEST-MAIL-V1", 16u); Raw(bytes, intent.entitlement_key.bytes, 32u);
    Number(bytes, mail.business_ordinal, 4u); Raw(bytes, mail.payload_hash.bytes, 32u); Digest hash;
    if (!Hash(bytes, hash)) return false; std::memcpy(mail.delivery_token, hash.bytes, 16u); return Nonzero(mail.delivery_token, 16u);
}


bool AddItem(const RewardItemInfo& item, uint32_t multiplier, OrdinaryQuote& quote) {
    if (item.item_id < 0 || item.item_count < 0) return false;
    if (!item.item_id) {
        const uint64_t value = static_cast<uint64_t>(quote.basic.gold) * multiplier;
        if (value > std::numeric_limits<uint64_t>::max() - quote.gold) return false; quote.gold += value;
    } else {
        const uint64_t count = static_cast<uint64_t>(item.item_count) * multiplier;
        if (!count || count > 0x7fffffffu) return false;
        const ItemEntitlement reward = {static_cast<uint32_t>(item.item_id), count}; quote.items.push_back(reward);
    }
    return true;
}

}  // namespace

AccountQuestStateImage::AccountQuestStateImage() : quest(0u), state(0u), trigger(0u), revision(0u), last_character(0u),
    created(), updated(), cleared_present(false), cleared() {}


AccountQuestImage::AccountQuestImage() : owner_present(false), owner_revision(0u), owner_created(), owner_updated(), states() {}


AccountQuestRule::AccountQuestRule() : quest(0u), multiplier(0u), completion_time(), collisions(), rewards(), equipment_items() {}


AccountQuestCacheAuthority::~AccountQuestCacheAuthority() {}


bool SameAccountOwner(const Identity& a, const Identity& b) {
    return ValidIdentity(a) && ValidIdentity(b) && a.authenticated_uid == b.authenticated_uid && a.member_id == b.member_id && a.server_group == b.server_group;
}


bool ValidAccountQuestImage(const AccountQuestImage& image) {
    if (!image.owner_present) return !image.owner_revision && image.owner_created.empty() && image.owner_updated.empty() && image.states.empty();
    if (!Date(image.owner_created, true) || !Date(image.owner_updated, true) || image.states.size() > 512u || (!image.owner_revision && !image.states.empty())) return false;
    uint32_t previous = 0u;
    for (size_t i = 0u; i < image.states.size(); ++i) {
        const AccountQuestStateImage& state = image.states[i];
        if (!state.quest || state.quest >= 30000u || state.quest <= previous || (state.state != 1u && state.state != 2u) ||
            !state.revision || state.revision > image.owner_revision || !state.last_character || !Date(state.created, true) || !Date(state.updated, true) ||
            (state.state == 2u && state.trigger) || (state.cleared_present ? !Date(state.cleared, true) : !state.cleared.empty())) return false;
        previous = state.quest;
    }
    return true;
}


bool EncodeAccountQuestImage(const AccountQuestImage& image, std::vector<Cell>& out) {
    if (!ValidAccountQuestImage(image)) return false;
    std::vector<Cell> cells; cells.push_back(Cell::Unsigned(image.owner_present ? 1u : 0u));
    cells.push_back(image.owner_present ? Cell::Unsigned(image.owner_revision) : Cell::Null());
    cells.push_back(image.owner_present ? Cell::Binary(image.owner_created) : Cell::Null());
    cells.push_back(image.owner_present ? Cell::Binary(image.owner_updated) : Cell::Null());
    Bytes states; Number(states, kImageMagic, 4u); Number(states, 1u, 2u); Number(states, image.states.size(), 2u);
    for (size_t i = 0u; i < image.states.size(); ++i) {
        const AccountQuestStateImage& state = image.states[i];
        Number(states, state.quest, 4u); Number(states, state.state, 1u); Number(states, state.trigger, 4u); Number(states, state.revision, 8u);
        Number(states, state.last_character, 4u); Raw(states, &state.created[0], 19u); Raw(states, &state.updated[0], 19u);
        Number(states, state.cleared_present, 1u);
        if (state.cleared_present) Raw(states, &state.cleared[0], 19u); else { const uint8_t zeros[19] = {}; Raw(states, zeros, sizeof(zeros)); }
    }
    cells.push_back(Cell::Binary(states)); out = cells; return true;
}


bool DecodeAccountQuestImage(const std::vector<Cell>& cells, AccountQuestImage& out) {
    if (cells.size() != 5u || cells[0].kind != kUnsigned || cells[0].number > 1u || !cells[0].binary.empty() ||
        cells[4].kind != kBinary || cells[4].number || cells[4].binary.size() > 40456u) return false;
    AccountQuestImage image; image.owner_present = cells[0].number == 1u;
    if (image.owner_present) {
        if (cells[1].kind != kUnsigned || !cells[1].binary.empty() || cells[2].kind != kBinary || cells[2].number || cells[3].kind != kBinary || cells[3].number) return false;
        image.owner_revision = cells[1].number; image.owner_created = cells[2].binary; image.owner_updated = cells[3].binary;
    } else for (unsigned i = 1u; i <= 3u; ++i) if (cells[i].kind != kNull || cells[i].number || !cells[i].binary.empty()) return false;
    Reader reader(cells[4].binary);
    if (reader.Read(4u) != kImageMagic || reader.Read(2u) != 1u) return false;
    const uint32_t count = reader.Read(2u); if (count > 512u) return false;
    for (uint32_t i = 0u; i < count; ++i) {
        AccountQuestStateImage state; state.quest = reader.Read(4u); state.state = reader.Read(1u); state.trigger = reader.Read(4u);
        state.revision = reader.Read(8u); state.last_character = reader.Read(4u);
        if (!reader.DateBytes(state.created) || !reader.DateBytes(state.updated)) return false;
        const uint64_t present = reader.Read(1u); Bytes cleared;
        if (present > 1u || !reader.DateBytes(cleared)) return false;
        state.cleared_present = present == 1u;
        if (state.cleared_present) state.cleared = cleared; else if (Nonzero(&cleared[0], cleared.size())) return false;
        image.states.push_back(state);
    }
    std::vector<Cell> canonical;
    if (!reader.Done() || !ValidAccountQuestImage(image) || !EncodeAccountQuestImage(image, canonical) || canonical != cells) return false;
    out = image; return true;
}


Result ProjectAccountQuest(const Identity& recipient, const AccountQuestImage& expected, const AccountQuestRule& rule,
                          DomainIntent& domain, EffectIntent& manifest) {
    if (!ValidIdentity(recipient) || !ValidAccountQuestImage(expected) || !ValidRule(rule) || expected.owner_revision >= UINT64_MAX - 1u) return kInvalid;
    if (Cleared(expected, rule.quest)) return kHistoricalUnconfirmed;
    for (size_t i = 0u; i < rule.collisions.size(); ++i) if (Cleared(expected, rule.collisions[i])) return kConflict;
    AccountQuestImage desired = expected; size_t slot = 0u;
    while (slot < desired.states.size() && desired.states[slot].quest != rule.quest) ++slot;
    if (slot == desired.states.size() && slot >= 512u) return kUnsupported;
    if (!desired.owner_present) { desired.owner_present = true; desired.owner_created = rule.completion_time; }
    desired.owner_revision = expected.owner_revision + 1u; desired.owner_updated = rule.completion_time;
    AccountQuestStateImage state;
    if (slot < desired.states.size()) state = desired.states[slot]; else state.created = rule.completion_time;
    state.quest = rule.quest; state.state = 2u; state.trigger = 0u; state.revision = desired.owner_revision;
    state.last_character = recipient.character_no; state.updated = rule.completion_time; state.cleared_present = true; state.cleared = rule.completion_time;
    if (slot < desired.states.size()) desired.states[slot] = state;
    else {
        size_t insert = 0u; while (insert < desired.states.size() && desired.states[insert].quest < rule.quest) ++insert;
        desired.states.insert(desired.states.begin() + insert, state);
    }
    DomainIntent value; value.domain = kAccountQuestDomain;
    if (!EncodeAccountQuestImage(expected, value.expected) || !EncodeAccountQuestImage(desired, value.desired)) return kInvalid;
    EffectIntent effect; effect.kind = kAccountQuestManifest;
    if (!ManifestKey(recipient, rule.quest, effect.business_key) || !EncodeRule(rule, effect.owner_projection) || !Hash(effect.owner_projection, effect.owner_projection_hash)) return kInvalid;
    Number(effect.payload, kManifestMagic, 4u); Number(effect.payload, 1u, 2u); Number(effect.payload, rule.quest, 4u);
    Number(effect.payload, recipient.authenticated_uid, 8u); Number(effect.payload, recipient.member_id, 4u);
    Number(effect.payload, recipient.server_group, 4u); Number(effect.payload, recipient.character_no, 4u); Raw(effect.payload, effect.owner_projection_hash.bytes, 32u);
    if (!Hash(effect.payload, effect.payload_hash)) return kInvalid;
    domain = value; manifest = effect; return kReady;
}


bool DecodeAccountQuestManifest(const EffectIntent& effect, AccountQuestRule& out) {
    Digest hash;
    if (effect.kind != kAccountQuestManifest || effect.payload.size() != 62u || !Hash(effect.payload, hash) || hash != effect.payload_hash ||
        !Hash(effect.owner_projection, hash) || hash != effect.owner_projection_hash) return false;
    Reader summary(effect.payload);
    if (summary.Read(4u) != kManifestMagic || summary.Read(2u) != 1u) return false;
    const uint32_t node = summary.Read(4u); summary.Read(8u); summary.Read(4u); summary.Read(4u); summary.Read(4u); Digest bound;
    if (!summary.ReadRaw(bound.bytes, 32u) || !summary.Done() || bound != hash) return false;
    Reader reader(effect.owner_projection); AccountQuestRule rule;
    if (reader.Read(4u) != kRuleMagic || reader.Read(2u) != 1u) return false;
    rule.quest = reader.Read(4u); rule.multiplier = reader.Read(4u);
    if (!reader.DateBytes(rule.completion_time)) return false;
    const uint32_t count = reader.Read(1u); if (count > 32u) return false;
    for (uint32_t i = 0u; i < count; ++i) rule.collisions.push_back(reader.Read(4u));
    int32_t* fields[] = {&rule.rewards.basic.experience, &rule.rewards.basic.gold, &rule.rewards.basic.quest_points, &rule.rewards.basic.quest_pieces,
        &rule.rewards.basic.premium_bonus_experience, &rule.rewards.basic.seria_bonus_experience};
    for (unsigned i = 0u; i < 6u; ++i) *fields[i] = static_cast<int32_t>(reader.Read(4u));
    rule.rewards.gold = reader.Read(8u); rule.rewards.raw_selection = static_cast<int32_t>(reader.Read(4u));
    const uint32_t items = reader.Read(2u); if (items > 512u) return false;
    for (uint32_t i = 0u; i < items; ++i) { ItemEntitlement item; item.item_id = reader.Read(4u); item.count = reader.Read(8u); rule.rewards.items.push_back(item); }
    const uint32_t equipment = reader.Read(2u); if (equipment > 512u) return false;
    for (uint32_t i = 0u; i < equipment; ++i) rule.equipment_items.push_back(reader.Read(4u));
    Bytes canonical;
    if (!reader.Done() || rule.quest != node || !EncodeRule(rule, canonical) || canonical != effect.owner_projection) return false;
    out = rule; return true;
}


Result ValidateAccountQuestDomain(const DomainIntent& domain) {
    AccountQuestImage expected, desired;
    if (domain.domain != kAccountQuestDomain || !DecodeAccountQuestImage(domain.expected, expected) || !DecodeAccountQuestImage(domain.desired, desired) ||
        expected.owner_revision >= UINT64_MAX - 1u || !desired.owner_present || desired.owner_revision != expected.owner_revision + 1u) return kInvalid;
    return kReady;
}


Result AttachAccountQuest(Intent& intent, const AccountQuestRule& rule, const DomainIntent& domain, const EffectIntent& manifest) {
    if (intent.scope != 2u || intent.node_kind != 1u || intent.node_id != rule.quest || !intent.period.empty() || !Nonzero(intent.rule_hash.bytes, 32u)) return kInvalid;
    AccountQuestImage before; DomainIntent expected; EffectIntent effect;
    if (!DecodeAccountQuestImage(domain.expected, before) || ProjectAccountQuest(intent.accepted_identity, before, rule, expected, effect) != kReady ||
        expected.expected != domain.expected || expected.desired != domain.desired || !SameEffect(effect, manifest)) return kInvalid;
    for (size_t i = 0u; i < intent.domains.size(); ++i) if (intent.domains[i].domain == kCharacterQuest || intent.domains[i].domain == kAccountQuestDomain) return kInvalid;
    Intent value = intent; value.encoding_version = 2u; value.domains.insert(value.domains.begin(), domain); value.effects.insert(value.effects.begin(), manifest);
    value.required_effects |= kAccountQuest | kOtherNormalTail; value.covered_effects = value.required_effects;
    value.normal_tail_audited = true; value.explicit_choices_validated = true; intent = value; return kReady;
}


bool ValidateAccountQuestIntent(const Intent& intent) {
    if (intent.encoding_version == 3u)
        return intent.node_kind == 1u && intent.scope == 2u && ValidateCompletionOnlyIntent(intent);
    if (!ValidIdentity(intent.accepted_identity) || intent.scope != 2u || intent.node_kind != 1u || intent.encoding_version != 2u || !intent.period.empty() ||
        !intent.normal_tail_audited || !intent.explicit_choices_validated || !Nonzero(intent.rule_hash.bytes, 32u) || intent.domains.empty() ||
        intent.domains.size() > 7u || intent.effects.empty() || intent.effects[0].kind != kAccountQuestManifest || intent.domains[0].domain != kAccountQuestDomain) return false;
    Digest entitlement;
    if (!EntitlementKey(intent.accepted_identity, 2u, 1u, intent.node_id, "", entitlement) || entitlement != intent.entitlement_key) return false;
    AccountQuestRule rule; AccountQuestImage before; DomainIntent domain; EffectIntent effect;
    if (!DecodeAccountQuestManifest(intent.effects[0], rule) || rule.quest != intent.node_id || !DecodeAccountQuestImage(intent.domains[0].expected, before) ||
        ProjectAccountQuest(intent.accepted_identity, before, rule, domain, effect) != kReady || domain.desired != intent.domains[0].desired || !SameEffect(effect, intent.effects[0])) return false;
    std::set<uint16_t> domains; uint32_t observed = kAccountQuest | kOtherNormalTail;
    std::map<uint32_t, uint64_t> expected_items, actual_items; uint64_t actual_gold = 0u;
    for (size_t i = 0u; i < rule.rewards.items.size(); ++i) {
        if (expected_items[rule.rewards.items[i].item_id] > UINT64_MAX - rule.rewards.items[i].count) return false;
        expected_items[rule.rewards.items[i].item_id] += rule.rewards.items[i].count;
    }
    for (size_t i = 0u; i < intent.domains.size(); ++i) {
        const DomainIntent& row = intent.domains[i]; if (!domains.insert(row.domain).second) return false;
        if (row.domain == kAccountQuestDomain) { if (ValidateAccountQuestDomain(row) != kReady) return false; }
        else if (row.domain == kWallet) {
            if (row.expected.size() != 1u || row.desired.size() != 1u || row.expected[0].kind != kUnsigned || row.desired[0].kind != kUnsigned ||
                row.expected[0].number > 0x7fffffffu || row.desired[0].number > 0x7fffffffu || row.desired[0].number < row.expected[0].number) return false;
            if (!row.expected[0].binary.empty() || !row.desired[0].binary.empty()) return false;
            actual_gold += row.desired[0].number - row.expected[0].number; observed |= kWalletGold;
        } else if (row.domain == kQuestShop) {
            if (row.expected.size() != 2u || row.desired.size() != 2u) return false;
            for (unsigned n = 0u; n < 2u; ++n) if (row.expected[n].kind != kUnsigned || row.desired[n].kind != kUnsigned ||
                !row.expected[n].binary.empty() || !row.desired[n].binary.empty() ||
                row.expected[n].number > (n ? 65535u : 0xffffffffu) || row.desired[n].number > (n ? 65535u : 0xffffffffu) ||
                row.desired[n].number < row.expected[n].number || row.desired[n].number - row.expected[n].number !=
                static_cast<uint32_t>(n ? rule.rewards.basic.quest_pieces : rule.rewards.basic.quest_points)) return false;
            observed |= kQuestPointsAndPieces;
        } else if (row.domain >= kCharacterInfo && row.domain <= kFairPvpSkill) {
            if (ValidateExpDomain(row) != kReady) return false; observed |= kExperienceAndLevel;
        } else return false; // NEVER character clearbit/title/creature special masquerading as account type0
    }
    if ((rule.rewards.basic.quest_points || rule.rewards.basic.quest_pieces) && !domains.count(kQuestShop)) return false;
    Intent experience = intent; experience.effects.erase(experience.effects.begin());
    if (rule.rewards.basic.experience) {
        if (!(observed & kExperienceAndLevel) || !ValidateExperienceIntent(experience)) return false;
        bool aggregate = false;
        for (size_t i = 0u; i < experience.effects.size(); ++i) {
            ExpEffectPayload payload;
            if (!DecodeExpEffect(experience.effects[i], payload) || !ValidExpEffectOwner(experience, experience.effects[i])) return false;
            if (payload.kind != kLevelFirstReach81To85) { if (payload.effective_experience != static_cast<uint32_t>(rule.rewards.basic.experience)) return false; aggregate = true; }
        }
        if (!aggregate) return false;
    } else if (observed & kExperienceAndLevel || !experience.effects.empty()) return false;
    std::set<uint32_t> ordinals;
    for (size_t i = 0u; i < intent.mails.size(); ++i) {
        const MailIntent& mail = intent.mails[i]; MailIntent exact = mail;
        if (!ordinals.insert(mail.business_ordinal).second || mail.request.size() != sizeof(SIG_MAILBOX_SEND_NEW_MAIL::Request) ||
            !Token(intent, exact) || exact.payload_hash != mail.payload_hash || std::memcmp(exact.delivery_token, mail.delivery_token, 16u)) return false;
        SIG_MAILBOX_SEND_NEW_MAIL::Request request; std::memcpy(&request, &mail.request[0], sizeof(request));
        if (!gm_native_mail::Canonical(request)) return false;
        if (request.receiver_charac_no <= 0 || static_cast<uint32_t>(request.receiver_charac_no) != intent.accepted_identity.character_no ||
            request.server_group != intent.accepted_identity.server_group || request.gold < 0 || request.avatar_flag || request.creature_flag || request.db_work) return false;
        if (actual_gold > UINT64_MAX - static_cast<uint32_t>(request.gold)) return false; actual_gold += request.gold;
        if (request.item_id) {
            // Equipment add_info is native quality, NOT a quantity. One exact
            // equipment mail is one item; stackable add_info is its count.
            const bool equipment = std::binary_search(rule.equipment_items.begin(), rule.equipment_items.end(), request.item_id);
            const uint64_t count = equipment ? 1u : request.add_info;
            if (!count || actual_items[request.item_id] > UINT64_MAX - count) return false; actual_items[request.item_id] += count;
        }
    }
    if (!intent.mails.empty()) observed |= kMailedItemsAndGold;
    return actual_items == expected_items && actual_gold == rule.rewards.gold && intent.required_effects == observed && intent.covered_effects == observed;
}


bool SealAccountQuest(Intent& intent, Digest& hash) {
    for (size_t i = 0u; i < intent.mails.size(); ++i) if (!Token(intent, intent.mails[i])) return false;
    Bytes bytes; return ValidateAccountQuestIntent(intent) && Encode(intent, bytes) && Hash(bytes, hash);
}


Result QuoteAccountQuest(CUser* user, const Identity& id, const AccountQuestImage& image, const Bytes& character_clear, uint16_t node,
                         uint32_t multiplier, bool explicit_choice, int visible_selection, bool allow_none, AccountQuestRule& out) {
    Quest* quest = user && G_CDataManager() ? G_CDataManager()->find_quest(node) : 0;
    if (!quest || !ValidIdentity(id) || id.member_id != static_cast<uint32_t>(user->get_acc_id()) || id.character_no != static_cast<uint32_t>(user->getCurCharacNo()) ||
        id.server_group != user->GetServerGroup() || id.routing_user != user->GetUID() || id.session_increment != user->GetIncreID() || id.character_unique != user->get_unique_id()) return kIdentityMismatch;
    if (!quest->account_quest || quest->quest_grade == 7 || quest->reward_type != 0) return kUnsupported;
    if (!multiplier || multiplier > 0x7fffffffu || !ValidAccountQuestImage(image) || character_clear.size() != 30000u ||
        quest->account_collision_quest_indices.size() > 32u) return kInvalid;
    AccountQuestRule rule; rule.quest = node; rule.multiplier = multiplier;
    if (!gm_quest_reward::QuoteBasic(user, node, &rule.rewards.basic)) return kInvalid;
    for (std::set<int>::const_iterator it = quest->account_collision_quest_indices.begin(); it != quest->account_collision_quest_indices.end(); ++it) {
        if (*it <= 0 || *it >= 30000 || *it == node) return kInvalid; rule.collisions.push_back(*it);
    }
    const std::vector<RewardItemInfo>* rewards = &quest->reward_items;
    if (!quest->clear_reward_items.empty()) {
        bool any = false, all = true;
        for (size_t i = 0u; i < quest->clear_reward_items.size(); ++i) {
            const int other = quest->clear_reward_items[i]; Quest* other_quest = other > 0 && other < 30000 ? G_CDataManager()->find_quest(other) : 0;
            if (!other_quest) return kInvalid;
            const bool complete = other_quest->account_quest ? Cleared(image, other) : character_clear[other] != 0u;
            any = any || complete; all = all && complete;
        }
        if (quest->value_e8 == 1 ? any : all) rewards = &quest->reward_select_items;
    }
    for (size_t i = 0u; i < rewards->size(); ++i) {
        const RewardItemInfo& item = (*rewards)[i];
        if (quest_reward_selection::MatchesCharacter(item.item_type, item.period, user->get_charac_job(), user->getCurCharFirstGrowType()) && !AddItem(item, multiplier, rule.rewards)) return kInvalid;
    }
    size_t choices = 0u;
    for (size_t i = 0u; i < quest->light_reward_items.size(); ++i) {
        const RewardItemInfo& item = quest->light_reward_items[i];
        if (quest_reward_selection::MatchesCharacter(item.item_type, item.period, user->get_charac_job(), user->getCurCharFirstGrowType())) ++choices;
    }
    if (choices) {
        if (!explicit_choice) return kInvalid;
        if (visible_selection == -1 || visible_selection == 0xffff) { if (!allow_none) return kInvalid; }
        else {
            const int raw = quest->ConvertRewardSelectIndex(user, visible_selection);
            if (raw < 0 || static_cast<size_t>(raw) >= quest->light_reward_items.size()) return kInvalid;
            const RewardItemInfo& item = quest->light_reward_items[raw];
            if (!quest_reward_selection::MatchesCharacter(item.item_type, item.period, user->get_charac_job(), user->getCurCharFirstGrowType()) || !AddItem(item, multiplier, rule.rewards)) return kInvalid;
            rule.rewards.raw_selection = raw;
        }
    } else if (explicit_choice && visible_selection != -1 && visible_selection != 0xffff) return kInvalid;
    std::set<uint32_t> equipment;
    for (size_t i = 0u; i < rule.rewards.items.size(); ++i) {
        CItem* item = G_CDataManager()->find_item(rule.rewards.items[i].item_id);
        if (!item || !item->vtable_ || !item->vtable_->is_avatar_item || !item->vtable_->is_creature_item ||
            item->vtable_->is_avatar_item(item) || item->vtable_->is_creature_item(item) || item->isCerashopPackageItem()) return kUnsupported;
        if (!item->is_stackable()) {
            if (!item->vtable_->get_item_type || item->vtable_->get_item_type(item) != 22) return kUnsupported;
            equipment.insert(rule.rewards.items[i].item_id);
        }
    }
    rule.equipment_items.assign(equipment.begin(), equipment.end());
    const time_t seconds = GlobalData::s_systemTime_.getCurSec(); struct tm local = {}; char date[20] = {};
    if (seconds <= 0 || !localtime_r(&seconds, &local) || std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", &local) != 19u) return kInvalid;
    rule.completion_time.assign(date, date + 19u); if (!ValidRule(rule)) return kInvalid;
    out = rule; return kReady;
}


bool BuildAccountQuestCacheProjection(const Identity& current, const AccountQuestImage& image, const Digest& entitlement,
                                      const Digest& step_hash, AccountQuestCacheProjection& out) {
    if (!ValidIdentity(current) || !ValidAccountQuestImage(image)) return false;
    AccountQuestCacheProjection projection; projection.current_identity = current; projection.entitlement_key = entitlement;
    projection.step_hash = step_hash; projection.account_revision = image.owner_revision;
    std::vector<Cell> cells; if (!EncodeAccountQuestImage(image, cells)) return false;
    Bytes bytes; const char tag[] = "CN12-GM-ACCOUNT-CACHE-PROJECTION-V1"; Raw(bytes, tag, sizeof(tag) - 1u);
    Number(bytes, current.authenticated_uid, 8u); Number(bytes, current.member_id, 4u); Number(bytes, current.server_group, 4u);
    for (size_t i = 0u; i < cells.size(); ++i) {
        Number(bytes, cells[i].kind, 1u); Number(bytes, cells[i].number, 8u); Number(bytes, cells[i].binary.size(), 4u);
        if (!cells[i].binary.empty()) Raw(bytes, &cells[i].binary[0], cells[i].binary.size());
    }
    if (!Hash(bytes, projection.snapshot_hash)) return false;
    for (size_t i = 0u; i < image.states.size(); ++i) {
        const AccountQuestStateImage& state = image.states[i]; const AccountQuestCacheRecord record = {state.quest, state.state, state.trigger, state.revision};
        projection.records.push_back(record);
    }
    out = projection; return true;
}

}  // namespace gm_reward_owner
