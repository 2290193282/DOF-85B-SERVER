#include "old_game/dungeon/instance/fallen_village_runtime.h"
#include "old_game/pvp/battlefield/battle_field.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "old_game/social/party/party.h"
#include "old_game/player/core/cuser.h"
#include "old_game/dungeon/notification/dungeon_notification_contracts.h"
#include "old_game/dungeon/instance/dungeon_overlay_notification_protocol.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/log/format/log_manager.h"
#include <algorithm>
#include <bitset>
#include <chrono>
#include <map>
#include <vector>

namespace {
struct RunState {
    enum Kind { kVillage = 2010, kStation = 2016, kEscape = 2008 };
    CParty* party;
    const MazeScript* maze;
    Kind kind;
    bool notified;
    bool summoned;
    int32_t request_sequence;
    int32_t summon_map;
    uint16_t summon_x, summon_y, monster_uid;
    uint8_t monster_level;
    uint8_t resident_log_mask;
    uint8_t station_cell_mask;
    bool escape_clock_started;
    std::chrono::steady_clock::time_point escape_clock_start;
    bool request_logged;
    std::bitset<256> completion_log_cells;
    bool unusual_cell_logged;
    RunState() : party(0), maze(0), kind(kVillage), notified(false),
        summoned(false), request_sequence(0), summon_map(0), summon_x(0),
        summon_y(0), monster_uid(0), monster_level(0), resident_log_mask(0),
        station_cell_mask(0), escape_clock_started(false), escape_clock_start(),
        request_logged(false), completion_log_cells(), unusual_cell_logged(false) {}
};
typedef std::map<CBattle_Field*, RunState> Runs;
Runs& ActiveRuns() { static Runs* const runs = new Runs; return *runs; }

bool IsAuthoredVillage(const CDungeon* dungeon) {
    if (!dungeon || dungeon->get_index() != 2010) return false;
    const DungeonBossRoomEntranceConfig& config = dungeon->getBossRoomEntranceConfig();
    if (!config.present || !config.no_check_enter_boss_room ||
        config.entry_condition.condition_type != DUNGEON_BOSS_ENTRY_CONDITION_SUMMON_MONSTER ||
        config.entry_condition.summon_monster_ids.size() != 1u ||
        config.entry_condition.summon_monster_ids[0] != 69264 ||
        config.clear_condition.condition_type != DUNGEON_BOSS_CLEAR_CONDITION_HUNT_MONSTER ||
        config.clear_condition.hunt_monsters.size() != 3u) return false;
    const int ids[3] = {56611, 56617, 56618};
    for (size_t i = 0; i < 3; ++i) {
        const DungeonBossRoomHuntMonsterCondition& row = config.clear_condition.hunt_monsters[i];
        if (row.monster_id != ids[i] || row.condition_count != 1 || row.condition_status != 1)
            return false;
    }
    return true;
}

bool IsAuthoredStation(const CDungeon* dungeon) {
    if (!dungeon || dungeon->get_index() != 2016) return false;
    const DungeonBossRoomEntranceConfig& config = dungeon->getBossRoomEntranceConfig();
    if (!config.present || !config.no_check_enter_boss_room ||
        config.entry_condition.condition_type != DUNGEON_BOSS_ENTRY_CONDITION_SUMMON_MONSTER ||
        config.entry_condition.summon_monster_ids.size() != 1u ||
        config.entry_condition.summon_monster_ids[0] != 56616 ||
        config.clear_condition.condition_type != DUNGEON_BOSS_CLEAR_CONDITION_HUNT_MONSTER ||
        config.clear_condition.hunt_monsters.size() != 4u) return false;
    for (size_t i = 0; i < 4; ++i) {
        const DungeonBossRoomHuntMonsterCondition& row = config.clear_condition.hunt_monsters[i];
        if (row.monster_id != 61574 || row.condition_count != 1 ||
            row.condition_status != 4) return false;
    }
    return true;
}

bool IsAuthoredSlotEscape(const CDungeon* dungeon, const MazeScript* maze) {
    if (!dungeon || dungeon->get_index() != 2008 || !maze ||
        maze->clear_conditions.size() != 1u) return false;
    const DungeonClearCondition& condition = maze->clear_conditions[0];
    return condition.condition_type == DUNGEON_CLEAR_CONDITION_HUNT_BOSS &&
        !condition.left_operand_is_list && condition.left_operand == 69257 &&
        condition.right_operand == 1;
}

const MapSummonLineRecord* AuthoredSlotEscapeBoss(const MapSummonLineInfo& line) {
    if (!line.present || line.phases.size() != 2u ||
        line.phases[0] != std::make_pair(1, 0) ||
        line.phases[1] != std::make_pair(1, 1) ||
        line.summons.size() != 2u) return 0;
    const MapSummonLineRecord* boss = 0;
    const MapSummonLineRecord* dummy = 0;
    for (size_t i = 0; i < line.summons.size(); ++i) {
        const MapSummonLineRecord& record = line.summons[i];
        if (record.summon_key == 0) boss = &record;
        else if (record.summon_key == 1) dummy = &record;
        else return 0;
    }
    if (!boss || !dummy || boss->type != "monster" ||
        boss->monster_spawn_type != "[fixed]" ||
        boss->monster_rank_type != "[boss]" || boss->index != 69257 ||
        boss->item_count != 1 || boss->distance[1] != 16400 ||
        dummy->type != "monster" || dummy->monster_spawn_type != "[fixed]" ||
        dummy->monster_rank_type != "[normal]" || dummy->index != 61576 ||
        dummy->item_count != 1 || dummy->distance[1] != 100) return 0;
    return boss;
}

bool StationRowsValid(const std::vector<CBattle_Field::stConditionEnterBossRoomStatus_t>& rows) {
    if (rows.size() != 4u) return false;
    for (size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].condition_type != 61574 || rows[i].status != 4 ||
            rows[i].condition_values.size() != 1u || rows[i].boss_room_id < 0 ||
            rows[i].boss_room_id > 4) return false;
        for (size_t j = 0; j < i; ++j)
            if (rows[i].condition_values[0] == rows[j].condition_values[0]) return false;
    }
    return true;
}

