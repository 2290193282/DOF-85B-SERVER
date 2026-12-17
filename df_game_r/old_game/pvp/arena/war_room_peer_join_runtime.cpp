#include "old_game/pvp/battlefield/war_room.h"

#include "common/config.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "common/manager/global_data.h"
#include "infra/security/policy/hack_analyzer_public_abi.h"
#include "old_game/pvp/battlefield/war_area_counter.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/dungeon/instance/dungeon_entrance_log.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/party/peer_party_protocol.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "common/manager/system_time.h"

// IDA_EA: 0x86BACAE
// IDA_NAME: _ZN7WarRoom10IsJoinableEP5CUser
// DEMANGLED: WarRoom::IsJoinable(CUser *)
int WarRoom::IsJoinable(CUser* user) {
    const int state = GetState();
    if (state == 4 || state == 3 || state == -1 || state == 2) return 19;
    if (user->isCompetitionMercenary()) return 21;

    const WarAreaCounter* const counter =
        G_CDataManager()->get_war_area_counter();
    if (user->getCurCharacMoney() < counter->door_fee[room_level_]) return 10;
    if (!user->CheckFatigue()) return 67;

    const int level = user->get_charac_level();
    switch (room_mode_) {
    case 2:
        if (level <= 19 || level > 29) return 14;
        break;
    case 3:
        if (level <= 29 || level > 39) return 14;
        break;
    case 4:
        if (level <= 39 || level > 49) return 14;
        break;
    case 5:
        if (level <= 49 || level > 59) return 14;
        break;
    case 6:
        if (level <= 59 ||
            level > oldsrv::config::kCharacterLevelMaximum) {
            return 14;
        }
        break;
    default:
        return 14;
    }

    UpdateBanList();
    if (IsBanUser(user)) return 30;
    for (int slot = 0; slot <= 5; ++slot) {
        if (!war_field_.room_users_[slot] &&
            war_field_.seat_states_[slot] == 255) {
            return 0;
        }
    }
    return 4;
}

