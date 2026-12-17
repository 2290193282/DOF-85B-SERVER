#include "old_game/progression/quest/gm_reward_owner/exp_projector.h"

#include "common/config.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_lifecycle.h"
#include "common/types/compressed_blob.h"
#include "core/config/env/environment.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/character_growth_tables.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/progression/skill/skill_runtime.h"
#include "old_data/PVF/skill/skill_script.h"
#include "old_game/world/region/game_world.h"

#include <climits>
#include <cstring>
#include <limits>
#include <set>

namespace gm_reward_owner {
namespace {

const char* const kInfo[] = {"lev","grow_type","maxHP","maxMP","phy_attack","phy_defense","mag_attack","mag_defense",
    "inven_weight","hp_regen","mp_regen","move_speed","attack_speed","cast_speed","hit_recovery","jump","charac_weight",
    "element_resist","spec_property","max_premium_fatigue","guild_right","expert_job","skill_tree_index","event_charac_level"};
const char* const kStat[] = {"village","exp","HP","fatigue","premium_fatigue","last_play_time","used_fatigue","tutorial_flag",
    "trade_gold_total","trade_gold_total_billion","trade_gold_daily","help_abuse_ratio","help_abuse_exp","chaos_point","chaos_exp",
    "chaos_mode_count","chaos_kill_count","chaos_die_count","chaos_die_time","assault_count","luck_point","dungeon_play_count",
    "chaos_kill_time","expert_job_exp","open_flag","fatigue_battery_charging","escalade_tutorial_flag","power_war_point",
    "village_prev","power_war_assault_count","power_war_assault_victory_count","last_play_time_powerwar","fatigue_grownup_buff",
    "emotion","add_slot_flag","member_dungeon_flag","member_bonus_fatigue","last_play_dungeon_index","add_equipslot_flag",
    "channel_equipslot_switch","expand_equipslot_switch","visible_flags","growth_power_reward","chaos_respon_time"};
const char* const kSkill[] = {"remain_sp","remain_sp_2nd","remain_sfp_1st","remain_sfp_2nd","script_version",
    "skill_slot","skill_slot_2nd","skill_command"};

bool RawSkill(const Cell& cell, unsigned size, Bytes& raw) {
    if (cell.kind != kBinary || cell.binary.size() < 4u) return false;
    raw.resize(size); unsigned actual = size;
    return uncompress_zip(reinterpret_cast<char*>(&raw[0]), actual,
        reinterpret_cast<const char*>(&cell.binary[0]), cell.binary.size()) == 1 && actual == size;
}


bool Compressed(const Bytes& raw, Cell& cell) {
    if (raw.empty()) return false;
    Bytes bytes(raw.size() + raw.size() / 5u + 12u); unsigned size = bytes.size();
    if (compress_zip(reinterpret_cast<char*>(&bytes[0]), size,
            reinterpret_cast<const char*>(&raw[0]), raw.size()) != 1 || !size || size > bytes.size()) return false;
    bytes.resize(size); cell = Cell::Binary(bytes); return true;
}


bool AddUnsigned(Cell& cell, uint64_t delta, uint64_t maximum) {
    if (cell.kind != kUnsigned || cell.number > maximum || delta > maximum - cell.number) return false;
    cell.number += delta; return true;
}


bool AddSigned(Cell& cell, int64_t delta, int64_t minimum, int64_t maximum) {
    if (cell.kind != kSigned) return false;
    const int64_t before = static_cast<int64_t>(cell.number);
    if (before < minimum || before > maximum || delta > maximum - before || delta < minimum - before) return false;
    cell = Cell::Signed(before + delta); return true;
}


bool AddBlobStat(Cell& cell, const uint16_t* delta, unsigned count) {
    if (cell.kind != kBinary || cell.binary.size() != count * 2u) return false;
    for (unsigned i = 0; i < count; ++i) {
        uint16_t before = 0u; std::memcpy(&before, &cell.binary[i * 2u], 2u);
        // These two PVF source arrays are signed int16 values copied into
        // native unsigned storage. Interpret their signed growth delta.
        const int64_t after = static_cast<int64_t>(before) + static_cast<int16_t>(delta[i]);
        if (after < 0 || after > 65535) return false;
        const uint16_t value = static_cast<uint16_t>(after); std::memcpy(&cell.binary[i * 2u], &value, 2u);
    }
    return true;
}


bool AddGrowth(std::vector<Cell>& row, const SIG_SAVE_CHARAC_ADDITIONAL_INFO& g) {
    return AddUnsigned(row[2], g.max_hp, 65535u) && AddUnsigned(row[3], g.max_mp, 65535u) &&
        AddUnsigned(row[4], g.physical_attack, 65535u) && AddUnsigned(row[5], g.physical_defense, 65535u) &&
        AddUnsigned(row[6], g.magical_attack, 65535u) && AddUnsigned(row[7], g.magical_defense, 65535u) &&
        AddSigned(row[8], g.inventory_weight, INT_MIN, INT_MAX) && AddSigned(row[9], g.hp_regen_speed, -32768, 32767) &&
        AddSigned(row[10], g.mp_regen_speed, -32768, 32767) && AddUnsigned(row[11], g.move_speed, 65535u) &&
        AddUnsigned(row[12], g.attack_speed, 65535u) && AddUnsigned(row[13], g.cast_speed, 65535u) &&
        AddSigned(row[14], g.hit_recovery, -32768, 32767) && AddSigned(row[15], g.jump_power, -32768, 32767) &&
        AddSigned(row[16], g.character_weight, INT_MIN, INT_MAX) && AddBlobStat(row[17], g.element_resist, 4u) &&
        AddBlobStat(row[18], g.spec_property, 17u);
}


void Number(Bytes& bytes, uint64_t value, unsigned count) {
    for (unsigned i = 0; i < count; ++i) bytes.push_back(static_cast<uint8_t>(value >> (i * 8u)));
}


uint64_t ReadNumber(const Bytes& bytes, size_t offset, unsigned count) {
    uint64_t value = 0u;
    for (unsigned i = 0; i < count; ++i) value |= static_cast<uint64_t>(bytes[offset + i]) << (i * 8u);
    return value;
}


bool AddEffect(Intent& intent, uint16_t kind, const ExpProjection& projection, uint32_t level, bool lifetime) {
    EffectIntent effect; effect.kind = kind;
    if (!EffectBusinessKey(intent, kind, level, lifetime, effect.business_key)) return false;
    Number(effect.payload, 0x31505845u, 4u); Number(effect.payload, kind, 2u); Number(effect.payload, level, 2u);
    Number(effect.payload, lifetime ? level : projection.before_level, 2u); Number(effect.payload, lifetime ? level : projection.after_level, 2u);
    Number(effect.payload, lifetime ? 0u : projection.effective_experience, 4u); Number(effect.payload, lifetime ? 0u : projection.gained_sp, 4u);
    Number(effect.payload, lifetime ? 0u : projection.gained_sfp, 4u); Number(effect.payload, lifetime ? 0u : projection.cap_experience, 8u);
    Number(effect.payload, intent.accepted_identity.authenticated_uid, 8u); Number(effect.payload, intent.accepted_identity.member_id, 4u);
    Number(effect.payload, intent.accepted_identity.character_no, 4u); Number(effect.payload, intent.accepted_identity.server_group, 4u);
    if (!Hash(effect.payload, effect.payload_hash)) return false;
    intent.effects.push_back(effect); return true;
}

}  // namespace

ExpRules::ExpRules() : server_type(0u), preserve_crossing_cap_experience(true), automatic_projection_level(0u) {
    std::memset(cumulative, 0, sizeof(cumulative)); std::memset(sp_at_level, 0, sizeof(sp_at_level));
    std::memset(&growth, 0, sizeof(growth));
}


ExpSnapshot::ExpSnapshot() : info(), stat(), skill(), skill_domain(kOrdinarySkill) {}


ExpProjection::ExpProjection() : domains(), before_level(0u), after_level(0u), effective_experience(0u), gained_sp(0u),
    gained_sfp(0u), cap_experience(0u), crossed_levels() {}


bool DescribeExpDomain(uint16_t domain, const char*& table, unsigned& handle, std::vector<std::string>& columns) {
    columns.clear(); handle = 2u;
    const char* const* names = 0; unsigned count = 0;
    if (domain == kCharacterInfo) { table = "charac_info"; names = kInfo; count = 24u; }
    else if (domain == kCharacterStat) { table = "charac_stat"; names = kStat; count = 44u; }
    else if (domain == kOrdinarySkill || domain == kFairPvpSkill) {
        table = domain == kOrdinarySkill ? "skill" : "skill_fair_pvp"; handle = 3u; names = kSkill; count = 8u;
    } else return false;
    for (unsigned i = 0; i < count; ++i) columns.push_back(names[i]);
    return true;
}


uint8_t ExpCellKind(uint16_t domain, size_t column) {
    if (domain == kCharacterInfo) {
        if (column == 17u || column == 18u) return kBinary;
        return column == 0u || column == 1u || column == 8u || column == 9u || column == 10u ||
            column == 14u || column == 15u || column == 16u || column == 19u || column == 20u ||
            column == 22u || column == 23u ? kSigned : kUnsigned;
    }
    if (domain == kCharacterStat) {
        if (column == 5u || column == 18u || column == 22u || column == 26u || column == 31u || column == 43u) return kBinary;
        return column == 0u || column == 1u || column == 3u || column == 4u || column == 6u || column == 7u ||
            column == 11u || column == 12u || column == 20u || column == 23u || column == 24u || column == 25u ||
            column == 28u || column == 38u || column == 39u || column == 40u || column == 42u ? kSigned : kUnsigned;
    }
    return column >= 5u ? kBinary : column == 4u ? kSigned : kUnsigned;
}


Result ValidateExpDomain(const DomainIntent& row) {
    const char* table = 0; unsigned handle = 0; std::vector<std::string> columns;
    if (!DescribeExpDomain(row.domain, table, handle, columns)) return kInvalid;
    if (row.expected.size() != columns.size() || row.desired.size() != columns.size()) return kInvalid;
    for (size_t i = 0; i < columns.size(); ++i) {
        const uint8_t kind = ExpCellKind(row.domain, i);
        const bool optional_commands = (row.domain == kOrdinarySkill || row.domain == kFairPvpSkill) && i == 7u;
        if (optional_commands && row.expected[i].kind == kNull && row.desired[i].kind == kNull) {
            if (row.expected[i].number || row.desired[i].number || !row.expected[i].binary.empty() || !row.desired[i].binary.empty()) return kInvalid;
            continue;
        }
        const Cell* cells[] = {&row.expected[i], &row.desired[i]};
        for (unsigned j = 0; j < 2u; ++j) {
            const Cell& cell = *cells[j];
            if (cell.kind != kind || (kind != kBinary && !cell.binary.empty())) return kInvalid;
            if (kind == kUnsigned && cell.number > 0xffffffffu) return kInvalid;
            if (kind == kSigned && (static_cast<int64_t>(cell.number) < INT_MIN || static_cast<int64_t>(cell.number) > INT_MAX)) return kInvalid;
            if (kind == kBinary && (cell.number || cell.binary.size() > 65535u)) return kInvalid;
            if (row.domain == kCharacterInfo && kind == kBinary && cell.binary.size() != (i == 17u ? 8u : 34u)) return kInvalid;
            if (row.domain == kCharacterStat && kind == kBinary && i != 26u && cell.binary.size() != 19u) return kInvalid;
            if ((row.domain == kOrdinarySkill || row.domain == kFairPvpSkill) && i < 4u && cell.number > INT_MAX) return kInvalid;
            if ((row.domain == kOrdinarySkill || row.domain == kFairPvpSkill) && i == 4u &&
                (static_cast<int64_t>(cell.number) < -128 || static_cast<int64_t>(cell.number) > 127)) return kInvalid;
            if ((row.domain == kOrdinarySkill || row.domain == kFairPvpSkill) && i >= 5u && i != 7u) {
                Bytes raw; if (!RawSkill(cell, 408u, raw)) return kInvalid;
            }
        }
        if (optional_commands && !(row.expected[i] == row.desired[i])) return kInvalid;
    }
    if (row.domain == kCharacterInfo && (static_cast<int64_t>(row.desired[0].number) < 1 || row.desired[0].number > 85u)) return kInvalid;
    return kReady;
}


Result ProjectExperience(const ExpSnapshot& snapshot, const ExpRules& rules, uint64_t earned, ExpProjection& output) {
    ExpProjection projection; DomainIntent info, stat, skill;
    info.domain = kCharacterInfo; info.expected = snapshot.info; info.desired = snapshot.info;
    stat.domain = kCharacterStat; stat.expected = snapshot.stat; stat.desired = snapshot.stat;
    skill.domain = snapshot.skill_domain; skill.expected = snapshot.skill; skill.desired = snapshot.skill;
    if (ValidateExpDomain(info) != kReady || ValidateExpDomain(stat) != kReady || ValidateExpDomain(skill) != kReady || earned > INT_MAX) return kInvalid;
    const int64_t initial_level = static_cast<int64_t>(info.expected[0].number);
    const int64_t initial_exp = static_cast<int64_t>(stat.expected[1].number);
    if (initial_level < 1 || initial_level > 85 || initial_exp < 0 || initial_exp > INT_MAX) return kInvalid;
    for (unsigned i = 1u; i <= 85u; ++i) {
        if (rules.cumulative[i] < 0 || rules.sp_at_level[i] < 0 || (i > 1u && rules.cumulative[i] <= rules.cumulative[i - 1u])) return kInvalid;
    }
    uint32_t level = initial_level; uint64_t experience = initial_exp;
    if (experience < static_cast<uint32_t>(rules.cumulative[level]) ||
        (level < 85u && experience > static_cast<uint32_t>(rules.cumulative[level + 1u])) ||
        (level == 85u && experience < static_cast<uint32_t>(rules.cumulative[85]))) return kConflict;
    projection.before_level = level;
    projection.effective_experience = rules.server_type == 2u && level > 49u ? 0u : static_cast<uint32_t>(earned);
    uint64_t remaining = projection.effective_experience;
    while (remaining && level < 85u) {
        const uint64_t top = rules.cumulative[level + 1u]; const uint64_t needed = top - experience;
        if (remaining < needed) { experience += remaining; remaining = 0u; break; }
        remaining -= needed; experience = top; ++level;
        if (static_cast<uint64_t>(projection.gained_sp) + rules.sp_at_level[level] > INT_MAX) return kInvalid;
        projection.gained_sp += rules.sp_at_level[level]; if (level > 49u) ++projection.gained_sfp;
        if (!AddGrowth(info.desired, rules.growth)) return kInvalid;
        projection.crossed_levels.push_back(level);
    }
    if (remaining && initial_level < 85 && !rules.preserve_crossing_cap_experience) return kUnsupported;
    projection.cap_experience = remaining; projection.after_level = level;
    info.desired[0] = Cell::Signed(level); stat.desired[1] = Cell::Signed(experience);
    for (unsigned i = 0u; i < 4u; ++i) {
        const uint64_t delta = i < 2u ? projection.gained_sp : projection.gained_sfp;
        const uint64_t after = skill.desired[i].number + delta;
        skill.desired[i] = Cell::Unsigned(after > INT_MAX ? INT_MAX : after);
    }
    if (level != initial_level) {
        if (rules.automatic_projection_level != level || rules.automatic_tree[0].size() != 408u || rules.automatic_tree[1].size() != 408u ||
            !Compressed(rules.automatic_tree[0], skill.desired[5]) || !Compressed(rules.automatic_tree[1], skill.desired[6])) return kInvalid;
        if (stat.desired[2].number <= 99u) stat.desired[2] = Cell::Unsigned(100u);
        stat.desired[21] = Cell::Unsigned(0u);
        if (level == 85u) { stat.desired[32] = Cell::Unsigned(0u); stat.desired[25] = Cell::Signed(0); }
    }
    projection.domains.push_back(info); projection.domains.push_back(stat); projection.domains.push_back(skill);
    output = projection; return kReady;
}


Result CaptureExpRules(CUser* user, const ExpSnapshot& snapshot, uint64_t earned, ExpRules& output) {
    if (!user || !G_CDataManager() || !G_CEnvironment() || !G_GameWorld() || earned > INT_MAX || snapshot.info.size() != 24u || snapshot.stat.size() != 44u || snapshot.skill.size() != 8u ||
        snapshot.info[0].number != static_cast<uint32_t>(user->get_charac_level()) || snapshot.stat[1].number != static_cast<uint32_t>(user->get_charac_exp())) return kIdentityMismatch;
    if (snapshot.skill_domain != (G_GameWorld()->IsPvPSkilTreeChannel() ? kFairPvpSkill : kOrdinarySkill) ||
        static_cast<int64_t>(snapshot.info[1].number) != static_cast<int8_t>(user->getCurCharacGrowType())) return kIdentityMismatch;
    ExpRules rules; rules.server_type = G_CEnvironment()->get_server_type();
    for (unsigned i = 1u; i <= 85u; ++i) { rules.cumulative[i] = G_CDataManager()->get_level_exp(i); rules.sp_at_level[i] = G_CDataManager()->GetSpAtLevelUp(i); }
    const int job = user->get_charac_job(), first = user->getCurCharFirstGrowType(), second = user->getCurCharSecondGrowType();
    CCharacList* characters = G_CDataManager()->get_character_list();
    if (!characters || job < 0 || job >= oldsrv::config::kCharacterJobCount) return kInvalid;
    const _Additioal_info* growth = characters->characters_[job].get_growtype_stat(first, second);
    if (!growth) return kInvalid;
    std::memcpy(&rules.growth, growth, sizeof(rules.growth));
    Bytes expected_tree[2];
    if (!RawSkill(snapshot.skill[5], 408u, expected_tree[0]) || !RawSkill(snapshot.skill[6], 408u, expected_tree[1])) return kInvalid;
    SkillSlot* live = user->getCurCharacSkillR();
    if (!live || std::memcmp(&expected_tree[0][0], live->get_mastered_skill_tree(ENUM_SKILL_TREE_0), 408u) ||
        std::memcmp(&expected_tree[1][0], live->get_mastered_skill_tree(ENUM_SKILL_TREE_1), 408u)) return kConflict;
    const int points[] = {live->get_remain_sp_at_index(ENUM_SKILL_TREE_0), live->get_remain_sp_at_index(ENUM_SKILL_TREE_1),
        live->get_remain_sfp_at_index(ENUM_SKILL_TREE_SFP_0), live->get_remain_sfp_at_index(ENUM_SKILL_TREE_SFP_1)};
    for (unsigned i = 0; i < 4u; ++i) if (points[i] < 0 || snapshot.skill[i].number != static_cast<uint32_t>(points[i])) return kConflict;
    uint64_t remaining = rules.server_type == 2u && user->get_charac_level() > 49 ? 0u : earned;
    uint32_t target = user->get_charac_level(); uint64_t experience = user->get_charac_exp();
    while (remaining && target < 85u) {
        const int64_t top = rules.cumulative[target + 1u];
        if (top < 0 || static_cast<uint64_t>(top) < experience) return kInvalid;
        const uint64_t needed = top - experience;
        if (remaining < needed) break;
        remaining -= needed; experience = top; ++target;
    }
    SkillSlot shadow(*live); shadow.set_parent(user);
    if (target != static_cast<uint32_t>(user->get_charac_level()) && second >= 1) {
        std::vector<std::pair<int, int> > awakening;
        if (characters->characters_[job].get_give_skill_secondGrowtype(first, 1, awakening) != 1) return kInvalid;
        const int over = user->GetPremiumInfo()->getOverSkillLevel();
        for (size_t i = 0; i < awakening.size(); ++i) {
            CSkill* skill = G_CDataManager()->find_skill(job, awakening[i].first);
            FixedLevelSkillPolicy policy = {0, 0, false};
            if (!skill || !skill->is_active_skill() || !GetFixedLevelSkillPolicy(job, awakening[i].first, &policy)) continue;
            if (policy.apply_contract_skillmaster && over > INT_MAX - static_cast<int>(target)) return kInvalid;
            const int effective = target + (policy.apply_contract_skillmaster && over > 0 ? over : 0);
            const int level = skill->getFixedGiveLevel(effective, first, second, awakening[i].second, policy.interval_level, policy.add_level_per_interval);
            if (level < 0 || level > 127) return kInvalid;
            const ENUM_SKILL_TREE_KIND kinds[] = {ENUM_SKILL_TREE_0, ENUM_SKILL_TREE_1};
            for (unsigned tree = 0; tree < 2u; ++tree) {
                if (shadow.FindSkill(awakening[i].first, kinds[tree]) == level) continue;
                if (shadow.project_growtype_skill(job, awakening[i].first, level, kinds[tree]) < 0) return kInvalid;
            }
        }
    }
    rules.automatic_projection_level = target;
    for (unsigned i = 0; i < 2u; ++i) {
        const _Mastered_skill* raw = shadow.get_mastered_skill_tree(i ? ENUM_SKILL_TREE_1 : ENUM_SKILL_TREE_0);
        rules.automatic_tree[i].assign(reinterpret_cast<const uint8_t*>(raw), reinterpret_cast<const uint8_t*>(raw) + 408u);
    }
    ExpProjection verification; const Result result = ProjectExperience(snapshot, rules, earned, verification);
    if (result == kReady) output = rules;
    return result;
}


bool EffectBusinessKey(const Intent& intent, uint16_t kind, uint32_t level, bool lifetime, Digest& output) {
    Bytes bytes; const char prefix[] = "GM-EXP-EFFECT-V1";
    bytes.insert(bytes.end(), prefix, prefix + sizeof(prefix) - 1u);
    Number(bytes, intent.accepted_identity.server_group, 4u); Number(bytes, intent.accepted_identity.character_no, 4u);
    Number(bytes, kind, 2u); Number(bytes, level, 2u);
    if (!lifetime) bytes.insert(bytes.end(), intent.entitlement_key.bytes, intent.entitlement_key.bytes + 32u);
    return Hash(bytes, output);
}


bool ValidExpEffect(const EffectIntent& effect) {
    if (effect.kind != kExpGageCredit && effect.kind != kExpHades && effect.kind != kExpPlayStatistics &&
        !(effect.kind >= 100u && effect.kind <= 123u) && !(effect.kind >= 130u && effect.kind <= 141u)) return false;
    if (effect.payload.size() != 52u || ReadNumber(effect.payload, 0u, 4u) != 0x31505845u || ReadNumber(effect.payload, 4u, 2u) != effect.kind) return false;
    Digest hash; return Hash(effect.payload, hash) && hash == effect.payload_hash;
}


bool DecodeExpEffect(const EffectIntent& effect, ExpEffectPayload& output) {
    if (!ValidExpEffect(effect)) return false;
    std::memcpy(&output, &effect.payload[0], sizeof(output));
    return true;
}


bool BindEffectProjection(EffectIntent& effect, const Bytes& projection) {
    if (!ValidExpEffect(effect) || projection.empty() || projection.size() > 8192u || !Hash(projection, effect.owner_projection_hash)) return false;
    effect.owner_projection = projection; return true;
}


bool BindGageCompanion(EffectIntent& effect, uint32_t rate, uint32_t maximum, uint32_t item,
                       uint32_t count, uint64_t campaign, const std::string& sender, const std::string& message) {
    ExpEffectPayload payload;
    if (!DecodeExpEffect(effect, payload) || effect.kind != kExpGageCredit || !payload.cap_experience || payload.cap_experience > INT_MAX ||
        !rate || !maximum || !item || !count || !campaign || sender.size() > 29u || message.size() > 256u ||
        sender.find('\0') != std::string::npos || message.find('\0') != std::string::npos) return false;
    GmExpGageCompanion companion; std::memset(&companion, 0, sizeof(companion));
    companion.magic = 0x31434747u; companion.version = 1u; companion.policy = 1u;
    companion.raw_delta = payload.cap_experience; companion.rate = rate; companion.maximum = maximum;
    companion.item = item; companion.count = count; companion.campaign = campaign;
    std::memcpy(companion.source_token, effect.business_key.bytes, 16u);
    companion.sender_length = sender.size(); companion.message_length = message.size();
    std::memcpy(companion.sender, sender.data(), sender.size()); std::memcpy(companion.message, message.data(), message.size());
    Bytes rule; Number(rule, rate, 4u); Number(rule, maximum, 4u); Number(rule, item, 4u); Number(rule, count, 4u); Number(rule, campaign, 8u);
    Number(rule, sender.size(), 2u); rule.insert(rule.end(), sender.begin(), sender.end());
    Number(rule, message.size(), 2u); rule.insert(rule.end(), message.begin(), message.end()); Digest rule_hash;
    if (!Hash(rule, rule_hash)) return false;
    std::memcpy(companion.rule_sha256, rule_hash.bytes, 32u);
    Bytes bytes(sizeof(companion)); std::memcpy(&bytes[0], &companion, sizeof(companion));
    return BindEffectProjection(effect, bytes);
}


bool DecodeGageCompanion(const EffectIntent& effect, GmExpGageCompanion& output) {
    ExpEffectPayload payload; Digest hash;
    if (!DecodeExpEffect(effect, payload) || effect.kind != kExpGageCredit || effect.owner_projection.size() != sizeof(output) ||
        !Hash(effect.owner_projection, hash) || hash != effect.owner_projection_hash) return false;
    std::memcpy(&output, &effect.owner_projection[0], sizeof(output));
    if (output.magic != 0x31434747u || output.version != 1u || output.policy != 1u || !output.raw_delta || output.raw_delta > INT_MAX ||
        output.raw_delta != payload.cap_experience || !output.rate || !output.maximum || !output.item || !output.count || !output.campaign ||
        output.sender_length > 29u || output.message_length > 256u || std::memcmp(output.source_token, effect.business_key.bytes, 16u)) return false;
    EffectIntent canonical = effect;
    if (!BindGageCompanion(canonical, output.rate, output.maximum, output.item, output.count, output.campaign,
            std::string(output.sender, output.sender_length), std::string(output.message, output.message_length))) return false;
    return canonical.owner_projection == effect.owner_projection;
}


bool ValidExpEffectOwner(const Intent& intent, const EffectIntent& effect) {
    if (!ValidExpEffect(effect) || ReadNumber(effect.payload, 32u, 8u) != intent.accepted_identity.authenticated_uid ||
        ReadNumber(effect.payload, 40u, 4u) != intent.accepted_identity.member_id ||
        ReadNumber(effect.payload, 44u, 4u) != intent.accepted_identity.character_no ||
        ReadNumber(effect.payload, 48u, 4u) != static_cast<uint32_t>(intent.accepted_identity.server_group)) return false;
    const uint32_t level = ReadNumber(effect.payload, 6u, 2u);
    if (level > 85u) return false;
    Digest key;
    return EffectBusinessKey(intent, effect.kind, level, effect.kind == kLevelFirstReach81To85, key) && key == effect.business_key;
}


bool AttachExperience(Intent& intent, const ExpProjection& projection) {
    if (projection.domains.size() != 3u || projection.before_level < 1u || projection.after_level > 85u) return false;
    intent.encoding_version = 2u;
    intent.domains.insert(intent.domains.end(), projection.domains.begin(), projection.domains.end());
    intent.required_effects |= kExperienceAndLevel; intent.covered_effects |= kExperienceAndLevel;
    if (projection.effective_experience) {
        if (projection.before_level < 85u && !AddEffect(intent, kExpHades, projection, 0u, false)) return false;
        if (!AddEffect(intent, kExpPlayStatistics, projection, 0u, false)) return false;
    }
    if (projection.cap_experience && !AddEffect(intent, kExpGageCredit, projection, 85u, false)) return false;
    for (size_t i = 0; i < projection.crossed_levels.size(); ++i) {
        const uint32_t level = projection.crossed_levels[i];
        for (unsigned kind = 100u; kind <= 123u; ++kind) if (!AddEffect(intent, kind, projection, level, false)) return false;
        if (level >= 81u && !AddEffect(intent, kLevelFirstReach81To85, projection, level, true)) return false;
    }
    if (!projection.crossed_levels.empty()) for (unsigned kind = 130u; kind <= 140u; ++kind)
        if (!AddEffect(intent, kind, projection, projection.after_level, false)) return false;
    if (!intent.effects.empty()) { intent.required_effects |= kOtherNormalTail; intent.covered_effects |= kOtherNormalTail; }
    return true;
}

bool ValidateExperienceIntent(const Intent& intent) {
    const DomainIntent* info = 0; const DomainIntent* stat = 0;
    for (size_t i = 0; i < intent.domains.size(); ++i) {
        if (intent.domains[i].domain == kCharacterInfo) info = &intent.domains[i];
        if (intent.domains[i].domain == kCharacterStat) stat = &intent.domains[i];
    }
    if (!info || !stat || ValidateExpDomain(*info) != kReady || ValidateExpDomain(*stat) != kReady) return false;
    const uint32_t before = info->expected[0].number, after = info->desired[0].number;
    if (after < before || before < 1u || after > 85u) return false;
    std::set<std::pair<unsigned, unsigned> > actual, expected;
    uint32_t effective = 0u, gained_sp = 0u, gained_sfp = 0u; uint64_t cap = 0u; bool aggregate_seen = false;
    for (size_t i = 0; i < intent.effects.size(); ++i) {
        ExpEffectPayload payload;
        if (!DecodeExpEffect(intent.effects[i], payload) || !ValidExpEffectOwner(intent, intent.effects[i]) ||
            !actual.insert(std::make_pair(payload.kind, payload.level)).second) return false;
        if (payload.kind != kLevelFirstReach81To85) {
            if (payload.before_level != before || payload.after_level != after) return false;
            if (!aggregate_seen) {
                effective = payload.effective_experience; cap = payload.cap_experience; gained_sp = payload.gained_sp;
                gained_sfp = payload.gained_sfp; aggregate_seen = true;
            }
            if (payload.effective_experience != effective || payload.cap_experience != cap ||
                payload.gained_sp != gained_sp || payload.gained_sfp != gained_sfp) return false;
        }
    }
    if (effective > INT_MAX || cap > effective) return false;
    const DomainIntent* skill = 0;
    for (size_t i = 0; i < intent.domains.size(); ++i) if (intent.domains[i].domain == kOrdinarySkill || intent.domains[i].domain == kFairPvpSkill)
        skill = &intent.domains[i];
    if (!skill || ValidateExpDomain(*skill) != kReady || gained_sp > INT_MAX || gained_sfp > 36u) return false;
    uint32_t expected_sfp = 0u;
    for (unsigned level = before + 1u; level <= after; ++level) if (level > 49u) ++expected_sfp;
    if (expected_sfp != gained_sfp) return false;
    for (unsigned i = 0; i < 4u; ++i) {
        const uint64_t target = skill->expected[i].number + (i < 2u ? gained_sp : gained_sfp);
        if (skill->desired[i].number != (target > INT_MAX ? INT_MAX : target)) return false;
    }
    const int64_t old_exp = static_cast<int64_t>(stat->expected[1].number), new_exp = static_cast<int64_t>(stat->desired[1].number);
    if (old_exp < 0 || new_exp < old_exp || static_cast<uint64_t>(new_exp - old_exp) + cap != effective) return false;
    if (effective) {
        if (before < 85u) expected.insert(std::make_pair(kExpHades, 0u));
        expected.insert(std::make_pair(kExpPlayStatistics, 0u));
    }
    if (cap) expected.insert(std::make_pair(kExpGageCredit, 85u));
    for (unsigned level = before + 1u; level <= after; ++level) {
        for (unsigned kind = 100u; kind <= 123u; ++kind) expected.insert(std::make_pair(kind, level));
        if (level >= 81u) expected.insert(std::make_pair(kLevelFirstReach81To85, level));
    }
    if (after != before) for (unsigned kind = 130u; kind <= 140u; ++kind) expected.insert(std::make_pair(kind, after));
    return actual == expected;
}


}  // namespace gm_reward_owner