bool StationComplete(const std::vector<CBattle_Field::stConditionEnterBossRoomStatus_t>& rows) {
    if (!StationRowsValid(rows)) return false;
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].boss_room_id != 4) return false;
    return true;
}

bool AllRescued(const std::vector<CBattle_Field::stConditionEnterBossRoomStatus_t>& rows) {
    if (rows.size() != 3u) return false;
    for (size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].status != 1 || rows[i].boss_room_id < 1 ||
            rows[i].condition_values.size() != 1u) return false;
    }
    return true;
}

bool FirstCompletionLogForCell(RunState& state, int x, int y, int width, int height) {
    // Diagnostic-only storage has fixed capacity, so no extra allocation or
    // repeated output can be driven by map changes. Authored DGN2010 is 4x4.
    if (width > 0 && width <= 16 && height > 0 && height <= 16 &&
        x >= 0 && x < width && y >= 0 && y < height) {
        const unsigned int cell = static_cast<unsigned int>(y * width + x);
        if (state.completion_log_cells.test(cell)) return false;
        state.completion_log_cells.set(cell);
        return true;
    }
    if (state.unusual_cell_logged) return false;
    state.unusual_cell_logged = true;
    return true;
}

bool SendCompletionToController(CParty* party, PacketGuard& packet) {
    if (!party) return false;
    CUser* const controller = party->getManager();
    if (!controller || controller->GetParty() != party) return false;
    bool valid_controller = false;
    for (int seat = 0; seat < 4; ++seat) {
        if (static_cast<unsigned char>(party->_checkValidUser(seat)) &&
            party->get_user(seat) == controller) valid_controller = true;
    }
    // CParty::send_to_party returns false even after its complete send loop.
    // Only this dungeon's controller can issue CMD529, so use its actual
    // queue-acceptance result; leave the legacy broadcast API unchanged.
    if (!valid_controller || controller->Send(packet) <= 0) return false;
    for (int seat = 0; seat < 4; ++seat) {
        if (!static_cast<unsigned char>(party->_checkValidUser(seat))) continue;
        CUser* const member = party->get_user(seat);
        if (member && member != controller && member->GetParty() == party)
            member->Send(packet);
    }
    return true;
}

