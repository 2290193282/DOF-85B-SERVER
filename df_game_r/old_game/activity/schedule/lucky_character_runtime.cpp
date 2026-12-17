#include "old_game/activity/schedule/lucky_character_runtime.h"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "core/config/env/environment.h"
#include "infra/concurrent/thread/mutex.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/equipment/equipment_script.h"
#include "old_data/db/event/db_lucky_character.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/session/activate_character_notification_protocol.h"
#include "old_game/activity/schedule/fatigue_acceleration_runtime.h"
#include "old_game/social/party/party.h"
#include "old_game/world/region/game_world.h"

namespace lucky_character {
namespace {
const char kConfigPath[] = "etc/chn_activatecharacter.etc";
struct Config {
    Config() : kill(0), clear(0), quest(0), party(0), unique(0), fatigue(0), valid(false) {}
    int kill, clear, quest, party, unique, fatigue;
    bool valid;
};
struct Session {
    Session() : uid(-1), login_tick(0), character(0), world_hash(0), roster_hash(0),
                world_sent(false), roster_sent(false), skill_refresh_pending(false),
                burn_override(false), burn_enabled(false) {}
    int uid;
    uint32_t login_tick, character;
    uint64_t world_hash, roster_hash;
    bool world_sent, roster_sent, skill_refresh_pending;
    bool burn_override, burn_enabled;
};
Mutex g_mutex;
Config g_config;
lucky_character_db::Result g_snapshot = {};
bool g_loaded = false;
uint32_t g_sequence = 0;
uint32_t g_pending = 0;
uint64_t g_last_request = 0;
uint32_t g_previous_pending = 0;
uint64_t g_previous_request = 0;
uint64_t g_last_applied_request = 0;
uint64_t g_last_publication = 0;
std::map<CUser*, Session> g_sessions;

uint64_t Now() { return static_cast<uint64_t>(std::time(0)); }

int ScheduleGroup() {
    // This channel owns the queried schedule. CN12 account-credential login
    // keeps CUser::GetServerGroup() at account-routing group 0 even when the
    // configured Game channel is group 1. Never compare those namespaces or
    // rewrite the user's routing identity merely to grant an activity.
    CEnvironment* const environment = G_CEnvironment();
    return environment ? environment->get_server_group() : -1;
}

bool PvP() {
    GameWorld* const world = G_GameWorld();
    return !world || world->IsPVPChannel();
}

bool ReadPercent(std::string tag, int& value) {
    bool ok = false;
    const int candidate = ScanInt(&ok);
    std::string close;
    if (!ok || candidate < 0 || candidate > 1000 ||
        ScanType(close, true) != 1 || close != "[/" + tag.substr(1)) return false;
    value = candidate;
    return true;
}

bool SkipSection(const char* close) {
    for (unsigned int count = 0; count < 4096; ++count) {
        const DNFLEX_TOKEN token = g_dnfLex.getToken();
        if (token == DNF_TOK_EOF || token == DNF_TOK_ERROR) return false;
        if (token == DNF_TOK_TYPE &&
            std::strcmp(g_dnfLex.getType(), close) == 0) return true;
    }
    return false;
}

Config GetConfig() {
    MutexGuard lock(&g_mutex);
    return g_config;
}

// A row's grow_type identifies the transfer; awakenings deliberately share
// that row. All hot gameplay paths only read this finite, expiring snapshot.
uint16_t MaskForJobLocked(int group, int job, uint64_t now) {
    if (!g_config.valid || !g_loaded || g_snapshot.header.server_group != group)
        return 0;
    uint16_t mask = 0;
    for (unsigned int i = 0; i < g_snapshot.row_count; ++i) {
        const lucky_character_db::Row& row = g_snapshot.rows[i];
        if (row.job_id == job && row.starts_at_epoch <= now && now < row.ends_at_epoch) {
            if (row.grow_type == -1) return 0xffffu;
            mask = static_cast<uint16_t>(mask | (1u << row.grow_type));
        }
    }
    return mask;
}

bool HasCharacter(CUser* user) {
    return user && user->GetUID() >= 0 && user->getCurCharacR() &&
           user->getCurCharacNo() > 0;
}

uint16_t CurrentMask(CUser* user) {
    if (!HasCharacter(user) || PvP()) return 0;
    const int job = user->get_charac_job();
    const int grow = user->getCurCharFirstGrowType();
    if (job < 0 || job >= oldsrv::config::kCharacterJobCount || grow < 0 || grow > 15)
        return 0;
    MutexGuard lock(&g_mutex);
    const uint16_t mask = MaskForJobLocked(ScheduleGroup(), job, Now());
    return (mask & (1u << grow)) ? mask : 0;
}

typedef std::vector<player_session::ActivateCharacterRecord> Records;
void AppendJob(Records& rows, int job, uint16_t mask) {
    for (unsigned int grow = 0; grow < 16; ++grow) {
        if (!(mask & (1u << grow))) continue;
        for (unsigned int awakening = 0; awakening < 8; ++awakening) {
            player_session::ActivateCharacterRecord record;
            record.opaque_value_low = static_cast<uint32_t>(job);
            record.opaque_value_high = grow | (awakening << 4);
            rows.push_back(record);
        }
    }
}

Records WorldRecords(CUser* user) {
    Records records;
    const uint16_t mask = CurrentMask(user);
    if (mask) AppendJob(records, user->get_charac_job(), mask);
    return records;
}

Records SelectionRecords(CUser* user) {
    Records records;
    if (!user || PvP()) return records;
    uint16_t masks[oldsrv::config::kCharacterJobCount] = {};
    uint16_t common = 0;
    {
        MutexGuard lock(&g_mutex);
        for (int job = 0; job < oldsrv::config::kCharacterJobCount; ++job) {
            masks[job] = MaskForJobLocked(ScheduleGroup(), job, Now());
            if (!masks[job]) continue;
            // The native roster UI tests job/grow/awakening as three
            // independent sets. Nonrectangular job/transfer configurations
            // cannot be represented exactly there. Suppress the roster hint
            // rather than mark an unselected transfer; the selected player
            // receives an exact, single-job world list below.
            if (common && common != masks[job]) return records;
            common = masks[job];
        }
    }
    for (int job = 0; job < oldsrv::config::kCharacterJobCount; ++job)
        if (masks[job]) AppendJob(records, job, masks[job]);
    return records;
}

uint64_t Fingerprint(const Records& records) {
    uint64_t hash = 1469598103934665603ull;
    for (size_t i = 0; i < records.size(); ++i) {
        hash = (hash ^ records[i].opaque_value_low) * 1099511628211ull;
        hash = (hash ^ records[i].opaque_value_high) * 1099511628211ull;
    }
    return hash;
}

Session& CurrentSessionLocked(CUser* user) {
    Session& session = g_sessions[user];
    const uint32_t character = HasCharacter(user)
        ? static_cast<uint32_t>(user->getCurCharacNo()) : 0u;
    const uint32_t login_tick = static_cast<uint32_t>(user->GetLoginTick());
    if (session.uid != user->GetUID() || session.login_tick != login_tick ||
        session.character != character) {
        session = Session();
        session.uid = user->GetUID();
        session.login_tick = login_tick;
        session.character = character;
    }
    return session;
}

bool BuildState(PacketGuard& packet, const Records& records) {
    return player_session::BuildActivateCharacterNotification(
        packet, records.empty() ? 0 : &records[0], records.size());
}

bool PublishWorld(CUser* user, bool rebuild_skills) {
    if (!HasCharacter(user)) return false;
    const Records records = WorldRecords(user);
    const uint64_t hash = Fingerprint(records);
    bool needs_state = false;
    bool needs_skills = false;
    {
        MutexGuard lock(&g_mutex);
        Session& session = CurrentSessionLocked(user);
        if (records.empty()) session.burn_enabled = false;
        needs_state = !session.world_sent || session.world_hash != hash;
        needs_skills = needs_state || session.skill_refresh_pending;
    }
    if (!needs_state && (!rebuild_skills || !needs_skills)) return true;
    PacketGuard state_packet;
    PacketGuard skills_packet;
    if (needs_state && !BuildState(state_packet, records)) return false;
    if (rebuild_skills) {
        if (user->get_state() < 3 || user->isLocked4DataLoad() ||
            !user->getCurCharacSkillR() || !user->GetGuildDBInfo() ||
            !skills_packet.get() ||
            !user->BuildSkillInfoPacket(*user->getCurCharacSkillR(), *skills_packet.get()))
            return false;
    }
    if (needs_state && user->Send(state_packet) != 1) return false;
    bool skills_sent = false;
    if (rebuild_skills) skills_sent = user->Send(skills_packet) == 1;
    {
        MutexGuard lock(&g_mutex);
        Session& session = CurrentSessionLocked(user);
        session.world_sent = true;
        session.world_hash = hash;
        // BeforeSkills is followed by the existing caller's NOTI19. Keep a
        // retry marker until the timer confirms a complete publication.
        session.skill_refresh_pending = !skills_sent;
    }
    LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
        "[LUCKY_CHAR][STATE] char=%d records=%u eligible=%d skills=%d job=%d grow=%d user_group=%d schedule_group=%d",
        user->getCurCharacNo(), static_cast<unsigned int>(records.size()),
        records.empty() ? 0 : 1, skills_sent ? 1 : 0,
        user->get_charac_job(), user->getCurCharFirstGrowType(),
        user->GetServerGroup(), ScheduleGroup());
    if (needs_state && user->get_state() == 3)
        fatigue_acceleration::SendTownState(user);
    return !rebuild_skills || skills_sent;
}

struct PublishUsers {
    void operator()(CUser* user) const {
        if (!user) return;
        if (user->get_state() >= 3 && HasCharacter(user))
            SendWorldState(user);
        else if (user->get_state() == 2)
            SendCharacterSelection(user);
    }
};
void PublishCurrentUsers() {
    GameWorld* const world = G_GameWorld();
    if (!world) return;
    world->ProcessAllUsers(PublishUsers());
    // ProcessAllUsers only covers users_in_world_. Selection/creation users
    // live in login_users_ and must also receive activation/expiry updates.
    // Send only the native activation list, never an unsolicited roster packet
    // that could reset an in-progress character-creation form.
    for (GameWorldLoginUserMap::iterator it = world->login_users_.begin();
         it != world->login_users_.end(); ++it) {
        if (it->second && it->second->get_state() == 2)
            SendCharacterSelection(it->second);
    }
}
}  // namespace

