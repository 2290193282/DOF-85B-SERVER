#include "old_game/progression/quest/gm_reward_owner/achievement_projector.h"
#include "old_game/progression/quest/gm_reward_owner/completion_projector.h"

#include "common/config.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/system_time.h"
#include "common/types/compressed_blob.h"
#include "old_data/PVF/etc/equipment_growth.h"
#include "old_data/PVF/etc/title_book_info.h"
#include "old_data/db/inventory/achievement_payload.h"
#include "old_data/db/mail/mailbox_payload.h"
#include "old_game/activity/schedule/event_value_types.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/quest/gm_quest_reward_quote.h"
#include "old_game/progression/quest/quest_runtime.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <ctime>
#include <map>
#include <set>

namespace gm_reward_owner {
namespace {

const unsigned kBankBytes[4] = {4270u, 12200u, 7320u, 3660u};
const uint32_t kManifestMagic = 0x314d4147u; // GAM1
const uint32_t kMailMagic = 0x314c4147u; // GAL1

bool Nonzero(const uint8_t* p, size_t n) {
    for (size_t i = 0u; i < n; ++i) if (p[i]) return true;
    return false;
}


void Number(Bytes& b, uint64_t v, unsigned n) {
    for (unsigned i = 0u; i < n; ++i) b.push_back(static_cast<uint8_t>(v >> (8u * i)));
}


void Raw(Bytes& b, const void* p, size_t n) {
    const uint8_t* first = static_cast<const uint8_t*>(p);
    b.insert(b.end(), first, first + n);
}


void Blob(Bytes& b, const Bytes& v) { Number(b, v.size(), 4u); if (!v.empty()) Raw(b, &v[0], v.size()); }


void String(Bytes& b, const std::string& v) { Number(b, v.size(), 4u); if (!v.empty()) Raw(b, v.data(), v.size()); }


class Reader {
public:
    explicit Reader(const Bytes& b) : bytes_(b), offset_(0u), good_(true) {}
    uint64_t Read(unsigned n) {
        if (!good_ || n > 8u || n > bytes_.size() - offset_) { good_ = false; return 0u; }
        uint64_t v = 0u;
        for (unsigned i = 0u; i < n; ++i) v |= static_cast<uint64_t>(bytes_[offset_++]) << (8u * i);
        return v;
    }
    bool RawRead(void* p, size_t n) {
        if (!good_ || n > bytes_.size() - offset_) { good_ = false; return false; }
        if (n) std::memcpy(p, &bytes_[offset_], n);
        offset_ += n; return true;
    }
    bool BlobRead(Bytes& b, size_t maximum) {
        const uint64_t n = Read(4u);
        if (!good_ || n > maximum || n > bytes_.size() - offset_) { good_ = false; return false; }
        b.assign(bytes_.begin() + offset_, bytes_.begin() + offset_ + n); offset_ += n; return true;
    }
    bool StringRead(std::string& s, size_t maximum) {
        Bytes b;
        if (!BlobRead(b, maximum)) return false;
        s.assign(b.begin(), b.end()); return true;
    }
    bool Done() const { return good_ && offset_ == bytes_.size(); }
    bool Good() const { return good_; }
private:
    const Bytes& bytes_; size_t offset_; bool good_;
};


uint32_t Read32(const Bytes& b, size_t offset) {
    return static_cast<uint32_t>(b[offset]) | (static_cast<uint32_t>(b[offset + 1u]) << 8u) |
        (static_cast<uint32_t>(b[offset + 2u]) << 16u) | (static_cast<uint32_t>(b[offset + 3u]) << 24u);
}


void Put(Bytes& b, size_t offset, uint32_t value, unsigned size) {
    for (unsigned i = 0u; i < size; ++i) b[offset + i] = static_cast<uint8_t>(value >> (8u * i));
}


bool Date(const Bytes& b) {
    if (b.size() != 19u) return false;
    for (size_t i = 0u; i < b.size(); ++i) {
        const uint8_t separator = i == 4u || i == 7u ? '-' : i == 10u ? ' ' : i == 13u || i == 16u ? ':' : 0u;
        if (separator ? b[i] != separator : b[i] < '0' || b[i] > '9') return false;
    }
    const unsigned year = (b[0] - '0') * 1000u + (b[1] - '0') * 100u + (b[2] - '0') * 10u + b[3] - '0';
    const unsigned month = (b[5] - '0') * 10u + b[6] - '0', day = (b[8] - '0') * 10u + b[9] - '0';
    const unsigned hour = (b[11] - '0') * 10u + b[12] - '0', minute = (b[14] - '0') * 10u + b[15] - '0';
    const unsigned second = (b[17] - '0') * 10u + b[18] - '0';
    if (!year && !month && !day && !hour && !minute && !second) return true; // historical native zero DATETIME
    const unsigned days[12] = {31u, 28u, 31u, 30u, 31u, 30u, 31u, 31u, 30u, 31u, 30u, 31u};
    if (year < 1000u || month < 1u || month > 12u || !day || hour > 23u || minute > 59u || second > 59u) return false;
    const unsigned limit = days[month - 1u] + (month == 2u && (year % 400u == 0u || (year % 4u == 0u && year % 100u != 0u)) ? 1u : 0u);
    return day <= limit;
}


bool Inflate(const Cell& c, unsigned n, Bytes& out) {
    if (c.kind != kBinary || c.number || c.binary.empty() || c.binary.size() > n + n / 5u + 12u) return false;
    out.assign(n, 0u); unsigned raw = n;
    return uncompress_zip(reinterpret_cast<char*>(&out[0]), raw,
        reinterpret_cast<const char*>(&c.binary[0]), c.binary.size()) == 1 && raw == n;
}


bool Deflate(const Bytes& raw, Cell& out) {
    if (raw.empty()) return false;
    Bytes zip(raw.size() + raw.size() / 5u + 12u); unsigned length = zip.size();
    if (compress_zip(reinterpret_cast<char*>(&zip[0]), length,
        reinterpret_cast<const char*>(&raw[0]), raw.size()) != 1 || !length || length > zip.size()) return false;
    zip.resize(length); out = Cell::Binary(zip); return true;
}


bool Records(const Bytes& raw, std::map<uint32_t, Bytes>& records) {
    if (raw.size() != 6144u) return false;
    records.clear(); bool tail = false;
    for (unsigned slot = 0u; slot < 512u; ++slot) {
        const size_t offset = slot * sizeof(stAchievement);
        const uint32_t id = Read32(raw, offset);
        if (!id) {
            tail = true;
            if (Nonzero(&raw[offset], sizeof(stAchievement))) return false;
        } else {
            if (tail || id >= 30000u || records.count(id)) return false;
            records[id] = Bytes(raw.begin() + offset, raw.begin() + offset + sizeof(stAchievement));
        }
    }
    return true;
}


bool Complete(const std::map<uint32_t, Bytes>& records, uint32_t id) {
    std::map<uint32_t, Bytes>::const_iterator it = records.find(id);
    return it != records.end() && !Nonzero(&it->second[4], 6u);
}


bool SectionComplete(const std::map<uint32_t, Bytes>& records, const AchievementRule& rule) {
    for (size_t i = 0u; i < rule.section_achievements.size(); ++i)
        if (!Complete(records, rule.section_achievements[i])) return false;
    return true;
}


void EncodeItem(Bytes& out, const AchievementItemRule& item) {
    Number(out, item.item_id, 4u); Number(out, static_cast<uint32_t>(item.add_info), 4u);
    Number(out, item.stackable, 1u); Number(out, item.avatar, 1u); Number(out, item.creature, 1u); Number(out, item.growth, 1u); Number(out, item.package, 1u);
    const int32_t fields[] = {item.native_type, item.attach_type, item.period_after_unsealing, item.usable_days,
        item.expiration_time, item.maximum_endurance, item.trade_limit_count};
    for (size_t i = 0u; i < sizeof(fields) / sizeof(fields[0]); ++i) Number(out, static_cast<uint32_t>(fields[i]), 4u);
}


bool DecodeItem(Reader& in, AchievementItemRule& item) {
    item.item_id = in.Read(4u); item.add_info = static_cast<int32_t>(in.Read(4u));
    bool* flags[] = {&item.stackable, &item.avatar, &item.creature, &item.growth, &item.package};
    for (unsigned i = 0u; i < 5u; ++i) { const uint64_t value = in.Read(1u); if (value > 1u) return false; *flags[i] = value == 1u; }
    int32_t* fields[] = {&item.native_type, &item.attach_type, &item.period_after_unsealing, &item.usable_days,
        &item.expiration_time, &item.maximum_endurance, &item.trade_limit_count};
    for (size_t i = 0u; i < sizeof(fields) / sizeof(fields[0]); ++i) *fields[i] = static_cast<int32_t>(in.Read(4u));
    return in.Good();
}


void EncodePostal(Bytes& out, const AchievementPostalRule& postal) {
    Number(out, postal.present, 1u); EncodeItem(out, postal.item); String(out, postal.title); String(out, postal.text);
}


bool DecodePostal(Reader& in, AchievementPostalRule& postal) {
    const uint64_t present = in.Read(1u); postal.present = present == 1u;
    return present <= 1u && DecodeItem(in, postal.item) && in.StringRead(postal.title, 4096u) && in.StringRead(postal.text, 4096u);
}


bool EncodeManifest(const AchievementRule& r, const std::vector<AchievementGuidReservation>& guids, Bytes& out) {
    out.clear(); Number(out, kManifestMagic, 4u); Number(out, 1u, 2u);
    Number(out, r.achievement_id, 4u); Number(out, r.character_level, 4u); Number(out, r.minimum_level, 4u);
    Number(out, r.captured_seconds, 4u); Number(out, r.local_hour, 1u);
    for (unsigned i = 0u; i < 3u; ++i) Number(out, r.initial_progress[i], 2u);
    Blob(out, r.completion_time); Number(out, r.has_title, 1u);
    Number(out, static_cast<uint32_t>(r.title_category), 4u); Number(out, static_cast<uint32_t>(r.title_slot), 4u);
    EncodeItem(out, r.title_item); EncodePostal(out, r.personal); Number(out, r.has_section, 1u);
    Number(out, r.section_index, 4u); Number(out, static_cast<uint32_t>(r.section_category), 4u);
    Number(out, static_cast<uint32_t>(r.section_start), 4u); Number(out, static_cast<uint32_t>(r.section_end), 4u);
    Number(out, r.section_achievements.size(), 4u);
    for (size_t i = 0u; i < r.section_achievements.size(); ++i) Number(out, r.section_achievements[i], 4u);
    EncodePostal(out, r.chapter); Number(out, guids.size(), 4u);
    for (size_t i = 0u; i < guids.size(); ++i) { Raw(out, guids[i].business_key.bytes, 32u); Blob(out, guids[i].guid); Raw(out, guids[i].durable_proof.bytes, 32u); }
    return out.size() <= 8192u;
}


Result CaptureItem(uint32_t id, uint32_t count, AchievementItemRule& out) {
    CItem* prototype = G_CDataManager() ? G_CDataManager()->find_item(static_cast<int>(id)) : 0;
    if (!prototype || !id || id > 0x7fffffffu || !count || count > 0x7fffffffu || !prototype->vtable_) return kInvalid;
    AchievementItemRule item; item.item_id = id; item.add_info = count;
    item.stackable = prototype->is_stackable() != 0; item.avatar = prototype->vtable_->is_avatar_item(prototype);
    item.creature = prototype->vtable_->is_creature_item(prototype); item.attach_type = prototype->GetAttachType();
    item.period_after_unsealing = prototype->vtable_->period_after_unsealing(prototype);
    item.package = prototype->isCerashopPackageItem();
    item.usable_days = prototype->getUsablePeriod(); item.expiration_time = prototype->getExpirationDate();
    equipment_growth::PrototypeIdentity growth; item.growth = equipment_growth::FindPrototype(id, &growth);
    if (item.stackable) {
        const CStackableItem* value = static_cast<const CStackableItem*>(prototype);
        item.native_type = value->GetItemType(); item.trade_limit_count = value->getTradeLimitCount();
    } else {
        // The native virtual discriminator22 proves the CEquipItem layout.
        if (prototype->vtable_->get_item_type(prototype) != 22) return kUnsupported;
        const CEquipItem* value = static_cast<const CEquipItem*>(prototype);
        item.native_type = value->GetItemType(); item.maximum_endurance = value->maximum_endurance_;
    }
    if (item.avatar || item.creature || item.growth) return kUnsupported;
    out = item; return kReady;
}


const AchievementGuidReservation* GuidFor(const std::vector<AchievementGuidReservation>& guids, const Digest& key) {
    const AchievementGuidReservation* found = 0;
    for (size_t i = 0u; i < guids.size(); ++i) if (guids[i].business_key == key) {
        if (found) return 0;
        found = &guids[i];
    }
    return found;
}


Result ItemFor(const AchievementItemRule& item, const AchievementRule& rule, const Digest& key,
               const std::vector<AchievementGuidReservation>& guids, Bytes& out) {
    Bytes guid;
    if (AchievementItemNeedsGuid(item)) {
        const AchievementGuidReservation* reserved = GuidFor(guids, key);
        if (!reserved || reserved->guid.size() != 10u || !Nonzero(reserved->durable_proof.bytes, 32u)) return kUnsupported;
        guid = reserved->guid;
    }
    return ProjectAchievementItem(item, rule.captured_seconds, guid, out);
}


Result PostalEffect(const Identity& id, const AchievementRule& rule, uint16_t kind,
                    const AchievementPostalRule& postal, const std::vector<AchievementGuidReservation>& guids,
                    EffectIntent& effect) {
    Digest key;
    const int category = kind == kAchievementChapterMail ? rule.section_category : -1;
    const int start = kind == kAchievementChapterMail ? rule.section_start : -1;
    const int end = kind == kAchievementChapterMail ? rule.section_end : -1;
    if (!AchievementBusinessKey(id, kind, rule.achievement_id, category, start, end, key)) return kInvalid;
    Bytes item; const Result result = ItemFor(postal.item, rule, key, guids, item);
    if (result != kReady) return result;
    SIG_MAILBOX_SEND_NEW_MAIL::Request request = {};
    std::strncpy(request.sender_charac_name, postal.title.c_str(), sizeof(request.sender_charac_name) - 1u);
    request.receiver_charac_no = id.character_no; request.server_group = id.server_group;
    request.seal_flag = item[offsetof(Inven_Item, seal_or_state_)]; request.item_id = postal.item.item_id;
    request.add_info = postal.item.add_info; request.upgrade = item[offsetof(Inven_Item, item_attr_)];
    request.endurance = static_cast<uint16_t>(item[offsetof(Inven_Item, avatar_select_)] |
        (static_cast<uint16_t>(item[offsetof(Inven_Item, avatar_select_) + 1u]) << 8u));
    std::memcpy(request.item_guid, &item[offsetof(Inven_Item, globally_unique_id_)], sizeof(request.item_guid));
    const size_t text_length = std::min<size_t>(std::strlen(postal.text.c_str()), sizeof(request.letter_text) - 1u);
    request.letter_text_length = text_length;
    if (text_length) std::memcpy(request.letter_text, postal.text.c_str(), text_length);
    effect = EffectIntent(); effect.kind = kind; effect.business_key = key;
    const uint8_t* raw = reinterpret_cast<const uint8_t*>(&request);
    effect.owner_projection.assign(raw, raw + sizeof(request));
    if (!Hash(effect.owner_projection, effect.owner_projection_hash)) return kInvalid;
    Number(effect.payload, kMailMagic, 4u); Number(effect.payload, 1u, 2u); Number(effect.payload, kind, 2u);
    Number(effect.payload, rule.achievement_id, 4u); Number(effect.payload, static_cast<uint32_t>(category), 4u);
    Number(effect.payload, static_cast<uint32_t>(start), 4u); Number(effect.payload, static_cast<uint32_t>(end), 4u);
    Raw(effect.payload, effect.owner_projection_hash.bytes, 32u);
    return Hash(effect.payload, effect.payload_hash) ? kReady : kInvalid;
}


bool EqualEffect(const EffectIntent& a, const EffectIntent& b) {
    return a.kind == b.kind && a.business_key == b.business_key && a.payload_hash == b.payload_hash &&
        a.payload == b.payload && a.owner_projection_hash == b.owner_projection_hash && a.owner_projection == b.owner_projection;
}

}  // namespace

AchievementItemRule::AchievementItemRule() : item_id(0u), add_info(0), stackable(false), avatar(false),
    creature(false), growth(false), package(false), native_type(0), attach_type(0), period_after_unsealing(0), usable_days(0),
    expiration_time(0), maximum_endurance(0), trade_limit_count(0) {}


AchievementPostalRule::AchievementPostalRule() : present(false), item(), title(), text() {}


AchievementRule::AchievementRule() : achievement_id(0u), character_level(0u), minimum_level(0u),
    captured_seconds(0u), local_hour(0u), completion_time(), has_title(false), title_category(0), title_slot(0),
    title_item(), personal(), has_section(false), section_index(0u), section_category(0), section_start(0),
    section_end(0), section_achievements(), chapter() { std::memset(initial_progress, 0, sizeof(initial_progress)); }


AchievementProjection::AchievementProjection() : title(), achievement(), effects(), chapter_historical_skipped(false) {}


bool ResolveAchievementTitleSlot(int category, int slot, unsigned& bank, unsigned& physical) {
    const int limits[5] = {70, 160, 50, 100, 40};
    if (category < 0 || category >= 5 || slot < 0 || slot >= limits[category]) return false;
    if (!category) { bank = 0u; physical = slot; }
    else if (category == 1) { bank = slot < 140 ? 1u : 2u; physical = slot < 140 ? slot : 100u + slot - 140u; }
    else if (category == 2) { bank = 1u; physical = 140u + slot; }
    else if (category == 3) { bank = 2u; physical = slot; }
    else { bank = 3u; physical = slot; }
    return true;
}


bool AchievementBusinessKey(const Identity& id, uint16_t kind, uint32_t node, int category, int start, int end, Digest& key) {
    if (!ValidIdentity(id) || (kind != kAchievementManifest && kind != kAchievementTitleIdentity &&
        kind != kAchievementPersonalMail && kind != kAchievementChapterMail)) return false;
    if (kind == kAchievementChapterMail ? category < 0 || category >= 5 || start < 0 || end <= start : !node || node >= 30000u) return false;
    Bytes bytes; const char tag[] = "CN12-GM-ACHIEVEMENT-BUSINESS-V1";
    Raw(bytes, tag, sizeof(tag) - 1u); Number(bytes, id.authenticated_uid, 8u); Number(bytes, id.member_id, 4u);
    Number(bytes, id.character_no, 4u); Number(bytes, id.server_group, 4u); Number(bytes, kind, 2u);
    // Chapter identity is independent of the final achievement, job/session,
    // PVF hash and selected reward payload: a changed payload conflicts forever.
    Number(bytes, kind == kAchievementChapterMail ? 0u : node, 4u);
    Number(bytes, static_cast<uint32_t>(kind == kAchievementChapterMail ? category : -1), 4u);
    Number(bytes, static_cast<uint32_t>(kind == kAchievementChapterMail ? start : -1), 4u);
    Number(bytes, static_cast<uint32_t>(kind == kAchievementChapterMail ? end : -1), 4u);
    return Hash(bytes, key);
}


bool AchievementItemNeedsGuid(const AchievementItemRule& item) {
    return !item.stackable && oldsrv::config::IsEquipmentTypeInVocabulary(item.native_type) &&
        ((1u << static_cast<unsigned>(item.native_type)) & 0x03BFFC00u) != 0u;
}


Result ProjectAchievementItem(const AchievementItemRule& r, uint32_t seconds, const Bytes& guid, Bytes& out, bool titlebook_copy) {
    if (!r.item_id || r.item_id > 0x7fffffffu || r.add_info <= 0 || r.native_type < 0 || r.native_type > 255 ||
        r.usable_days < 0 || r.maximum_endurance < 0 || r.maximum_endurance > 65535 || r.trade_limit_count < 0 || r.trade_limit_count > 7) return kInvalid;
    if (r.avatar || r.creature || r.growth || r.package ||
        (!r.stackable && !oldsrv::config::IsEquipmentTypeInVocabulary(r.native_type))) return kUnsupported;
    if (titlebook_copy && (r.stackable || r.native_type != oldsrv::config::kEquipmentTypeTitle || !guid.empty())) return kInvalid;
    // Native _insertTitle calls setCopy, which deliberately omits GUID. The
    // generated temporary GUID is therefore not part of the title postimage.
    const bool needs_guid = !titlebook_copy && AchievementItemNeedsGuid(r);
    if (needs_guid ? guid.size() != 10u || !Nonzero(&guid[0], guid.size()) : !guid.empty()) return kUnsupported;
    Bytes value(sizeof(Inven_Item), 0u);
    // The canonical reset chain clears every option/tail byte. Normal equipment
    // rand(0) add_info is immediately replaced by achievement's explicit count.
    uint8_t category = 1u;
    if (r.stackable) {
        category = r.native_type == 1 ? 3u : r.native_type == 2 ? 10u : r.native_type == 8 ? 4u :
            r.native_type == 9 || r.native_type == 10 ? 7u : r.native_type == 20 ? 9u : 2u;
    } else if (r.native_type >= oldsrv::config::kEquipmentTypeArtifactRed &&
               r.native_type <= oldsrv::config::kEquipmentTypeArtifactGreen) category = 6u;
    value[offsetof(Inven_Item, item_category_)] = category;
    Put(value, offsetof(Inven_Item, item_id_), r.item_id, 4u); Put(value, offsetof(Inven_Item, add_info_), r.add_info, 4u);
    if (!r.stackable && r.attach_type == 3) value[offsetof(Inven_Item, seal_or_state_)] = 1u;
    if (r.stackable && r.attach_type == 7) value[offsetof(Inven_Item, item_attr_)] = static_cast<uint8_t>(r.trade_limit_count << 5u);
    uint32_t endurance = r.stackable ? 0u : static_cast<uint32_t>(r.maximum_endurance);
    if (r.stackable || r.period_after_unsealing == 0) {
        const int64_t expiration = r.usable_days ? static_cast<int64_t>(seconds) + static_cast<int64_t>(r.usable_days) * 86400 : r.expiration_time;
        if (expiration) {
            const int64_t days = (expiration - 1151683200LL) / 86400LL;
            if (expiration < 1151683200LL || expiration > 0x7fffffffLL || days < 0 || days > 65535) return kInvalid;
            endurance = static_cast<uint32_t>(days);
        }
    }
    Put(value, offsetof(Inven_Item, avatar_select_), endurance, 2u);
    if (needs_guid) std::copy(guid.begin(), guid.end(), value.begin() + offsetof(Inven_Item, globally_unique_id_));
    out = value; return kReady;
}


Result CaptureAchievementRule(CUser* user, const Identity& id, uint32_t achievement, AchievementRule& out) {
    Quest* quest = user && G_CDataManager() && achievement < 30000u ? G_CDataManager()->find_quest(achievement) : 0;
    if (!quest || !ValidIdentity(id) || id.member_id != static_cast<uint32_t>(user->get_acc_id()) ||
        id.character_no != static_cast<uint32_t>(user->getCurCharacNo()) || id.server_group != user->GetServerGroup() ||
        id.routing_user != user->GetUID() || id.session_increment != user->GetIncreID() || id.character_unique != user->get_unique_id()) return kIdentityMismatch;
    if (quest->quest_grade != 7 || quest->account_quest) return kUnsupported;
    AchievementRule rule; rule.achievement_id = achievement; rule.character_level = user->get_charac_level();
    if (quest->minimum_level < 0) return kInvalid;
    rule.minimum_level = quest->minimum_level;
    if (quest->get_init_achievement_trigger(rule.initial_progress[0], rule.initial_progress[1], rule.initial_progress[2]) != 1) return kInvalid;
    for (size_t i = 0u; i < quest->achievement_trigger_values.size(); ++i)
        if (i >= 3u || quest->achievement_trigger_values[i] < 0 || quest->achievement_trigger_values[i] > 65535) return kInvalid;
    const time_t seconds = GlobalData::s_systemTime_.getCurSec(); struct tm local = {};
    if (seconds <= 0 || seconds > 0x7fffffffLL || !localtime_r(&seconds, &local)) return kInvalid;
    rule.captured_seconds = seconds; rule.local_hour = local.tm_hour;
    char date[20] = {};
    if (std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", &local) != 19u) return kInvalid;
    rule.completion_time.assign(date, date + 19u);
    stTitleBookInfo* info = G_CDataManager()->get_title_book_info();
    if (!info) return kUnsupported;
    const int title = quest->get_title_reward(); rule.has_title = title != 0;
    if (rule.has_title) {
        Result result = CaptureItem(title, 1u, rule.title_item); if (result != kReady) return result;
        bool found = false;
        for (std::map<int, std::vector<stTitleElement> >::const_iterator c = info->title_collections.begin(); c != info->title_collections.end() && !found; ++c)
            for (size_t slot = 0u; slot < c->second.size(); ++slot)
                if (std::find(c->second[slot].condition_values.begin(), c->second[slot].condition_values.end(), title) != c->second[slot].condition_values.end()) {
                    rule.title_category = c->first; rule.title_slot = slot; found = true; break;
                }
        unsigned bank = 0u, slot = 0u;
        if (!found || !ResolveAchievementTitleSlot(rule.title_category, rule.title_slot, bank, slot) || rule.title_item.stackable) return kUnsupported;
    }
    if (quest->postal_reward.first_dword) {
        rule.personal.present = true;
        Result result = CaptureItem(quest->postal_reward.first_dword, quest->postal_reward.second_dword, rule.personal.item);
        if (result != kReady) return result;
        rule.personal.title = quest->postal_reward.first_string; rule.personal.text = quest->postal_reward.second_string;
    }
    // The normal no-title path leaves category=0,slot=0 and still checks that
    // section. Preserve it, including the old inclusive lookup boundary.
    for (size_t i = 0u; i < info->sections.size(); ++i) {
        const stTitleSection& section = info->sections[i];
        if (section.category == rule.title_category && section.start_slot <= rule.title_slot && section.end_slot >= rule.title_slot) {
            rule.has_section = true; rule.section_index = i; rule.section_category = section.category;
            rule.section_start = section.start_slot; rule.section_end = section.end_slot;
            std::map<int, std::vector<stTitleElement> >::const_iterator c = info->title_collections.find(section.category);
            if (c == info->title_collections.end() || section.start_slot < 0 || section.end_slot <= section.start_slot ||
                static_cast<size_t>(section.end_slot) > c->second.size()) return kUnsupported;
            for (int slot = section.start_slot; slot < section.end_slot; ++slot) {
                const stTitleElement& element = c->second[slot];
                if (element.title_index != -1 && element.condition_type != -1) {
                    if (element.condition_type <= 0 || element.condition_type >= 30000) return kInvalid;
                    rule.section_achievements.push_back(element.condition_type);
                }
            }
            for (size_t n = 0u; n < section.rewards.size(); ++n) if (section.rewards[n] && section.rewards[n]->reward_kind == 3) {
                const stRewardPostal& postal = *static_cast<const stRewardPostal*>(section.rewards[n]);
                rule.chapter.present = true;
                Result result = CaptureItem(postal.first_dword, postal.second_dword, rule.chapter.item);
                if (result != kReady) return result;
                rule.chapter.title = postal.mail_title; rule.chapter.text = postal.mail_text; break;
            }
            break;
        }
    }
    out = rule; return kReady;
}


Result QuoteTitleTask(CUser* user, uint16_t id, gm_quest_reward::BasicQuote& out) {
    Quest* quest = user && G_CDataManager() ? G_CDataManager()->find_quest(id) : 0;
    if (!quest || quest->reward_type != 24 || quest->quest_grade == 7 || quest->account_quest) return kUnsupported;
    if (!gm_quest_reward::QuoteBasic(user, id, &out) || out.experience < 0 || out.gold < 0 ||
        out.quest_points < 0 || out.quest_pieces < 0) return kInvalid;
    // Native type24 has no inventory reward body. Basic EXP/QP/piece remain
    // normal owners; title insertion belongs to a distinct grade7 entitlement.
    return kReady;
}


bool DescribeAchievementDomain(uint16_t domain, const char*& table, unsigned& handle, std::vector<std::string>& columns) {
    columns.clear(); handle = 2u;
    if (domain == kTitleBookDomain) {
        table = "charac_titlebook"; const char* names[] = {"general_section", "specific_section", "despair", "event"};
        for (unsigned i = 0u; i < 4u; ++i) columns.push_back(names[i]); return true;
    }
    if (domain == kAchievementDomain) { table = "charac_achievement"; columns.push_back("achievement"); columns.push_back("last_update_time"); return true; }
    return false;
}


Result ValidateAchievementSnapshotRow(uint16_t domain, const std::vector<Cell>& cells) {
    const size_t count = domain == kTitleBookDomain ? 5u : domain == kAchievementDomain ? 3u : 0u;
    if (!count || cells.size() != count || cells[0].kind != kUnsigned || cells[0].number > 1u || !cells[0].binary.empty()) return kInvalid;
    if (!cells[0].number) {
        for (size_t i = 1u; i < count; ++i) if (cells[i].kind != kNull || cells[i].number || !cells[i].binary.empty()) return kInvalid;
        return kReady;
    }
    Bytes raw;
    if (domain == kTitleBookDomain) {
        for (unsigned i = 0u; i < 4u; ++i) if (!Inflate(cells[i + 1u], kBankBytes[i], raw)) return kInvalid;
    } else {
        std::map<uint32_t, Bytes> records;
        if (!Inflate(cells[1], 6144u, raw) || !Records(raw, records) || cells[2].kind != kBinary || cells[2].number || !Date(cells[2].binary)) return kInvalid;
    }
    return kReady;
}


Result ValidateAchievementDomain(const DomainIntent& domain) {
    if (ValidateAchievementSnapshotRow(domain.domain, domain.expected) != kReady ||
        ValidateAchievementSnapshotRow(domain.domain, domain.desired) != kReady || !domain.desired[0].number) return kInvalid;
    return kReady;
}


Result ProjectAchievement(const Identity& id, const AchievementSnapshot& snapshot, const AchievementRule& rule,
                          const std::vector<AchievementGuidReservation>& guids, AchievementProjection& out) {
    if (!ValidIdentity(id) || !rule.achievement_id || rule.achievement_id >= 30000u || !rule.captured_seconds ||
        rule.character_level < 1u || rule.character_level > 85u || rule.minimum_level > 85u || rule.local_hour > 23u ||
        !Date(rule.completion_time) || guids.size() > 3u || rule.section_achievements.size() > 512u ||
        ValidateAchievementSnapshotRow(kTitleBookDomain, snapshot.title) != kReady ||
        ValidateAchievementSnapshotRow(kAchievementDomain, snapshot.achievement) != kReady) return kInvalid;
    if (rule.character_level < rule.minimum_level || ((rule.achievement_id == 6531u || rule.achievement_id == 6539u) && rule.character_level <= 69u) ||
        (rule.achievement_id == 6596u && rule.local_hour <= 20u)) return kUnsupported;
    if (rule.chapter.present && !rule.has_section) return kInvalid;
    if (rule.has_section && (rule.section_category < 0 || rule.section_category >= 5 || rule.section_start < 0 ||
        rule.section_end <= rule.section_start)) return kInvalid;
    for (size_t i = 0u; i < rule.section_achievements.size(); ++i)
        if (!rule.section_achievements[i] || rule.section_achievements[i] >= 30000u) return kInvalid;
    std::set<std::string> guid_keys;
    for (size_t i = 0u; i < guids.size(); ++i) if (!guid_keys.insert(std::string(reinterpret_cast<const char*>(guids[i].business_key.bytes), 32u)).second) return kInvalid;
    Bytes raw(6144u, 0u);
    if (snapshot.achievement[0].number && !Inflate(snapshot.achievement[1], 6144u, raw)) return kInvalid;
    std::map<uint32_t, Bytes> records;
    if (!Records(raw, records)) return kInvalid;
    if (Complete(records, rule.achievement_id)) return kHistoricalUnconfirmed;
    const bool old_chapter_complete = rule.has_section && SectionComplete(records, rule);
    if (!records.count(rule.achievement_id) && records.size() == 512u) return kUnsupported;
    Bytes record = records.count(rule.achievement_id) ? records[rule.achievement_id] : Bytes(sizeof(stAchievement), 0u);
    Put(record, 0u, rule.achievement_id, 4u);
    std::fill(record.begin() + 4u, record.begin() + 10u, 0u); // fourth progress remains byte-exact
    records[rule.achievement_id] = record; raw.assign(6144u, 0u); unsigned offset = 0u;
    for (std::map<uint32_t, Bytes>::const_iterator it = records.begin(); it != records.end(); ++it, offset += sizeof(stAchievement))
        std::copy(it->second.begin(), it->second.end(), raw.begin() + offset);
    AchievementProjection result;
    result.achievement.domain = kAchievementDomain; result.achievement.expected = snapshot.achievement;
    result.achievement.desired.push_back(Cell::Unsigned(1u)); Cell zip;
    if (!Deflate(raw, zip)) return kInvalid;
    result.achievement.desired.push_back(zip); result.achievement.desired.push_back(Cell::Binary(rule.completion_time));
    result.title.domain = kTitleBookDomain; result.title.expected = snapshot.title;
    result.title.desired.push_back(Cell::Unsigned(1u)); Bytes banks[4];
    for (unsigned bank = 0u; bank < 4u; ++bank) {
        banks[bank].assign(kBankBytes[bank], 0u);
        if (snapshot.title[0].number && !Inflate(snapshot.title[bank + 1u], kBankBytes[bank], banks[bank])) return kInvalid;
    }
    if (rule.has_title) {
        unsigned bank = 0u, slot = 0u; Digest key;
        if (rule.title_item.stackable || rule.title_item.add_info != 1 ||
            !ResolveAchievementTitleSlot(rule.title_category, rule.title_slot, bank, slot) ||
            !AchievementBusinessKey(id, kAchievementTitleIdentity, rule.achievement_id, -1, -1, -1, key)) return kInvalid;
        const size_t item_offset = slot * sizeof(Inven_Item);
        const uint32_t existing = Read32(banks[bank], item_offset + offsetof(Inven_Item, item_id_));
        // A shared slot may contain an alternative title with unique options.
        // Never silently overwrite or mail a substitute title instance.
        if (existing && existing != rule.title_item.item_id) return kConflict;
        if (!existing) {
            Bytes item; Result status = ProjectAchievementItem(rule.title_item, rule.captured_seconds, Bytes(), item, true);
            if (status != kReady) return status;
            if (rule.title_category == 4 && item[offsetof(Inven_Item, seal_or_state_)]) return kUnsupported;
            const size_t guid_offset = offsetof(Inven_Item, globally_unique_id_);
            std::copy(banks[bank].begin() + item_offset + guid_offset,
                banks[bank].begin() + item_offset + guid_offset + 10u, item.begin() + guid_offset);
            std::copy(item.begin(), item.end(), banks[bank].begin() + item_offset);
        }
    }
    for (unsigned bank = 0u; bank < 4u; ++bank) {
        if (!Deflate(banks[bank], zip)) return kInvalid;
        // Preserve the original compressed representation if that bank is
        // unchanged; full physical postimages still compare every byte.
        Bytes before;
        if (snapshot.title[0].number && Inflate(snapshot.title[bank + 1u], kBankBytes[bank], before) && before == banks[bank])
            result.title.desired.push_back(snapshot.title[bank + 1u]);
        else result.title.desired.push_back(zip);
    }
    EffectIntent manifest; manifest.kind = kAchievementManifest;
    if (!AchievementBusinessKey(id, manifest.kind, rule.achievement_id, -1, -1, -1, manifest.business_key) ||
        !EncodeManifest(rule, guids, manifest.owner_projection) || !Hash(manifest.owner_projection, manifest.owner_projection_hash)) return kInvalid;
    Number(manifest.payload, kManifestMagic, 4u); Number(manifest.payload, 1u, 2u); Number(manifest.payload, rule.achievement_id, 4u);
    Raw(manifest.payload, manifest.owner_projection_hash.bytes, 32u);
    if (!Hash(manifest.payload, manifest.payload_hash)) return kInvalid;
    result.effects.push_back(manifest);
    if (rule.personal.present) {
        EffectIntent effect; const Result status = PostalEffect(id, rule, kAchievementPersonalMail, rule.personal, guids, effect);
        if (status != kReady) return status;
        result.effects.push_back(effect);
    }
    if (rule.chapter.present && SectionComplete(records, rule)) {
        if (old_chapter_complete) result.chapter_historical_skipped = true;
        else {
            EffectIntent effect; const Result status = PostalEffect(id, rule, kAchievementChapterMail, rule.chapter, guids, effect);
            if (status != kReady) return status;
            result.effects.push_back(effect);
        }
    }
    out = result; return kReady;
}


bool DecodeAchievementManifest(const EffectIntent& effect, AchievementRule& rule, std::vector<AchievementGuidReservation>& guids) {
    if (effect.kind != kAchievementManifest || effect.payload.size() != 42u) return false;
    Digest hash;
    if (!Hash(effect.payload, hash) || hash != effect.payload_hash || !Hash(effect.owner_projection, hash) || hash != effect.owner_projection_hash) return false;
    Reader summary(effect.payload);
    if (summary.Read(4u) != kManifestMagic || summary.Read(2u) != 1u) return false;
    const uint32_t id = summary.Read(4u); Digest bound;
    if (!summary.RawRead(bound.bytes, 32u) || !summary.Done() || bound != hash) return false;
    Reader in(effect.owner_projection); AchievementRule r;
    if (in.Read(4u) != kManifestMagic || in.Read(2u) != 1u) return false;
    r.achievement_id = in.Read(4u); r.character_level = in.Read(4u); r.minimum_level = in.Read(4u);
    r.captured_seconds = in.Read(4u); r.local_hour = in.Read(1u);
    for (unsigned i = 0u; i < 3u; ++i) r.initial_progress[i] = in.Read(2u);
    if (!in.BlobRead(r.completion_time, 19u)) return false;
    uint64_t flag = in.Read(1u); if (flag > 1u) return false; r.has_title = flag == 1u;
    r.title_category = static_cast<int32_t>(in.Read(4u)); r.title_slot = static_cast<int32_t>(in.Read(4u));
    if (!DecodeItem(in, r.title_item) || !DecodePostal(in, r.personal)) return false;
    flag = in.Read(1u); if (flag > 1u) return false; r.has_section = flag == 1u;
    r.section_index = in.Read(4u); r.section_category = static_cast<int32_t>(in.Read(4u));
    r.section_start = static_cast<int32_t>(in.Read(4u)); r.section_end = static_cast<int32_t>(in.Read(4u));
    const uint32_t count = in.Read(4u); if (count > 512u) return false;
    for (uint32_t i = 0u; i < count; ++i) r.section_achievements.push_back(in.Read(4u));
    if (!DecodePostal(in, r.chapter)) return false;
    const uint32_t identities = in.Read(4u); if (identities > 3u) return false;
    std::vector<AchievementGuidReservation> values(identities);
    for (uint32_t i = 0u; i < identities; ++i)
        if (!in.RawRead(values[i].business_key.bytes, 32u) || !in.BlobRead(values[i].guid, 10u) || !in.RawRead(values[i].durable_proof.bytes, 32u)) return false;
    Bytes canonical;
    if (!in.Done() || r.achievement_id != id || !EncodeManifest(r, values, canonical) || canonical != effect.owner_projection) return false;
    rule = r; guids = values; return true;
}


bool DecodeAchievementMail(const Identity& id, const EffectIntent& effect, uint32_t& achievement,
                          int& category, int& start, int& end, Bytes& request, uint8_t token[16]) {
    if ((effect.kind != kAchievementPersonalMail && effect.kind != kAchievementChapterMail) || effect.payload.size() != 56u ||
        effect.owner_projection.size() != sizeof(SIG_MAILBOX_SEND_NEW_MAIL::Request)) return false;
    Digest hash;
    if (!Hash(effect.payload, hash) || hash != effect.payload_hash || !Hash(effect.owner_projection, hash) || hash != effect.owner_projection_hash) return false;
    Reader in(effect.payload);
    if (in.Read(4u) != kMailMagic || in.Read(2u) != 1u || in.Read(2u) != effect.kind) return false;
    const uint32_t node = in.Read(4u); const int c = static_cast<int32_t>(in.Read(4u));
    const int first = static_cast<int32_t>(in.Read(4u)); const int last = static_cast<int32_t>(in.Read(4u)); Digest bound, key;
    if (!in.RawRead(bound.bytes, 32u) || !in.Done() || bound != hash ||
        !AchievementBusinessKey(id, effect.kind, node, c, first, last, key) || key != effect.business_key ||
        (effect.kind == kAchievementPersonalMail && (c != -1 || first != -1 || last != -1))) return false;
    SIG_MAILBOX_SEND_NEW_MAIL::Request mail;
    std::memcpy(&mail, &effect.owner_projection[0], sizeof(mail));
    if (mail.receiver_charac_no <= 0 || static_cast<uint32_t>(mail.receiver_charac_no) != id.character_no || mail.server_group != id.server_group ||
        mail.gold || !mail.item_id || !mail.add_info || mail.add_info > 0x7fffffffu || mail.avatar_flag || mail.creature_flag || mail.db_work ||
        mail.unlimit_flag || mail.sender_charac_no || mail.occ_time || mail.old_letter_id || mail.letter_text_length > 255u ||
        !std::memchr(mail.sender_charac_name, 0, sizeof(mail.sender_charac_name))) return false;
    Bytes token_bytes; const char tag[] = "CN12-GM-ACHIEVEMENT-MAIL-V1";
    Raw(token_bytes, tag, sizeof(tag) - 1u); Raw(token_bytes, effect.business_key.bytes, 32u); Raw(token_bytes, hash.bytes, 32u);
    Digest token_hash;
    if (!Hash(token_bytes, token_hash)) return false;
    std::memcpy(token, token_hash.bytes, 16u); achievement = node; category = c; start = first; end = last;
    request = effect.owner_projection; return true;
}


Result AttachAchievement(Intent& intent, const AchievementRule& rule, const std::vector<AchievementGuidReservation>& guids,
                         const AchievementProjection& projection) {
    if (intent.node_id != rule.achievement_id || intent.node_kind != 2u || intent.scope != 1u || !intent.period.empty() ||
        !intent.domains.empty() || !intent.effects.empty() || !intent.mails.empty() || !Nonzero(intent.rule_hash.bytes, 32u)) return kInvalid;
    AchievementSnapshot snapshot; snapshot.title = projection.title.expected; snapshot.achievement = projection.achievement.expected;
    AchievementProjection verified;
    const Result status = ProjectAchievement(intent.accepted_identity, snapshot, rule, guids, verified);
    if (status != kReady) return status;
    if (verified.title.desired != projection.title.desired || verified.achievement.desired != projection.achievement.desired ||
        verified.effects.size() != projection.effects.size()) return kInvalid;
    for (size_t i = 0u; i < verified.effects.size(); ++i) if (!EqualEffect(verified.effects[i], projection.effects[i])) return kInvalid;
    Intent value = intent; value.encoding_version = 2u; value.domains.push_back(verified.title); value.domains.push_back(verified.achievement);
    value.effects = verified.effects; value.required_effects = kTitleAndAchievement | kOtherNormalTail;
    if (verified.effects.size() > 1u) value.required_effects |= kMailedItemsAndGold;
    value.covered_effects = value.required_effects; value.normal_tail_audited = true; value.explicit_choices_validated = true;
    // The immutable web job's GLOBAL policy hash is not this node's captured
    // level/time/prototype manifest. Keep both distinct: manifest219 seals its
    // own complete projection hash and is independently replay-validated.
    if (!ValidateAchievementIntent(value)) return kInvalid;
    intent = value; return kReady; // generic frozen owner remains disabled until its explicit integration
}


bool ValidateAchievementIntent(const Intent& intent) {
    if (intent.encoding_version == 3u)
        return intent.node_kind == 2u && intent.scope == 1u && ValidateCompletionOnlyIntent(intent);
    if (!ValidIdentity(intent.accepted_identity) || intent.encoding_version != 2u || intent.node_kind != 2u || intent.scope != 1u ||
        !intent.period.empty() || intent.domains.size() != 2u || !intent.mails.empty() || intent.effects.empty() || intent.effects.size() > 3u ||
        !intent.normal_tail_audited || !intent.explicit_choices_validated || intent.effects[0].kind != kAchievementManifest ||
        intent.domains[0].domain != kTitleBookDomain || intent.domains[1].domain != kAchievementDomain) return false;
    Digest key;
    if (!EntitlementKey(intent.accepted_identity, 1u, 2u, intent.node_id, "", key) || key != intent.entitlement_key ||
        !AchievementBusinessKey(intent.accepted_identity, kAchievementManifest, intent.node_id, -1, -1, -1, key) || key != intent.effects[0].business_key ||
        !Nonzero(intent.rule_hash.bytes, 32u)) return false;
    AchievementRule rule; std::vector<AchievementGuidReservation> guids;
    if (!DecodeAchievementManifest(intent.effects[0], rule, guids) || rule.achievement_id != intent.node_id) return false;
    AchievementSnapshot snapshot; snapshot.title = intent.domains[0].expected; snapshot.achievement = intent.domains[1].expected;
    AchievementProjection projected;
    if (ProjectAchievement(intent.accepted_identity, snapshot, rule, guids, projected) != kReady ||
        projected.title.desired != intent.domains[0].desired || projected.achievement.desired != intent.domains[1].desired ||
        projected.effects.size() != intent.effects.size()) return false;
    for (size_t i = 0u; i < intent.effects.size(); ++i) if (!EqualEffect(projected.effects[i], intent.effects[i])) return false;
    const uint32_t required = kTitleAndAchievement | kOtherNormalTail | (intent.effects.size() > 1u ? static_cast<uint32_t>(kMailedItemsAndGold) : 0u);
    return intent.required_effects == required && intent.covered_effects == required;
}

}  // namespace gm_reward_owner