bool IsActivePartyMember(CParty* party, CUser* user) {
    if (!party || !user || user->GetParty() != party) return false;
    for (int seat = 0; seat < 4; ++seat)
        if (static_cast<unsigned char>(party->_checkValidUser(seat)) &&
            party->get_user(seat) == user) return true;
    return false;
}

void LogCompletion(bool enabled, int map_id, int x, int y,
                   int templates, bool packet_built, bool sent) {
    if (enabled) LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
        "[FALLEN_VILLAGE_V23][COMPLETE] map=%d pos=(%d,%d) templates=%d packet_built=%d sent=%d",
        map_id, x, y, templates, packet_built ? 1 : 0, sent ? 1 : 0);
}

struct FirstSummonDiagnostic {
    bool enabled;
    bool accepted;
    const fallen_village::SummonRequest& request;
    FirstSummonDiagnostic(RunState* state, const fallen_village::SummonRequest& value)
        : enabled(state && !state->request_logged), accepted(false), request(value) {
        if (enabled) state->request_logged = true;
    }
    ~FirstSummonDiagnostic() {
        if (enabled) LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
            "[FALLEN_VILLAGE_V23][FIRST_CMD529] map=%d pos=(%u,%u) kind=%u monster=%d sequence=%d count=%u accepted=%d",
            request.map_id, static_cast<unsigned int>(request.grid_x),
            static_cast<unsigned int>(request.grid_y),
            static_cast<unsigned int>(request.entity_kind), request.monster_id,
            request.sequence, static_cast<unsigned int>(request.count), accepted ? 1 : 0);
    }
};
}

namespace fallen_village {
bool ReadRequest(PacketBuf& packet, SummonRequest& request) {
    return packet.get_short(request.entity_kind) == 1 &&
        packet.get_int(request.monster_id) == 1 &&
        packet.get_int(request.sequence) == 1 &&
        packet.get_int(request.map_id) == 1 &&
        packet.get_short(request.grid_x) == 1 &&
        packet.get_short(request.grid_y) == 1 &&
        packet.get_byte(request.count) == 1 && packet.is_business_read_complete();
}

bool BuildReply(PacketGuard& packet, const SummonRequest& request,
                bool success, uint16_t monster_uid, uint8_t rank, uint16_t level) {
    // CN12 0xFC77C5 consumes success/error before 0xAFCAE0 reads the
    // sequence and (on success) uid/template/rank/level rows.
    if (!packet.get() || packet.put_header(1, ENUM_CMDPACKET_SUMMON_MONSTER) != 1 ||
        packet.put_byte(success ? 1 : 0) != 1 ||
        (!success && packet.put_byte(19) != 1) ||
        packet.put_int(request.sequence) != 1) return false;
    if (success && (packet.put_byte(1) != 1 || packet.put_short(monster_uid) != 1 ||
        packet.put_int(request.monster_id) != 1 || packet.put_byte(rank) != 1 ||
        packet.put_short(level) != 1)) return false;
    return packet.finalize(true) != 0;
}

void SendFailure(CUser* user, const SummonRequest& request) {
    PacketGuard packet;
    if (user && BuildReply(packet, request, false, 0, 0, 0)) user->Send(packet);
}
}

namespace slot_escape {
bool ReadRequest(PacketBuf& packet, int32_t& phase_index) {
    return packet.get_int(phase_index) == 1 && packet.is_business_read_complete();
}

bool BuildReply(PacketGuard& packet, bool success, int32_t summon_key,
                int32_t monster_level, int32_t monster_uid) {
    // DNF12 client sub_AFCD80 reads the generic success byte and then exactly
    // three i32 values: summon key, level and server-assigned monster UID.
    if (!packet.get() || packet.put_header(1, ENUM_CMDPACKET_SUMMON_TIME_LINE) != 1 ||
        packet.put_byte(success ? 1 : 0) != 1 ||
        (!success && packet.put_byte(19) != 1)) return false;
    if (success && (packet.put_int(summon_key) != 1 ||
                    packet.put_int(monster_level) != 1 ||
                    packet.put_int(monster_uid) != 1)) return false;
    return packet.finalize(true) != 0;
}

void SendFailure(CUser* user) {
    PacketGuard packet;
    if (user && BuildReply(packet, false, 0, 0, 0)) user->Send(packet);
}
}

