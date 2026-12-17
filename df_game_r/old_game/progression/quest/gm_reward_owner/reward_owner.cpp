#include "old_game/progression/quest/gm_reward_owner/reward_owner.h"
#include "infra/security/policy/checksum.h"
#include "old_data/db/mail/mailbox_payload.h"
#include "old_game/progression/quest/gm_reward_owner/exp_projector.h"
#include "old_game/progression/quest/gm_reward_owner/achievement_projector.h"
#include "old_game/progression/quest/gm_reward_owner/account_quest_projector.h"
#include "old_game/progression/quest/gm_reward_owner/completion_projector.h"

#include <cstring>
#include <limits>
#include <set>

namespace gm_reward_owner {
namespace {

const uint32_t kMagic = 0x31524d47u;  // GMR1, canonical little-endian encoding
const size_t kMaximumIntent = 1024u * 1024u;
const uint32_t kImplementedEffects = kQuestCompletion | kWalletGold |
    kQuestPointsAndPieces | kMailedItemsAndGold | kExperienceAndLevel | kOtherNormalTail;

void U64(Bytes& out, uint64_t value, unsigned count) {
    for (unsigned i = 0; i < count; ++i) out.push_back(static_cast<uint8_t>(value >> (i * 8u)));
}


void Raw(Bytes& out, const void* bytes, size_t count) {
    const uint8_t* p = static_cast<const uint8_t*>(bytes);
    out.insert(out.end(), p, p + count);
}


void Blob(Bytes& out, const Bytes& bytes) {
    U64(out, bytes.size(), 4u);
    if (!bytes.empty()) Raw(out, &bytes[0], bytes.size());
}


class Reader {
public:
    explicit Reader(const Bytes& bytes) : bytes_(bytes), offset_(0u), valid_(true) {}
    uint64_t Number(unsigned count) {
        uint64_t value = 0u;
        if (!valid_ || count > 8u || count > bytes_.size() - offset_) { valid_ = false; return 0u; }
        for (unsigned i = 0u; i < count; ++i) value |= static_cast<uint64_t>(bytes_[offset_++]) << (i * 8u);
        return value;
    }
    bool Raw(void* output, size_t count) {
        if (!valid_ || count > bytes_.size() - offset_) { valid_ = false; return false; }
        if (count) std::memcpy(output, &bytes_[offset_], count);
        offset_ += count;
        return true;
    }
    bool Blob(Bytes& output, uint32_t limit) {
        const uint32_t size = static_cast<uint32_t>(Number(4u));
        if (!valid_ || size > limit || size > bytes_.size() - offset_) { valid_ = false; return false; }
        output.resize(size);
        return Raw(size ? &output[0] : 0, size);
    }
    bool Done() const { return valid_ && offset_ == bytes_.size(); }
    bool Valid() const { return valid_; }
private:
    const Bytes& bytes_;
    size_t offset_;
    bool valid_;
};


bool Nonzero(const uint8_t* bytes, size_t size) {
    for (size_t i = 0; i < size; ++i) if (bytes[i]) return true;
    return false;
}


uint32_t DomainEffect(uint16_t domain) {
    switch (domain) {
        case kWallet: return kWalletGold;
        case kQuestShop: return kQuestPointsAndPieces;
        case kCharacterQuest: return kQuestCompletion;
        case kCharacterInfo: case kCharacterStat: case kOrdinarySkill: case kFairPvpSkill: return kExperienceAndLevel;
        default: return 0u;
    }
}


void EncodeIdentity(const Identity& id, Bytes& out) {
    U64(out, id.authenticated_uid, 8u); U64(out, id.member_id, 4u);
    U64(out, id.character_no, 4u); U64(out, static_cast<uint32_t>(id.server_group), 4u);
    U64(out, static_cast<uint32_t>(id.routing_user), 4u); U64(out, id.session_increment, 4u);
    U64(out, id.character_unique, 4u); U64(out, id.character_epoch, 8u);
}


void DecodeIdentity(Reader& in, Identity& id) {
    id.authenticated_uid = in.Number(8u); id.member_id = static_cast<uint32_t>(in.Number(4u));
    id.character_no = static_cast<uint32_t>(in.Number(4u)); id.server_group = static_cast<int32_t>(in.Number(4u));
    id.routing_user = static_cast<int32_t>(in.Number(4u)); id.session_increment = static_cast<uint32_t>(in.Number(4u));
    id.character_unique = static_cast<uint32_t>(in.Number(4u)); id.character_epoch = in.Number(8u);
}


void EncodeCells(const std::vector<Cell>& cells, Bytes& out) {
    U64(out, cells.size(), 4u);
    for (size_t i = 0; i < cells.size(); ++i) {
        U64(out, cells[i].kind, 1u); U64(out, cells[i].number, 8u); Blob(out, cells[i].binary);
    }
}


bool DecodeCells(Reader& in, std::vector<Cell>& cells) {
    const uint32_t count = static_cast<uint32_t>(in.Number(4u));
    if (!in.Valid() || count > 64u) return false;
    cells.resize(count);
    for (size_t i = 0; i < cells.size(); ++i) {
        cells[i].kind = static_cast<uint8_t>(in.Number(1u));
        cells[i].number = in.Number(8u);
        if (!in.Blob(cells[i].binary, 65536u)) return false;
    }
    return true;
}


bool MailToken(const Intent& intent, const MailIntent& mail, uint8_t output[16]) {
    Bytes seed; Raw(seed, "GM-QUEST-MAIL-V1", 16u);
    Raw(seed, intent.entitlement_key.bytes, 32u);
    U64(seed, mail.business_ordinal, 4u); Raw(seed, mail.payload_hash.bytes, 32u);
    Digest hash;
    if (!Hash(seed, hash)) return false;
    std::memcpy(output, hash.bytes, 16u);
    return Nonzero(output, 16u);
}


Result RollForward(Store& store, const Intent& intent, const Digest& hash, Receipt& receipt) {
    Result result = store.CheckFence(intent, hash);
    if (result != kReady) return result;
    for (uint32_t i = 0u; i < intent.domains.size(); ++i) {
        result = store.ApplyDomain(intent, hash, i);
        if (result != kReady) return result;
    }
    for (uint32_t i = 0u; i < intent.mails.size(); ++i) {
        result = store.ConfirmMail(intent, hash, i);
        if (result != kReady) return result;
    }
    for (uint32_t i = 0u; i < intent.effects.size(); ++i) {
        result = store.ConfirmEffect(intent, hash, i);
        if (result != kReady) return result;
    }
    return store.Complete(intent, hash, receipt);
}

}  // namespace

Digest::Digest() { std::memset(bytes, 0, sizeof(bytes)); }


bool Digest::operator==(const Digest& other) const { return std::memcmp(bytes, other.bytes, 32u) == 0; }


bool Digest::operator!=(const Digest& other) const { return !(*this == other); }


Identity::Identity() : authenticated_uid(0u), member_id(0u), character_no(0u), server_group(-1),
    routing_user(-1), session_increment(0u), character_unique(0u), character_epoch(0u) {}


Cell::Cell() : kind(0u), number(0u), binary() {}


Cell Cell::Unsigned(uint64_t value) { Cell cell; cell.kind = kUnsigned; cell.number = value; return cell; }


Cell Cell::Binary(const Bytes& value) { Cell cell; cell.kind = kBinary; cell.binary = value; return cell; }


Cell Cell::Signed(int64_t value) { Cell cell; cell.kind = kSigned; cell.number = static_cast<uint64_t>(value); return cell; }


Cell Cell::Null() { Cell cell; cell.kind = kNull; return cell; }


bool Cell::operator==(const Cell& other) const {
    return kind == other.kind && number == other.number && binary == other.binary;
}


MailIntent::MailIntent() : business_ordinal(0u), payload_hash(), request() {
    std::memset(delivery_token, 0, sizeof(delivery_token));
}


EffectIntent::EffectIntent() : kind(0u), business_key(), payload_hash(), payload(), owner_projection_hash(), owner_projection() {}


Intent::Intent() : encoding_version(1u), accepted_identity(), entitlement_key(), job_key(), plan_hash(), pvf_hash(), rule_hash(),
    node_id(0u), node_kind(0u), scope(0u), period(), expected_owner_revision(0u),
    required_effects(0u), covered_effects(0u), normal_tail_audited(false),
    explicit_choices_validated(false), domains(), mails(), effects(), completion_rule() {}


Receipt::Receipt() : key(), payload_hash(), owner_revision(0u) {}


Store::~Store() {}


Result Store::ConfirmEffect(const Intent&, const Digest&, uint32_t) { return kUnsupported; }


bool ValidIdentity(const Identity& id) {
    return id.authenticated_uid && id.member_id && id.character_no && id.server_group >= 0 &&
        id.server_group < 18 && id.routing_user >= 0 && id.session_increment &&
        id.character_unique && id.character_epoch;
}


bool SameOwner(const Identity& a, const Identity& b) {
    return a.authenticated_uid == b.authenticated_uid && a.member_id == b.member_id &&
        a.character_no == b.character_no && a.server_group == b.server_group;
}


bool SameSession(const Identity& a, const Identity& b) {
    return SameOwner(a, b) && a.routing_user == b.routing_user &&
        a.session_increment == b.session_increment && a.character_epoch == b.character_epoch &&
        a.character_unique == b.character_unique;
}


bool Hash(const Bytes& bytes, Digest& out) {
    if (bytes.empty() || bytes.size() > kMaximumIntent) return false;
    CNChecksumSha256 checksum;
    return checksum.MakeChecksumFromMemory(&bytes[0], static_cast<int>(bytes.size()),
        out.bytes, sizeof(out.bytes)) == CHECKSUM_RESULT_OK;
}


bool EntitlementKey(const Identity& id, uint8_t scope, uint8_t kind,
                    uint32_t node, const std::string& period, Digest& output) {
    if (!ValidIdentity(id) || (scope != 1u && scope != 2u) || (kind != 1u && kind != 2u) ||
        !node || node >= 30000u || period.size() > 128u) return false;
    Bytes bytes; Raw(bytes, "GM-ENTITLEMENT-V1", 17u); U64(bytes, id.server_group, 4u);
    U64(bytes, scope, 1u); U64(bytes, scope == 1u ? id.character_no : id.member_id, 4u);
    U64(bytes, kind, 1u); U64(bytes, node, 4u);
    Bytes raw_period(period.begin(), period.end()); Blob(bytes, raw_period);
    return Hash(bytes, output);
}


bool Encode(const Intent& intent, Bytes& out) {
    if (intent.encoding_version != 1u && intent.encoding_version != 2u && intent.encoding_version != 3u) return false;
    if (intent.encoding_version == 1u && !intent.effects.empty()) return false;
    if (intent.encoding_version != 3u && !intent.completion_rule.empty()) return false;
    out.clear(); U64(out, kMagic, 4u); U64(out, intent.encoding_version, 2u);
    EncodeIdentity(intent.accepted_identity, out);
    Raw(out, intent.entitlement_key.bytes, 32u); Raw(out, intent.job_key.bytes, 32u);
    Raw(out, intent.plan_hash.bytes, 32u); Raw(out, intent.pvf_hash.bytes, 32u); Raw(out, intent.rule_hash.bytes, 32u);
    U64(out, intent.node_id, 4u); U64(out, intent.node_kind, 1u); U64(out, intent.scope, 1u);
    Bytes period(intent.period.begin(), intent.period.end()); Blob(out, period);
    U64(out, intent.expected_owner_revision, 8u); U64(out, intent.required_effects, 4u);
    U64(out, intent.covered_effects, 4u); U64(out, intent.normal_tail_audited ? 1u : 0u, 1u);
    U64(out, intent.explicit_choices_validated ? 1u : 0u, 1u);
    U64(out, intent.domains.size(), 4u);
    for (size_t i = 0; i < intent.domains.size(); ++i) {
        U64(out, intent.domains[i].domain, 2u);
        EncodeCells(intent.domains[i].expected, out); EncodeCells(intent.domains[i].desired, out);
    }
    U64(out, intent.mails.size(), 4u);
    for (size_t i = 0; i < intent.mails.size(); ++i) {
        U64(out, intent.mails[i].business_ordinal, 4u); Raw(out, intent.mails[i].delivery_token, 16u);
        Raw(out, intent.mails[i].payload_hash.bytes, 32u); Blob(out, intent.mails[i].request);
    }
    if (intent.encoding_version >= 2u) {
        U64(out, intent.effects.size(), 4u);
        for (size_t i = 0; i < intent.effects.size(); ++i) {
            U64(out, intent.effects[i].kind, 2u); Raw(out, intent.effects[i].business_key.bytes, 32u);
            Raw(out, intent.effects[i].payload_hash.bytes, 32u); Blob(out, intent.effects[i].payload);
            Raw(out, intent.effects[i].owner_projection_hash.bytes, 32u); Blob(out, intent.effects[i].owner_projection);
        }
    }
    if (intent.encoding_version == 3u) Blob(out, intent.completion_rule);
    return out.size() <= kMaximumIntent;
}


bool Decode(const Bytes& bytes, Intent& out) {
    if (bytes.empty() || bytes.size() > kMaximumIntent) return false;
    Intent value; Reader in(bytes);
    if (in.Number(4u) != kMagic) return false;
    value.encoding_version = static_cast<uint16_t>(in.Number(2u));
    if (value.encoding_version != 1u && value.encoding_version != 2u && value.encoding_version != 3u) return false;
    DecodeIdentity(in, value.accepted_identity);
    in.Raw(value.entitlement_key.bytes, 32u); in.Raw(value.job_key.bytes, 32u);
    in.Raw(value.plan_hash.bytes, 32u); in.Raw(value.pvf_hash.bytes, 32u); in.Raw(value.rule_hash.bytes, 32u);
    value.node_id = static_cast<uint32_t>(in.Number(4u)); value.node_kind = static_cast<uint8_t>(in.Number(1u));
    value.scope = static_cast<uint8_t>(in.Number(1u)); Bytes period;
    if (!in.Blob(period, 128u)) return false;
    value.period.assign(period.begin(), period.end()); value.expected_owner_revision = in.Number(8u);
    value.required_effects = static_cast<uint32_t>(in.Number(4u)); value.covered_effects = static_cast<uint32_t>(in.Number(4u));
    const uint64_t tail = in.Number(1u), choices = in.Number(1u);
    if (tail > 1u || choices > 1u) return false;
    value.normal_tail_audited = tail == 1u; value.explicit_choices_validated = choices == 1u;
    const uint32_t domains = static_cast<uint32_t>(in.Number(4u));
    if (!in.Valid() || domains > 7u) return false;
    value.domains.resize(domains);
    for (size_t i = 0; i < domains; ++i) {
        value.domains[i].domain = static_cast<uint16_t>(in.Number(2u));
        if (!DecodeCells(in, value.domains[i].expected) || !DecodeCells(in, value.domains[i].desired)) return false;
    }
    const uint32_t mails = static_cast<uint32_t>(in.Number(4u));
    if (!in.Valid() || mails > 512u) return false;
    value.mails.resize(mails);
    for (size_t i = 0; i < mails; ++i) {
        value.mails[i].business_ordinal = static_cast<uint32_t>(in.Number(4u));
        in.Raw(value.mails[i].delivery_token, 16u); in.Raw(value.mails[i].payload_hash.bytes, 32u);
        if (!in.Blob(value.mails[i].request, 364u)) return false;
    }
    if (value.encoding_version >= 2u) {
        const uint32_t effects = static_cast<uint32_t>(in.Number(4u));
        if (!in.Valid() || effects > 4096u) return false;
        value.effects.resize(effects);
        for (size_t i = 0; i < effects; ++i) {
            value.effects[i].kind = static_cast<uint16_t>(in.Number(2u));
            in.Raw(value.effects[i].business_key.bytes, 32u); in.Raw(value.effects[i].payload_hash.bytes, 32u);
            if (!in.Blob(value.effects[i].payload, 4096u)) return false;
            in.Raw(value.effects[i].owner_projection_hash.bytes, 32u);
            if (!in.Blob(value.effects[i].owner_projection, 8192u)) return false;
        }
    }
    if (value.encoding_version == 3u && !in.Blob(value.completion_rule, 256u)) return false;
    Bytes canonical;
    if (!in.Done() || !Encode(value, canonical) || canonical != bytes) return false;
    out = value;
    return true;
}


Result Validate(const Intent& intent) {
    if (!ValidIdentity(intent.accepted_identity) || !Nonzero(intent.entitlement_key.bytes, 32u) ||
        !Nonzero(intent.job_key.bytes, 32u) || !Nonzero(intent.plan_hash.bytes, 32u) ||
        !Nonzero(intent.pvf_hash.bytes, 32u) || !Nonzero(intent.rule_hash.bytes, 32u) ||
        !intent.node_id || intent.node_id >= 30000u || intent.period.size() > 128u ||
        intent.expected_owner_revision == std::numeric_limits<uint64_t>::max()) return kInvalid;
    Digest expected_key;
    if (!EntitlementKey(intent.accepted_identity, intent.scope, intent.node_kind, intent.node_id, intent.period, expected_key) ||
        expected_key != intent.entitlement_key) return kInvalid;
    if (intent.encoding_version == 3u)
        return ValidateCompletionOnlyIntent(intent) ? kReady : kInvalid;
    if (!intent.completion_rule.empty() || IsCompletionOnlyRuleHash(intent.rule_hash)) return kInvalid;
    // Grade7 has its own complete native chain: progress/title banks plus
    // independent individual/chapter business mails. Never reinterpret it as
    // a normal quest/EXP node or silently accept a progress-only postimage.
    if (intent.node_kind == 2u && intent.scope == 1u)
        return ValidateAchievementIntent(intent) ? kReady : kInvalid;
    // Account completion is an independent authority. It may never borrow a
    // character clearbit or use the ordinary whitelist to skip account state.
    if (intent.node_kind == 1u && intent.scope == 2u)
        return ValidateAccountQuestIntent(intent) ? kReady : kInvalid;
    if (intent.scope != 1u || intent.node_kind != 1u || !intent.normal_tail_audited ||
        (intent.required_effects & ~kImplementedEffects) || intent.covered_effects != intent.required_effects)
        return kUnsupported;
    if (intent.encoding_version == 1u && (intent.required_effects & (kExperienceAndLevel | kOtherNormalTail))) return kUnsupported;
    if (!intent.explicit_choices_validated || intent.domains.empty() || intent.domains.size() > 7u ||
        intent.mails.size() > 512u || !(intent.required_effects & kQuestCompletion)) return kInvalid;
    std::set<uint16_t> seen;
    uint32_t observed = intent.mails.empty() ? 0u : static_cast<uint32_t>(kMailedItemsAndGold);
    if (!intent.effects.empty()) observed |= kOtherNormalTail;
    for (size_t i = 0; i < intent.domains.size(); ++i) {
        const DomainIntent& row = intent.domains[i];
        if (!seen.insert(row.domain).second || !DomainEffect(row.domain)) return kInvalid;
        observed |= DomainEffect(row.domain);
        if (row.domain >= kCharacterInfo) {
            if (ValidateExpDomain(row) != kReady) return kInvalid;
            continue;
        }
        const size_t count = row.domain == kWallet ? 1u : row.domain == kQuestShop ? 2u : 43u;
        if (row.expected.size() != count || row.desired.size() != count) return kInvalid;
        for (size_t c = 0; c < count; ++c) {
            const bool binary = row.domain == kCharacterQuest && (c == 0u || c == 42u);
            const uint8_t kind = binary ? kBinary : kUnsigned;
            const Cell& before = row.expected[c]; const Cell& after = row.desired[c];
            if (before.kind != kind || after.kind != kind ||
                (!binary && (before.number > 0xffffffffu || after.number > 0xffffffffu ||
                    !before.binary.empty() || !after.binary.empty())) ||
                (binary && (before.number || after.number || before.binary.empty() || after.binary.empty() ||
                    before.binary.size() > 65535u || after.binary.size() > 65535u))) return kInvalid;
            if (binary && c == 42u && (before.binary.size() != 40u || after.binary.size() != 40u)) return kInvalid;
        }
        if (row.domain == kWallet && (row.desired[0].number < row.expected[0].number ||
            row.expected[0].number > 0x7fffffffu || row.desired[0].number > 0x7fffffffu)) return kInvalid;
        if (row.domain == kQuestShop && (row.desired[0].number < row.expected[0].number ||
            row.desired[1].number < row.expected[1].number || row.expected[1].number > 65535u || row.desired[1].number > 65535u)) return kInvalid;
    }
    if (observed != intent.required_effects) return kInvalid;
    if (!intent.effects.empty() && !(intent.required_effects & kExperienceAndLevel)) return kInvalid;
    if (intent.required_effects & kExperienceAndLevel) {
        if (!seen.count(kCharacterInfo) || !seen.count(kCharacterStat) ||
            (seen.count(kOrdinarySkill) + seen.count(kFairPvpSkill)) != 1u || intent.encoding_version != 2u) return kInvalid;
        if (!ValidateExperienceIntent(intent)) return kInvalid;
    }
    if (intent.effects.size() > 4096u || (intent.encoding_version == 1u && !intent.effects.empty())) return kInvalid;
    std::set<std::string> effect_keys;
    for (size_t i = 0; i < intent.effects.size(); ++i) {
        const EffectIntent& effect = intent.effects[i];
        if (!ValidExpEffectOwner(intent, effect) || !effect_keys.insert(std::string(reinterpret_cast<const char*>(effect.business_key.bytes), 32u)).second) return kInvalid;
        if (!effect.owner_projection.empty()) {
            Digest projection_hash;
            if (!Hash(effect.owner_projection, projection_hash) || projection_hash != effect.owner_projection_hash) return kInvalid;
        }
    }
    std::set<uint32_t> ordinals;
    for (size_t i = 0; i < intent.mails.size(); ++i) {
        const MailIntent& mail = intent.mails[i]; Digest hash; uint8_t token[16];
        if (!ordinals.insert(mail.business_ordinal).second || mail.request.size() != 364u ||
            !Hash(mail.request, hash) || hash != mail.payload_hash || !MailToken(intent, mail, token) ||
            std::memcmp(token, mail.delivery_token, 16u)) return kInvalid;
        SIG_MAILBOX_SEND_NEW_MAIL::Request request;
        std::memcpy(&request, &mail.request[0], sizeof(request));
        if (request.receiver_charac_no <= 0 || static_cast<uint32_t>(request.receiver_charac_no) != intent.accepted_identity.character_no ||
            request.server_group != intent.accepted_identity.server_group || request.gold < 0 || (!request.item_id && !request.gold) ||
            request.letter_text_length > sizeof(request.letter_text) ||
            !std::memchr(request.sender_charac_name, 0, sizeof(request.sender_charac_name))) return kInvalid;
        // These need their own avatar/creature DBWORK payloads and receipts.
        // A postal row alone must never masquerade as that item domain.
        if (request.avatar_flag || request.creature_flag || request.db_work) return kUnsupported;
    }
    return kReady;
}


bool Seal(Intent& intent, Digest& payload_hash) {
    for (size_t i = 0; i < intent.mails.size(); ++i) {
        if (!Hash(intent.mails[i].request, intent.mails[i].payload_hash) ||
            !MailToken(intent, intent.mails[i], intent.mails[i].delivery_token)) return false;
    }
    Bytes bytes;
    return Validate(intent) == kReady && Encode(intent, bytes) && Hash(bytes, payload_hash);
}


Result Execute(Store& store, const Intent& intent, Receipt& receipt) {
    receipt = Receipt();
    Result result = Validate(intent);
    if (result != kReady) return result;
    Bytes bytes; Digest hash;
    if (!Encode(intent, bytes) || !Hash(bytes, hash)) return kInvalid;
    result = store.Prepare(intent, bytes, hash);
    if (result != kReady && result != kCompleted) return result;
    return RollForward(store, intent, hash, receipt);
}


Result Recover(Store& store, const Identity& owner, const Digest& key, Receipt& receipt) {
    receipt = Receipt();
    if (!ValidIdentity(owner)) return kIdentityMismatch;
    Intent intent; Digest hash;
    Result result = store.Load(owner, key, intent, hash);
    if (result != kReady && result != kCompleted) return result;
    if (!SameOwner(owner, intent.accepted_identity)) return kIdentityMismatch;
    Bytes bytes; Digest actual;
    if (Validate(intent) != kReady || !Encode(intent, bytes) || !Hash(bytes, actual) || actual != hash) return kInvalid;
    return RollForward(store, intent, hash, receipt);
}


bool SplitGold(uint64_t current, uint64_t limit, uint64_t reward,
               uint32_t& desired, uint64_t& overflow) {
    if (current > 0x7fffffffu || limit > 0x7fffffffu || current > limit) return false;
    const uint64_t available = limit - current;
    const uint64_t wallet = reward < available ? reward : available;
    desired = static_cast<uint32_t>(current + wallet); overflow = reward - wallet;
    return true;
}


bool AddQuestCurrency(uint32_t current, uint64_t reward, uint32_t& desired) {
    if (reward > 0xffffffffULL - current) return false;
    desired = current + static_cast<uint32_t>(reward);
    return true;
}


bool AddQuestPieces(uint32_t current, uint64_t reward, uint32_t& desired) {
    if (current > 65535u || reward > 65535u - current) return false;
    desired = current + static_cast<uint32_t>(reward);
    return true;
}

}  // namespace gm_reward_owner