bool LoadConfig() {
    Config config;
    if (!loadRDARScriptFile("", kConfigPath)) {
        MutexGuard lock(&g_mutex);
        g_config = config;
        return false;
    }
    EquipmentParameterInfo skill_parameters;
    unsigned int seen = 0;
    bool skill_seen = false;
    bool ok = true;
    std::string tag;
    while (ok && ScanType(tag, false) == 1) {
        unsigned int bit = 0;
        int* field = 0;
        if (tag == "[monster kill exp buff ratio]") {bit = 1; field = &config.kill;}
        else if (tag == "[dungeon clear exp buff ratio]") {bit = 2; field = &config.clear;}
        else if (tag == "[quest clear buff ratio]") {bit = 4; field = &config.quest;}
        else if (tag == "[party play buff ratio]") {bit = 8; field = &config.party;}
        else if (tag == "[unique drop ratio]") {bit = 16; field = &config.unique;}
        else if (tag == "[fatigue accel percent]") {bit = 32; field = &config.fatigue;}
        if (field) {
            ok = !(seen & bit) && ReadPercent(tag, *field);
            seen |= bit;
        } else if (tag == "[activate character schedule]") {
            ok = SkipSection("[/activate character schedule]");
        } else if (tag == "[seria room advertising description]") {
            ok = SkipSection("[/seria room advertising description]");
        } else if (tag == "[all skill item]") {
            int first = 0, second = 0;
            ok = importEquipmentParameterInfo(&skill_parameters, tag,
                                               kConfigPath, first, second) == 1;
            skill_seen = true;
        } else {
            ok = false;
        }
    }
    ok = ok && g_dnfLex.getLastToken() == DNF_TOK_EOF && seen == 63u &&
        skill_seen && !skill_parameters.all_skill_items_418.empty() &&
        config.fatigue == 200;
    for (size_t i = 0; ok && i < skill_parameters.all_skill_items_418.size(); ++i) {
        const EquipmentParameterInfo::SASPROPERTY& skill = skill_parameters.all_skill_items_418[i];
        ok = skill.value == 1 && (skill.extra_condition & 4) == 0 &&
             skill.lower_bound_level >= 1 && skill.upper_bound_level <= 85;
    }
    unloadRDARScriptFile();
    config.valid = ok;
    {
        MutexGuard lock(&g_mutex);
        g_config = config;
    }
    LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
        "[LUCKY_CHAR][PVF] valid=%d kill=%d clear=%d quest=%d party=%d unique=%d fatigue=%d",
        ok ? 1 : 0, config.kill, config.clear, config.quest,
        config.party, config.unique, config.fatigue);
    return ok;
}