void CBattle_Field::ResetFallenVillageRuntime() { ActiveRuns().erase(this); }

void CBattle_Field::BeginFallenVillageRuntime() {
    ResetFallenVillageRuntime();
    const bool village = IsAuthoredVillage(dungeon_);
    const bool station = IsAuthoredStation(dungeon_);
    const bool escape = IsAuthoredSlotEscape(dungeon_, maze_);
    if (dungeon_index_ == 2010 || dungeon_index_ == 2016 || dungeon_index_ == 2008) {
        LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
            "[CONDITIONAL_BOSS][BEGIN] dungeon=%d authored=%d party=%d maze=%d conditions=%u mode=%d",
            dungeon_index_, (village || station || escape) ? 1 : 0, party_ ? 1 : 0, maze_ ? 1 : 0,
            static_cast<unsigned int>(boss_room_conditions_.size()), instance_dungeon_mode_);
    }
    if (!party_ || !maze_ || !(village || station || escape) ||
        dungeon_index_ != dungeon_->get_index() || instance_dungeon_mode_ != 0) return;
    if (village) {
        if (boss_room_conditions_.size() != 3u) return;
        const int ids[3] = {56611, 56617, 56618};
        for (size_t i = 0; i < 3; ++i) {
            if (boss_room_conditions_[i].condition_type != ids[i] ||
                boss_room_conditions_[i].status != 1 ||
                boss_room_conditions_[i].condition_values.size() != 1u) return;
        }
    } else if (station && !StationRowsValid(boss_room_conditions_)) {
        return;
    }
    try {
        RunState state;
        state.party = party_;
        state.maze = maze_;
        state.kind = escape ? RunState::kEscape :
                     (station ? RunState::kStation : RunState::kVillage);
        ActiveRuns().insert(std::make_pair(this, state));
    } catch (...) {
        LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
                              "[FALLEN_VILLAGE][RUN_ALLOCATION_FAILED]");
    }
}

void CBattle_Field::SendFallenVillageMinimap() {
    Runs::iterator found = ActiveRuns().find(this);
    if (found == ActiveRuns().end() || found->second.party != party_ ||
        found->second.maze != maze_ || !party_ || !IsAuthoredVillage(dungeon_) ||
        boss_room_conditions_.size() != 3u) return;
    PacketGuard packet;
    if (!packet.get() || packet.put_header(0, ENUM_NOTIPACKET_MINIMAP_ICON_INFO) != 1 ||
        packet.put_short(3) != 1) return;
    // 0xB34810 matches the authored icon by monster code and replaces its
    // two grid-coordinate values. The rows are never client-supplied.
    for (size_t i = 0; i < boss_room_conditions_.size(); ++i) {
        const stConditionEnterBossRoomStatus_t& row = boss_room_conditions_[i];
        if (row.condition_values.size() != 1u) return;
        const std::pair<int,int>& pos = row.condition_values[0];
        if (pos.first < 0 || pos.first >= map_width_ || pos.second < 0 || pos.second >= map_height_ ||
            packet.put_byte(pos.first) != 1 || packet.put_byte(pos.second) != 1 ||
            packet.put_int(row.condition_type) != 1) return;
    }
    if (packet.finalize(true)) party_->send_to_party(packet);
}