// IDA_EA: 0x86BAE9A
// IDA_NAME: _ZN7WarRoom4JoinEP5CUserRi
// DEMANGLED: WarRoom::Join(CUser *,int &)
int WarRoom::Join(CUser* user, int& slot_out) {
    const int waiter_count = GetWaiterCount();
    int joined_slot = -1;
    for (int slot = 0; slot <= 5; ++slot) {
        if (!war_field_.room_users_[slot] &&
            war_field_.seat_states_[slot] == 255) {
            joined_slot = slot;
            break;
        }
    }
    if (joined_slot == -1) return 4;

    PacketGuard existing_basic_info_packet;
    PacketGuard existing_peer_info_packet;
    PacketGuard joined_basic_info_packet;
    PacketGuard joined_peer_info_packet;
    PacketGuard joined_slot_packet;
    PacketGuard response_packet;
    if (existing_basic_info_packet.put_header(0, 2) != 1 ||
        existing_peer_info_packet.put_header(
            0, ENUM_NOTIPACKET_USER_UDP_IP_PORT) != 1 ||
        existing_basic_info_packet.put_byte(1) != 1 ||
        existing_basic_info_packet.put_short(waiter_count) != 1 ||
        existing_peer_info_packet.put_byte(waiter_count) != 1) {
        return 4;
    }

    for (int slot = 0; slot <= 5; ++slot) {
        CUser* const occupant = war_field_.room_users_[slot];
        if (!occupant) continue;
        occupant->make_basic_info(existing_basic_info_packet, 1);
        peer_party_protocol::AppendUserUdpEndpoint(
            existing_peer_info_packet, occupant);
    }
    if (existing_basic_info_packet.getLastError() != 0 ||
        existing_peer_info_packet.getLastError() != 0 ||
        !existing_basic_info_packet.finalize(true) ||
        !existing_peer_info_packet.finalize(true)) {
        return 4;
    }

    if (joined_basic_info_packet.put_header(0, 2) != 1 ||
        joined_basic_info_packet.put_byte(1) != 1 ||
        joined_basic_info_packet.put_short(1) != 1) {
        return 4;
    }
    user->make_basic_info(joined_basic_info_packet, 1);
    if (joined_basic_info_packet.getLastError() != 0 ||
        !joined_basic_info_packet.finalize(true)) {
        return 4;
    }

    if (joined_peer_info_packet.put_header(
            0, ENUM_NOTIPACKET_USER_UDP_IP_PORT) != 1 ||
        joined_peer_info_packet.put_byte(1) != 1) {
        return 4;
    }
    peer_party_protocol::AppendUserUdpEndpoint(joined_peer_info_packet, user);
    if (joined_peer_info_packet.getLastError() != 0 ||
        !joined_peer_info_packet.finalize(true)) {
        return 4;
    }

    if (joined_slot_packet.put_header(
            0, ENUM_NOTIPACKET_WARROOM_SEAT_STATE) != 1 ||
        joined_slot_packet.put_short(room_index_) != 1 ||
        joined_slot_packet.put_byte(1) != 1 ||
        joined_slot_packet.put_byte(joined_slot) != 1 ||
        joined_slot_packet.put_byte(0) != 1 ||
        joined_slot_packet.put_short(user->get_unique_id()) != 1 ||
        !joined_slot_packet.finalize(true)) {
        return 4;
    }

    const uint16_t current_second = static_cast<uint16_t>(
        GlobalData::s_systemTime_.getCurSec());
    if (response_packet.put_header(1, ENUM_CMDPACKET_ENTER_WARROOM) != 1 ||
        response_packet.put_byte(1) != 1 ||
        response_packet.put_int(user->getCurCharacMoney()) != 1 ||
        response_packet.put_short(
            current_second -
            static_cast<uint16_t>(war_field_.battle_started_at_sec_)) != 1 ||
        !response_packet.finalize(true)) {
        return 4;
    }

    // Every packet visible to the join transition is now immutable.  Only
    // here may authoritative membership and the user's room index change.
    war_field_.room_users_[joined_slot] = user;
    war_field_.seat_states_[joined_slot] = 0;
    war_field_.live_flags_[joined_slot] = 1;
    user->SetWarRoomIndex(static_cast<short>(room_index_));
    slot_out = joined_slot;

    user->Send(existing_basic_info_packet);
    user->Send(existing_peer_info_packet);
    if (war_field_.dungeon_) {
        user->history_log().EnterDungeon(
            war_field_.dungeon_->GetDungeonName(), room_mode_, "", 0);
    }
    SendToRoom(joined_basic_info_packet);
    SendToRoom(joined_peer_info_packet);
    G_GameWorld()->send_all(joined_slot_packet);
    user->Send(response_packet);
    return 0;
}

// IDA_EA: 0x86BD6D4
// IDA_NAME: _ZN7WarRoom5StartEv
// DEMANGLED: WarRoom::Start(void)
void WarRoom::Start() {
    PacketGuard packet;
    if (packet.put_header(0, ENUM_NOTIPACKET_START_WARROOM) != 1 ||
        !packet.finalize(true)) {
        return;
    }
    for (int slot = 0; slot <= 5; ++slot) {
        CUser* const user = war_field_.room_users_[slot];
        if (!user) continue;

        user->Send(packet);
        if (war_field_.dungeon_) {
            GetInstanceDungeonEntranceLog()->IncrementDungeonEntrance(
                war_field_.dungeon_->get_index(), false);
        }
    }
    ChangeState(static_cast<WARROOM_STATE>(1));
    for (int slot = 0; slot <= 5; ++slot) {
        CUser* const user = war_field_.room_users_[slot];
        if (user) user->getHackAnalyzer()->beginCollectHackInfo(user);
    }
}