bool IsEligible(CUser* user) { return CurrentMask(user) != 0; }
int MonsterExpBonusPercent(CUser* user) {return IsEligible(user) ? GetConfig().kill : 0;}
int QuestExpBonusPercent(CUser* user) {return IsEligible(user) ? GetConfig().quest : 0;}
int UniqueDropBonusPercent(CUser* user) {return IsEligible(user) ? GetConfig().unique : 0;}
int FatigueRatePercent(CUser* user) {return IsEligible(user) ? GetConfig().fatigue : 100;}

int FatigueOverridePercent(CUser* user) {
    if (!HasCharacter(user)) {
        ResetSession(user);
        return 0;
    }
    // Lucky entitlement owns a neutral, free switch even before the first
    // click. Returning 0 here would let a late legacy DB reply publish its
    // paid-service threshold instead of the lucky threshold 0.
    const bool eligible = IsEligible(user);
    bool enabled = false;
    {
        MutexGuard lock(&g_mutex);
        const std::map<CUser*, Session>::iterator it = g_sessions.find(user);
        if (it == g_sessions.end()) return eligible ? 100 : 0;
        if (it->second.uid != user->GetUID() ||
            it->second.login_tick != static_cast<uint32_t>(user->GetLoginTick()) ||
            it->second.character != static_cast<uint32_t>(user->getCurCharacNo())) {
            g_sessions.erase(it);
            return eligible ? 100 : 0;
        }
        if (!it->second.burn_override) return eligible ? 100 : 0;
        enabled = it->second.burn_enabled;
    }
    return enabled ? FatigueRatePercent(user) : 100;
}