void CBattle_Field::OnFallenVillageMonsterKilled(const map_monster& monster) {
    Runs::iterator found = ActiveRuns().find(this);
    if (found == ActiveRuns().end() || !party_ || found->second.party != party_ ||
        found->second.maze != maze_) return;
    RunState& state = found->second;
    if (state.kind == RunState::kEscape) return;
    if (state.summoned) return;
    if (state.kind == RunState::kStation) {
        if (!IsAuthoredStation(dungeon_) || !StationRowsValid(boss_room_conditions_) ||
            monster.monster_id_ != 61574 ||
            !GetCurrentMapInfo() || !current_map_) return;
        int row_index = -1;
        for (size_t i = 0; i < boss_room_conditions_.size(); ++i)
            if (boss_room_conditions_[i].condition_values[0] == current_position_)
                row_index = static_cast<int>(i);
        if (row_index < 0 || (state.station_cell_mask & (1u << row_index))) return;
        // The four PVF [grid] cells each own exactly one generated dummy.
        // Repeated death reports or a different room's monster cannot make
        // progress; all four authored rows share the cumulative target 4.
        state.station_cell_mask |= static_cast<uint8_t>(1u << row_index);
        int progress = 0;
        for (int i = 0; i < 4; ++i)
            if (state.station_cell_mask & (1u << i)) ++progress;
        for (size_t i = 0; i < boss_room_conditions_.size(); ++i)
            boss_room_conditions_[i].boss_room_id = progress;
        LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
            "[SLOT_STATION][DEVICE] map=%d pos=(%d,%d) progress=%d/4",
            GetCurrentMapInfo()->map_index_, current_position_.first,
            current_position_.second, progress);
        PublishFallenVillageCompletion();
        return;
    }
    if (!IsAuthoredVillage(dungeon_)) return;
    const std::pair<int,int> current = current_position_;
    for (size_t i = 0; i < boss_room_conditions_.size(); ++i) {
        stConditionEnterBossRoomStatus_t& row = boss_room_conditions_[i];
        if (row.condition_type == monster.monster_id_ && row.boss_room_id < row.status &&
            std::find(row.condition_values.begin(), row.condition_values.end(), current) != row.condition_values.end())
            ++row.boss_room_id;
    }
    const int resident_ids[3] = {56611, 56617, 56618};
    for (unsigned int i = 0; i < 3; ++i) {
        const uint8_t mask = static_cast<uint8_t>(1u << i);
        if (monster.monster_id_ == resident_ids[i] && !(state.resident_log_mask & mask)) {
            state.resident_log_mask |= mask;
            int counts[3] = {0, 0, 0};
            for (size_t row = 0; row < boss_room_conditions_.size(); ++row)
                for (unsigned int kind = 0; kind < 3; ++kind)
                    if (boss_room_conditions_[row].condition_type == resident_ids[kind])
                        counts[kind] = boss_room_conditions_[row].boss_room_id;
            LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
                "[FALLEN_VILLAGE_V23][RESIDENT] monster=%d pos=(%d,%d) rescued=(%d,%d,%d)",
                monster.monster_id_, current.first, current.second, counts[0], counts[1], counts[2]);
        }
    }
    PublishFallenVillageCompletion();
}

void CBattle_Field::PublishFallenVillageCompletion() {
    Runs::iterator found = ActiveRuns().find(this);
    if (found == ActiveRuns().end() || !party_ || found->second.party != party_ ||
        found->second.maze != maze_ || !current_map_) return;
    RunState& state = found->second;
    if (state.kind == RunState::kEscape) return;
    if (state.summoned) return;
    const bool station = state.kind == RunState::kStation;
    if (station ? (!IsAuthoredStation(dungeon_) ||
                   !StationComplete(boss_room_conditions_) ||
                   state.station_cell_mask != 0x0f)
                : (!IsAuthoredVillage(dungeon_) || !AllRescued(boss_room_conditions_))) return;
    const int expected_monster = station ? 56616 : 69264;
    int templates = 0;
    const std::vector<MapConditionalSummonMonster>& definitions = current_map_->extension_.conditional_summon_monsters;
    for (size_t i = 0; i < definitions.size(); ++i) {
        const STAssignMonster& monster = definitions[i].monster;
        if (monster.monster_id == expected_monster && monster.enabled &&
            monster.spawn_type == 0 && monster.rank_type == 3) ++templates;
    }
    const MapInfo* const diagnostic_map = GetCurrentMapInfo();
    const int map_id = diagnostic_map ? diagnostic_map->map_index_ : -1;
    if (templates == 1 && state.notified && state.summon_map == map_id) return;
    const bool log_completion = FirstCompletionLogForCell(state,
        current_position_.first, current_position_.second, map_width_, map_height_);
    if (templates != 1) {
        LogCompletion(log_completion, map_id, current_position_.first,
                      current_position_.second, templates, false, false);
        return;
    }
    PacketGuard packet;
    dungeon::notification::CompleteConditionPassGateNotification message = {0, 1};
    if (!packet.get() || !dungeon::notification::BuildCompleteConditionPassGateNotification(
            *packet.get(), message)) {
        LogCompletion(log_completion, map_id, current_position_.first,
                      current_position_.second, templates, false, false);
        return;
    }
    const bool sent = SendCompletionToController(party_, packet);
    if (sent) {
        state.notified = true;
        state.summon_map = GetCurrentMapInfo()->map_index_;
        state.summon_x = static_cast<uint16_t>(current_position_.first);
        state.summon_y = static_cast<uint16_t>(current_position_.second);
    }
    LogCompletion(log_completion, map_id, current_position_.first,
                  current_position_.second, templates, true, sent);
}

