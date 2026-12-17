#include "old_game/pvp/battlefield/battle_field.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "old_game/social/party/party.h"
#include "old_game/player/core/cuser.h"
#include "old_game/dungeon/notification/dungeon_notification_contracts.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/log/format/log_manager.h"

namespace {

bool IsAuthoredGhentFixedGate(const CDungeon* dungeon) {
    if (!dungeon || dungeon->get_index() != 2005) return false;
    const DungeonBossRoomEntranceConfig& config =
        dungeon->getBossRoomEntranceConfig();
    if (!config.present || config.no_check_enter_boss_room ||
        config.entry_condition.condition_type != DUNGEON_BOSS_ENTRY_CONDITION_TIME ||
        config.entry_condition.time_condition_parameters.size() != 1u ||
        config.entry_condition.time_condition_parameters[0] != 0 ||
        config.clear_condition.condition_type != DUNGEON_BOSS_CLEAR_CONDITION_HUNT_MONSTER ||
        config.clear_condition.hunt_monsters.size() != 2u) return false;
    const int targets[2] = {69201, 69210};
    for (unsigned int i = 0; i < 2; ++i) {
        const DungeonBossRoomHuntMonsterCondition& row =
            config.clear_condition.hunt_monsters[i];
        if (row.monster_id != targets[i] || row.condition_count != 0 ||
            row.condition_status != 2) return false;
    }
    return true;
}

bool SendFixedGateCompletion(CParty* party, PacketGuard& packet) {
    CUser* const controller = party ? party->getManager() : 0;
    if (!controller || controller->GetParty() != party ||
        controller->get_state() != 5 || party->get_state() != 2) return false;
    bool seated = false;
    for (int seat = 0; seat < 4; ++seat) {
        if (static_cast<unsigned char>(party->_checkValidUser(seat)) &&
            party->get_user(seat) == controller) seated = true;
    }
    // Legacy send_to_party returns false even after sending to everyone.
    // A real controller queue acceptance is the relevant result here.
    if (!seated || controller->Send(packet) <= 0) return false;
    for (int seat = 0; seat < 4; ++seat) {
        if (!static_cast<unsigned char>(party->_checkValidUser(seat))) continue;
        CUser* const member = party->get_user(seat);
        if (member && member != controller && member->GetParty() == party)
            member->Send(packet);
    }
    return true;
}

}  // namespace

void CBattle_Field::UpdateFixedBossGate(int committed_monster_id) {
    if (!party_ || !IsAuthoredGhentFixedGate(dungeon_) ||
        dungeon_index_ != 2005 || instance_dungeon_mode_ != 0 ||
        party_->get_state() != 2 || !GetCurrentMapInfo() ||
        boss_room_conditions_.size() != 2u) return;
    const int targets[2] = {69201, 69210};
    for (unsigned int i = 0; i < 2; ++i) {
        const stConditionEnterBossRoomStatus_t& row = boss_room_conditions_[i];
        if (row.condition_type != targets[i] || row.status != 2 ||
            !row.condition_values.empty() || row.boss_room_id < 0 ||
            row.boss_room_id > row.status) return;
    }
    if (committed_monster_id != 0 && committed_monster_id != targets[0] &&
        committed_monster_id != targets[1]) return;

    bool changed = false;
    if (committed_monster_id != 0) {
        for (unsigned int i = 0; i < 2; ++i) {
            stConditionEnterBossRoomStatus_t& row = boss_room_conditions_[i];
            if (row.condition_type == committed_monster_id &&
                row.boss_room_id < row.status) {
                ++row.boss_room_id;
                changed = true;
            }
        }
        if (!changed) return;
    }
    const bool complete = boss_room_conditions_[0].boss_room_id == 2 &&
                          boss_room_conditions_[1].boss_room_id == 2;
    bool sent = false;
    if (complete) {
        PacketGuard packet;
        const dungeon::notification::CompleteConditionPassGateNotification message = {0, 1};
        if (packet.get() && dungeon::notification::BuildCompleteConditionPassGateNotification(
                *packet.get(), message)) sent = SendFixedGateCompletion(party_, packet);
    }
    // At most four target-kill records and one completed-state record per
    // later map entry.  Valid kills remain committed if a send fails; the
    // next room's NOTI29 path republishes the idempotent completed flag.
    if (changed || complete) {
        LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
            "[GHENT_FIXED_GATE][PROGRESS] map=%d target=%d counts=%d/2,%d/2 complete=%d sent=%d",
            GetCurrentMapInfo()->map_index_, committed_monster_id,
            boss_room_conditions_[0].boss_room_id,
            boss_room_conditions_[1].boss_room_id, complete ? 1 : 0, sent ? 1 : 0);
    }
}