bool HandleFatigueToggle(CUser* user, bool enabled) {
    if (!HasCharacter(user) || user->get_state() != 3) return false;
    if (!IsEligible(user)) {
        // A later explicit action can return to the separate legacy service.
        MutexGuard lock(&g_mutex);
        Session& session = CurrentSessionLocked(user);
        session.burn_override = false;
        session.burn_enabled = false;
        return false;
    }
    {
        MutexGuard lock(&g_mutex);
        Session& session = CurrentSessionLocked(user);
        session.burn_override = true;
        session.burn_enabled = enabled;
    }
    // Do not write the legacy paid/threshold-service preference. Free
    // eligibility and its choice end with this character session.
    user->SendCmdOkPacket(ENUM_CMDPACKET_FATIGUE_ACCELERATION_STATE_CHANGE);
    fatigue_acceleration::SendTownState(user);
    LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
        "[LUCKY_CHAR][BURN] char=%d enabled=%d rate=%d",
        user->getCurCharacNo(), enabled ? 1 : 0, enabled ? GetConfig().fatigue : 100);
    return true;
}

int ClearExpBonusPercent(CUser* user, const CParty* party) {
    const Config config = GetConfig();
    int bonus = IsEligible(user) ? config.clear : 0;
    if (!party || !config.valid) return bonus;
    CParty* const roster = const_cast<CParty*>(party);
    int present = 0;
    bool contains_user = false, contains_lucky = false;
    for (int seat = 0; seat < 4; ++seat) {
        if (roster->_checkValidUser(seat) != 1) continue;
        CUser* const member = roster->get_user(seat);
        if (!member || !member->getCurCharacR()) continue;
        ++present;
        contains_user = contains_user || member == user;
        contains_lucky = contains_lucky || IsEligible(member);
    }
    if (present >= 2 && contains_user && contains_lucky) bonus += config.party;
    return bonus;
}