void CBattle_Field::OnFallenVillageMapStarted() {
    SendFallenVillageMinimap();
    Runs::iterator found = ActiveRuns().find(this);
    if (found == ActiveRuns().end() || found->second.party != party_ ||
        found->second.maze != maze_) return;
    if (found->second.kind == RunState::kEscape) {
        // START_MAP/NOTI29 precedes the client's phase-owner construction.
        // Every new scene invalidates old CMD620 authority; phase zero is
        // published only after this scene's authenticated FINISH_LOADING.
        found->second.notified = false;
        found->second.summon_map = 0;
        return;
    }
    if (found->second.summoned) return;
    // The previous scene may have gone away before its CMD529 reached us.
    // Reauthorize only this new scene's authored template, after NOTI29.
    found->second.notified = false;
    PublishFallenVillageCompletion();
}

void CBattle_Field::OnSlotEscapeFinishLoading() {
    Runs::iterator found = ActiveRuns().find(this);
    if (found == ActiveRuns().end() || found->second.kind != RunState::kEscape ||
        found->second.party != party_ || found->second.maze != maze_ ||
        !party_ || !IsAuthoredSlotEscape(dungeon_, maze_) ||
        dungeon_index_ != 2008 || instance_dungeon_mode_ != 0 ||
        found->second.notified || found->second.summoned) return;
    MapInfo* const map = GetCurrentMapInfo();
    if (!current_map_ || !map || current_map_->get_index() != 17085 ||
        map->map_index_ != 17085 ||
        !AuthoredSlotEscapeBoss(current_map_->extension_.summon_line)) return;
    int remaining = 180;
    if (found->second.escape_clock_started) {
        const int64_t elapsed = std::chrono::duration_cast<
            std::chrono::seconds>(std::chrono::steady_clock::now() -
                                  found->second.escape_clock_start).count();
        remaining = elapsed >= 180 ? 0 :
                    elapsed <= 0 ? 180 : 180 - static_cast<int>(elapsed);
    }
    PacketGuard phase;
    // The reference client displays "BOSS appears before 03:00" on entry.
    // No PVF duration scalar exists; this phase-zero timeout is scoped here.
    if (!dungeon_overlay_notification_protocol::
            BuildPhaseStartSummonLineNotification(phase, 0, 0, remaining) ||
        !SendCompletionToController(party_, phase)) return;
    found->second.notified = true;
    found->second.summon_map = 17085;
    if (!found->second.escape_clock_started) {
        found->second.escape_clock_started = true;
        found->second.escape_clock_start = std::chrono::steady_clock::now();
    }
    LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
        "[SLOT_ESCAPE][PHASE_START] dungeon=2008 map=17085 phase=0 remaining=%d",
        remaining);
}