void Tick(uint64_t now) {
    uint32_t token = 0;
    bool publish = false;
    const int group = ScheduleGroup();
    {
        MutexGuard lock(&g_mutex);
        if (!g_last_publication || now < g_last_publication ||
            now - g_last_publication >= 60u) {
            g_last_publication = now;
            publish = true;
        }
        const bool due = !g_last_request || now < g_last_request ||
                         now - g_last_request >= 60u;
        // Do not invalidate a legitimately slow DB_Q reply every minute.
        // A five-minute watchdog permits one retry, while the old token is
        // still accepted until a newer snapshot has actually been applied.
        const bool retry = g_pending && now >= g_last_request &&
                           now - g_last_request >= 300u;
        if (g_config.valid && due && (!g_pending || retry)) {
            if (retry) {
                g_previous_pending = g_pending;
                g_previous_request = g_last_request;
            }
            if (++g_sequence == 0) ++g_sequence;
            token = g_sequence;
            g_pending = token;
            g_last_request = now;
        }
    }
    if (token && !lucky_character_db::DBLuckyCharacter::QueueSnapshot(group, now, token)) {
        MutexGuard lock(&g_mutex);
        if (g_pending == token) g_pending = 0;
    }
    // Per-login calls do not walk the whole user map. Minute/watchdog work
    // and completed DB replies own global publication; hot paths themselves
    // always compare row expiry against the current clock.
    if (publish) PublishCurrentUsers();
}

void ApplySnapshot(const lucky_character_db::Result& result) {
    if (!lucky_character_db::IsValidResult(result)) return;
    bool applied = false;
    {
        MutexGuard lock(&g_mutex);
        const bool current = result.header.token == g_pending &&
                             result.header.now_epoch == g_last_request;
        const bool previous = result.header.token == g_previous_pending &&
                              result.header.now_epoch == g_previous_request;
        if ((!current && !previous) ||
            result.header.server_group != ScheduleGroup()) return;
        if (current) g_pending = 0;
        if (previous) g_previous_pending = 0;
        if (result.success && result.header.now_epoch >= g_last_applied_request) {
            g_snapshot = result;
            g_loaded = true;
            g_last_applied_request = result.header.now_epoch;
            applied = true;
        }
    }
    LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
        "[LUCKY_CHAR][SCHEDULE] applied=%d rows=%u token=%u schedule_group=%d",
        applied ? 1 : 0, static_cast<unsigned int>(result.row_count), result.header.token,
        result.header.server_group);
    PublishCurrentUsers();
}

void ResetSession(CUser* user) {
    MutexGuard lock(&g_mutex);
    g_sessions.erase(user);
}

void BeginSession(CUser* user) {
    ResetSession(user);
    Tick(Now());
    // Do not send an orphan NOTI862 from a late DB callback: its native
    // handler clears the live activation flag. The existing send_skill_info
    // owner pairs the list with NOTI19 during the world-entry transaction.
}

void SendStateBeforeSkills(CUser* user) { (void)PublishWorld(user, false); }
void SendWorldState(CUser* user) { (void)PublishWorld(user, true); }

void RefreshSkills(CUser* user) {
    if (!HasCharacter(user)) return;
    {
        MutexGuard lock(&g_mutex);
        CurrentSessionLocked(user).skill_refresh_pending = true;
    }
    SendWorldState(user);
}

void SendCharacterSelection(CUser* user) {
    if (!user || user->GetUID() < 0) return;
    const Records records = SelectionRecords(user);
    const uint64_t hash = Fingerprint(records);
    {
        MutexGuard lock(&g_mutex);
        const Session& session = CurrentSessionLocked(user);
        if (session.roster_sent && session.roster_hash == hash) return;
    }
    PacketGuard packet;
    if (!BuildState(packet, records) || user->Send(packet) != 1) return;
    MutexGuard lock(&g_mutex);
    Session& session = CurrentSessionLocked(user);
    session.roster_hash = hash;
    session.roster_sent = true;
    // Roster publication replaces the client's one global activation vector.
    // The selected character must receive its exact list before NOTI19.
    session.world_sent = false;
    LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
        "[LUCKY_CHAR][SELECTION] uid=%d records=%u user_group=%d schedule_group=%d",
        user->GetUID(), static_cast<unsigned int>(records.size()),
        user->GetServerGroup(), ScheduleGroup());
}
}  // namespace lucky_character