bool CBattle_Field::HandleFallenVillageSummon(CUser* user, const fallen_village::SummonRequest& request) {
    Runs::iterator found = ActiveRuns().find(this);
    FirstSummonDiagnostic diagnostic(found != ActiveRuns().end() ? &found->second : 0, request);
    if (found == ActiveRuns().end() || !user || !party_ || user->GetParty() != party_ ||
        party_->getManager() != user || user->get_state() != 5 || party_->get_state() != 2 ||
        found->second.party != party_ || found->second.maze != maze_ ||
        request.entity_kind != 0 ||
        // Client sequence starts at -1 and is pre-incremented (0x876E50):
        // the first valid request is zero, not one.
        request.count != 1 || request.sequence < 0) return false;
    RunState& state = found->second;
    const bool station = state.kind == RunState::kStation;
    if (station ? (!IsAuthoredStation(dungeon_) || request.monster_id != 56616 ||
                   state.station_cell_mask != 0x0f || !StationComplete(boss_room_conditions_))
                : (!IsAuthoredVillage(dungeon_) || request.monster_id != 69264 ||
                   !AllRescued(boss_room_conditions_))) return false;
    MapInfo* const map = GetCurrentMapInfo();
    if (!map || !current_map_ || request.map_id != map->map_index_ ||
        request.grid_x != current_position_.first || request.grid_y != current_position_.second ||
        !state.notified || state.summon_map != request.map_id ||
        state.summon_x != request.grid_x || state.summon_y != request.grid_y) return false;
    if (state.summoned) {
        if (state.request_sequence != request.sequence) return false;
        const std::map<int, map_monster>::const_iterator live =
            map->monsters_.find(state.monster_uid);
        if (live == map->monsters_.end() ||
            live->second.monster_id_ != request.monster_id ||
            live->second.monster_kind_ != 3) return false;
        PacketGuard replay;
        if (!fallen_village::BuildReply(replay, request, true, state.monster_uid, 3, state.monster_level)) return false;
        user->Send(replay);
        diagnostic.accepted = true;
        return true;
    }
    const MapConditionalSummonMonster* selected = 0;
    const std::vector<MapConditionalSummonMonster>& definitions = current_map_->extension_.conditional_summon_monsters;
    for (size_t i = 0; i < definitions.size(); ++i) {
        if (definitions[i].monster.monster_id == request.monster_id) {
            if (selected) return false;
            selected = &definitions[i];
        }
    }
    if (!selected) return false;
    int uid = map->next_monster_unique_id_;
    if (uid < 0 || uid > 65535) return false;
    while (uid <= 65535 && map->monster_identity_by_unique_id_.count(uid)) ++uid;
    if (uid > 65535 || map->monsters_.count(uid)) return false;
    try {
        map_monster monster;
        if (!PrepareFallenVillageBoss(selected->monster, static_cast<uint16_t>(uid), monster)) return false;
        PacketGuard reply;
        if (!fallen_village::BuildReply(reply, request, true, static_cast<uint16_t>(uid),
                                       3, monster.monster_level_)) return false;
        MapInfo desired(*map);
        desired.Add_Mob(monster);
        if (!desired.monsters_.count(uid) || !desired.monster_identity_by_unique_id_.count(uid)) return false;
        std::vector<int> desired_boss_order(map_order_);
        desired_boss_order.push_back(uid);
        // Same Add_Mob owner, staged off-object. Every fallible allocation
        // finishes before the non-allocating authoritative publication.
        map->monsters_.swap(desired.monsters_);
        map->monster_identity_by_unique_id_.swap(desired.monster_identity_by_unique_id_);
        map->monster_order_.swap(desired.monster_order_);
        map->named_monster_count_ = desired.named_monster_count_;
        map->next_monster_unique_id_ = uid + 1;
        map_order_.swap(desired_boss_order);
        state.summoned = true;
        state.request_sequence = request.sequence;
        state.monster_uid = static_cast<uint16_t>(uid);
        state.monster_level = monster.monster_level_;
        user->Send(reply);
        diagnostic.accepted = true;
        return true;
    } catch (...) { return false; }
}

bool CBattle_Field::HandleSlotEscapeSummonTimeLine(CUser* user, int32_t phase_index) {
    Runs::iterator found = ActiveRuns().find(this);
    if (found == ActiveRuns().end() || found->second.kind != RunState::kEscape ||
        !IsActivePartyMember(party_, user) || user->get_state() != 5 ||
        party_->get_state() != 2 || found->second.party != party_ ||
        found->second.maze != maze_ || !IsAuthoredSlotEscape(dungeon_, maze_) ||
        dungeon_index_ != 2008 || instance_dungeon_mode_ != 0 ||
        phase_index != 0 || !found->second.notified) return false;
    MapInfo* const map = GetCurrentMapInfo();
    if (!map || !current_map_ || current_map_->get_index() != 17085 ||
        map->map_index_ != 17085 || found->second.summon_map != 17085) return false;
    const MapSummonLineRecord* const boss =
        AuthoredSlotEscapeBoss(current_map_->extension_.summon_line);
    if (!boss) return false;
    RunState& state = found->second;
    if (state.summoned) {
        const std::map<int, map_monster>::const_iterator live =
            map->monsters_.find(state.monster_uid);
        if (live == map->monsters_.end() || live->second.monster_id_ != 69257 ||
            live->second.monster_kind_ != 3) return false;
        PacketGuard replay;
        if (!slot_escape::BuildReply(replay, true, boss->summon_key,
                                     state.monster_level, state.monster_uid)) return false;
        return user->Send(replay) > 0;
    }
    int uid = map->next_monster_unique_id_;
    if (uid < 0 || uid > 65535) return false;
    while (uid <= 65535 && map->monster_identity_by_unique_id_.count(uid)) ++uid;
    if (uid > 65535 || map->monsters_.count(uid)) return false;
    try {
        map_monster monster;
        if (!PrepareSlotEscapeBoss(*boss, static_cast<uint16_t>(uid), monster)) return false;
        PacketGuard reply;
        if (!slot_escape::BuildReply(reply, true, boss->summon_key,
                                     monster.monster_level_, uid)) return false;
        MapInfo desired(*map);
        desired.Add_Mob(monster);
        if (!desired.monsters_.count(uid) ||
            !desired.monster_identity_by_unique_id_.count(uid)) return false;
        std::vector<int> desired_boss_order(map_order_);
        desired_boss_order.push_back(uid);
        map->monsters_.swap(desired.monsters_);
        map->monster_identity_by_unique_id_.swap(desired.monster_identity_by_unique_id_);
        map->monster_order_.swap(desired.monster_order_);
        map->named_monster_count_ = desired.named_monster_count_;
        map->next_monster_unique_id_ = uid + 1;
        map_order_.swap(desired_boss_order);
        state.summoned = true;
        state.monster_uid = static_cast<uint16_t>(uid);
        state.monster_level = monster.monster_level_;
        LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
            "[SLOT_ESCAPE][BOSS_SUMMON] dungeon=2008 map=17085 key=0 monster=69257 uid=%d level=%d",
            uid, static_cast<int>(monster.monster_level_));
        user->Send(reply);
        return true;
    } catch (...) { return false; }
}

Dispatcher_FallenVillageSummon::Dispatcher_FallenVillageSummon()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}
Dispatcher_FallenVillageSummon::~Dispatcher_FallenVillageSummon() {}
int Dispatcher_FallenVillageSummon::dispatch_sig(CUser* user, PacketBuf& packet) {
    fallen_village::SummonRequest request = {};
    if (!fallen_village::ReadRequest(packet, request)) return 0;
    if (!user || !user->GetParty() ||
        !user->GetParty()->battle_field().HandleFallenVillageSummon(user, request))
        fallen_village::SendFailure(user, request);
    return 0;
}
int Dispatcher_FallenVillageSummon::read(PacketBuf&, MSG_BASE&) { return 0; }
int Dispatcher_FallenVillageSummon::process(CUser*, MSG_BASE&, ParamBase&) { return 0; }

Dispatcher_SlotEscapeSummonTimeLine::Dispatcher_SlotEscapeSummonTimeLine()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}
Dispatcher_SlotEscapeSummonTimeLine::~Dispatcher_SlotEscapeSummonTimeLine() {}
int Dispatcher_SlotEscapeSummonTimeLine::dispatch_sig(CUser* user, PacketBuf& packet) {
    int32_t phase_index = -1;
    if (!slot_escape::ReadRequest(packet, phase_index)) return 0;
    if (!user || !user->GetParty() ||
        !user->GetParty()->battle_field().HandleSlotEscapeSummonTimeLine(user, phase_index))
        slot_escape::SendFailure(user);
    return 0;
}
int Dispatcher_SlotEscapeSummonTimeLine::read(PacketBuf&, MSG_BASE&) { return 0; }
int Dispatcher_SlotEscapeSummonTimeLine::process(CUser*, MSG_BASE&, ParamBase&) { return 0; }
