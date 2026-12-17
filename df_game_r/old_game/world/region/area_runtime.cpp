#include "common/manager/user.h"
#include "common/manager/global_data.h"
#include "common/manager/server_utility.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/town/town_script.h"
#include "old_game/pvp/battlefield/pvp_assault.h"
#include "old_game/player/core/cuser.h"
#include "old_game/economy/equipment/upgrade_room.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/world/region/game_world.h"
#include "old_game/world/region/world_area_protocol.h"
#include "old_game/dungeon/raid/raid_manager.h"
#include "old_game/dungeon/raid/raid_town_runtime.h"
#include "old_game/world/region/village_attacked_runtime.h"
#include "infra/network/packet/packet_guard.h"

#include <algorithm>
#include <map>
#include <stdint.h>
#include <utility>
#include <vector>

namespace {

struct RaidTownPresence {
    raid::RaidUserIdentity identity;
    int raid_id;
};

// Departure recipients must use the old scope: LEAVE/KICK/DISBAND have
// already removed the active membership by the time the actor leaves town.
std::map<uint16_t, RaidTownPresence>& RaidTownPresences() {
    static std::map<uint16_t, RaidTownPresence> presences;
    return presences;
}

raid::RaidUserIdentity TownIdentity(CUser* user) {
    return user ? raid::RaidUserIdentity(user->get_acc_id(),
                                         user->get_charac_no(-1))
                : raid::RaidUserIdentity();
}

int ActiveTownRaid(CUser* user) {
    return raid::GetRaidManager().GetActiveRaidId(TownIdentity(user));
}

int PreviousTownRaid(CUser* user) {
    if (!user) return 0;
    const std::map<uint16_t, RaidTownPresence>::const_iterator it =
        RaidTownPresences().find(static_cast<uint16_t>(user->get_unique_id()));
    return it != RaidTownPresences().end() && it->second.identity == TownIdentity(user)
               ? it->second.raid_id : 0;
}

void ForgetTownPresence(CUser* user) {
    if (user) RaidTownPresences().erase(static_cast<uint16_t>(user->get_unique_id()));
}

void SendHiddenTownActor(CUser* owner, CUser* recipient) {
    if (!owner || !recipient || owner == recipient) return;
    const uint16_t uid = static_cast<uint16_t>(owner->get_unique_id());
    if (!village_object::SnapshotClientObjectOwnerState(recipient).IsEstablished(uid)) return;
    PacketGuard packet;
    world_area_protocol::UserAreaNotification notification = {};
    notification.unique_id = uid;
    notification.village_index = 19u;
    notification.area_index = 255u;
    notification.position_x = static_cast<uint16_t>(owner->get_posX());
    notification.position_y = static_cast<uint16_t>(owner->get_posY());
    notification.direction = static_cast<uint8_t>(owner->get_direction());
    notification.visibility_flags = static_cast<uint8_t>(owner->get_charac_visible_values());
    if (world_area_protocol::BuildUserAreaNotification(packet, notification)) recipient->Send(packet);
}

void HidePreviousTownCohort(Area* area, CUser* user) {
    const int old_raid = PreviousTownRaid(user);
    if (!area || old_raid <= 0) return;
    for (std::map<uint16_t, CUser*>::const_iterator it = area->users.begin();
         it != area->users.end(); ++it) {
        CUser* const other = it->second;
        if (other && other != user && PreviousTownRaid(other) == old_raid) {
            SendHiddenTownActor(user, other);
            SendHiddenTownActor(other, user);
        }
    }
    ForgetTownPresence(user);
}

bool SendAreaOwner(CUser* owner, CUser* recipient) {
    if (!owner || !recipient || !raid_town::CanSee(owner, recipient) ||
        (!owner->IsCurCharacVisible() && owner != recipient)) return false;
    PacketGuard packet;
    if (!packet.get() || packet.put_header(0, 2) != 1 ||
        packet.put_byte(0) != 1 || packet.put_short(1) != 1 ||
        owner->make_basic_info(packet, 0) != 1 ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        packet.finalize(true) == 0 || !packet.is_finallized() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) return false;
    const uint16_t uid = static_cast<uint16_t>(owner->get_unique_id());
    const int sent = recipient->Send(packet);
    village_object::EstablishDeliveredClientObjectOwners(recipient, &uid, 1u, sent);
    return sent == 1;
}

void EstablishTownAreaOwners(Area* area, CUser* entering) {
    // World login intentionally omits other raids' USERINFO. Establish each
    // newly visible actor before NOTI23/24, including on return to the lobby.
    if (!area || area->village_index != 19) return;
    for (std::map<uint16_t, CUser*>::const_iterator it = area->users.begin();
         it != area->users.end(); ++it) {
        CUser* const other = it->second;
        if (!other || other->get_state() <= 2) continue;
        if (!raid_town::CanSee(other, entering)) {
            // A previous visit to another raid may have established these
            // actors. NOTI24 is not relied on to purge that stale visibility.
            SendHiddenTownActor(other, entering);
            continue;
        }
        SendAreaOwner(other, entering);
        if (other != entering) SendAreaOwner(entering, other);
    }
}

bool SendAreaUsers(Area* area, CUser* user) {
    if (!area || !user ||
        static_cast<unsigned char>(user->getCurCharacVill()) !=
            area->village_index ||
        user->get_area(false) != area->area_index) {
        return false;
    }

    PacketGuard packet;
    std::vector<world_area_protocol::AreaUserEntry> entries;
    entries.reserve(area->users.size());

    for (std::map<uint16_t, CUser*>::iterator it = area->users.begin();
         it != area->users.end();
         ++it) {
        CUser* area_user = it->second;
        if (!area_user || !raid_town::CanSee(area_user, user)) {
            continue;
        }
        if (area_user->IsCurCharacVisible() || area_user == user) {
            world_area_protocol::AreaUserEntry entry = {};
            entry.unique_id =
                static_cast<uint16_t>(area_user->get_unique_id());
            entry.position_x =
                static_cast<uint16_t>(area_user->get_posX());
            entry.position_y =
                static_cast<uint16_t>(area_user->get_posY());
            entry.direction =
                static_cast<uint8_t>(area_user->get_direction());
            entry.visibility_flags = static_cast<uint8_t>(
                area_user->get_charac_visible_values());
            entries.push_back(entry);
        }
    }

    if (!world_area_protocol::BuildAreaUsersNotification(
            packet,
            static_cast<uint8_t>(area->village_index),
            static_cast<uint8_t>(user->get_area(true)),
            entries.empty() ? 0 : &entries[0],
            entries.size()) || user->Send(packet) != 1) {
        return false;
    }

    // The target NOTI24 handler only looks up existing client user objects;
    // it does not create them.  Owner establishment is tracked from delivered
    // USERINFO mode-0 records, so this area list intentionally has no owner
    // registry side effect.
    return true;
}


}  // namespace

namespace raid_town {

bool IsPrivateArea(int village, int area) {
    // Current CN12 PVF: town/battleship_raid.twn; anton.etc WAITING ROOM 19 2.
    // Town 20 is the separate normal Anton ship and must remain unaffected.
    return village == 19 && area == 2;
}

bool CanEnter(CUser* user, int village, int area) {
    return user && (!IsPrivateArea(village, area) || ActiveTownRaid(user) > 0);
}

bool CanSee(CUser* subject, CUser* recipient) {
    if (!subject || !recipient) return false;
    if (subject == recipient) return true;
    if (!IsPrivateArea(subject->getCurCharacVill(), subject->get_area(false)) &&
        !IsPrivateArea(recipient->getCurCharacVill(), recipient->get_area(false))) return true;
    const int raid_id = ActiveTownRaid(subject);
    return raid_id > 0 && raid_id == ActiveTownRaid(recipient);
}

void Broadcast(Area* area, CUser* subject, PacketGuard& packet) {
    if (!area || !subject) return;
    const bool private_area = IsPrivateArea(area->village_index, area->area_index);
    const int old_raid = private_area ? PreviousTownRaid(subject) : 0;
    const bool departure = area->users.find(
        static_cast<uint16_t>(subject->get_unique_id())) == area->users.end();
    const int active_raid = private_area && !departure ? ActiveTownRaid(subject) : 0;
    for (std::map<uint16_t, CUser*>::const_iterator it = area->users.begin();
         it != area->users.end(); ++it) {
        CUser* const recipient = it->second;
        if (recipient && recipient->get_state() > 2 &&
            (recipient == subject || !private_area ||
             (old_raid > 0 && old_raid == PreviousTownRaid(recipient) &&
              (departure || (active_raid == old_raid &&
                             active_raid == ActiveTownRaid(recipient)))))) {
            recipient->Send(packet);
        }
    }
}

bool PrepareInsert(CUser* user) {
    if (!user || CanEnter(user, user->getCurCharacVill(), user->get_area(false))) return false;
    // Login/reconnect or a dungeon return may bypass SET_USER_AREA. Restore
    // the public deck, away from the PVF portal rectangle x=1525..1575.
    user->set_area(1);
    user->set_trick_area(-1);
    user->set_position(1400, 400, 0);
    ForgetTownPresence(user);
    return true;
}

void Reconcile(CUser* excluded_user) {
    GameWorld* const world = G_GameWorld();
    if (!world || !world->check_valid_area(19, 2)) return;
    Village* const village = world->GetVillage(19);
    Area* const area = village ? village->getArea(2) : 0;
    if (!area) return;
    std::vector<CUser*> departed;
    for (std::map<uint16_t, CUser*>::const_iterator it = area->users.begin();
         it != area->users.end(); ++it) {
        CUser* const user = it->second;
        if (user && user != excluded_user && user->get_state() == 3 &&
            IsPrivateArea(user->getCurCharacVill(), user->get_area(false)) &&
            (ActiveTownRaid(user) == 0 || ActiveTownRaid(user) != PreviousTownRaid(user)))
            departed.push_back(user);
    }
    // Snapshot before mutation: move_area erases entries in area->users.
    for (size_t i = 0; i < departed.size(); ++i) {
        if (world->move_area(departed[i], 19, 1, 1400, 400, 0, false, 2, 19, 2) != 1) {
            // Do not move through an active trade/store. Revoke both sides'
            // already-rendered actors immediately, then retry safely on tick.
            HidePreviousTownCohort(area, departed[i]);
        }
    }
}

}  // namespace raid_town

// IDA_EA: 0x82343AA
// IDA_NAME: _ZN4Area18IsExistItemShopNPCEv
// DEMANGLED: Area::IsExistItemShopNPC(void)
int Area::IsExistItemShopNPC() {
    return has_item_shop_npc;
}

// IDA_EA: 0x86C214C
// IDA_NAME: _ZNK4Area6hasNPCEj
// DEMANGLED: Area::hasNPC(unsigned int)const
int Area::hasNPC(uint32_t npc_id) const {
    return std::find(npc_ids.begin(), npc_ids.end(),
                     static_cast<int>(npc_id)) != npc_ids.end();
}

// IDA_EA: 0x86C3162
// IDA_NAME: _ZNK4Area13IsMovalbeAreaEii
// DEMANGLED: Area::IsMovalbeArea(int,int)const
int Area::IsMovalbeArea(int target_village, int before_area) const {
    for (std::vector<std::pair<int, int> >::const_iterator it =
             movable_links.begin();
         it != movable_links.end(); ++it) {
        if (it->first == target_village && it->second == before_area) {
            return 1;
        }
    }
    return 0;
}

// IDA_EA: 0x86C31F2
// IDA_NAME: _ZNK4Area12GetUserCountEv
// DEMANGLED: Area::GetUserCount(void)const
int Area::GetUserCount() const {
    int count = 0;
    for (std::map<uint16_t, CUser*>::const_iterator it = users.begin();
         it != users.end(); ++it) {
        CUser* user = it->second;
        if (user && user->get_state() > 2) {
            ++count;
        }
    }
    return count;
}

// IDA_EA: 0x86C22F2
// IDA_NAME: Area_send_area_users_Noti24
// DEMANGLED: Area_send_area_users_Noti24
extern "C" {
void Area_send_area_users_Noti24(Area* area, CUser* user) {
    SendAreaUsers(area, user);
}
}  // extern "C"

// IDA_EA: 0x86C25A6
// IDA_NAME: _ZN4Area11insert_userEP5CUser
// DEMANGLED: Area::insert_user(CUser *)
void Area::insert_user(CUser* user) {
    if (raid_town::PrepareInsert(user)) {
        Village* const village = G_GameWorld()->getUserVillage(user);
        Area* const public_area = village ? village->getArea(1) : 0;
        if (public_area) public_area->insert_user(user);
        return;
    }
    PacketGuard packet;

    if (town_area_type == TOWN_AREA_GATE) {
        user->set_state(3);
        world_area_protocol::AreaUserEntry entry = {};
        entry.unique_id = static_cast<uint16_t>(user->get_unique_id());
        entry.position_x = static_cast<uint16_t>(user->get_posX());
        entry.position_y = static_cast<uint16_t>(user->get_posY());
        entry.direction = static_cast<uint8_t>(user->get_direction());
        entry.visibility_flags =
            static_cast<uint8_t>(user->get_charac_visible_values());
        const bool built = world_area_protocol::BuildAreaUsersNotification(
            packet,
            static_cast<uint8_t>(village_index),
            static_cast<uint8_t>(user->get_area(true)),
            &entry,
            1u);
        const int sent = built ? user->Send(packet) : 0;
        LogManager::logFormat(
            1,
            "area_runtime.cpp",
            "void Area::insert_user(CUser*)",
            0,
            "[WORLD_RETURN][GATE_AREA_USERS] uid=%d village=%d area=%d "
            "built=%d sent=%d state=%d",
            user->GetUID(),
            village_index,
            user->get_area(true),
            built ? 1 : 0,
            sent,
            user->get_state());
        return;
    }

    if (town_area_type == TOWN_AREA_FISHING_PLACE) {
        user->set_state(4);
    } else {
        user->set_state(3);
    }

    const uint16_t unique_id =
        static_cast<uint16_t>(user->get_unique_id());
    if (users.find(unique_id) != users.end()) {
        LogManager::logFormat(
            1,
            "world.cpp",
            "void Area::insert_user(CUser*)",
            0x1A7,
            "m_UsersInArea.find(%d)",
            static_cast<int>(unique_id));
        return;
    }

    users.insert(std::make_pair(unique_id, user));
    if (raid_town::IsPrivateArea(village_index, area_index)) {
        RaidTownPresence presence;
        presence.identity = TownIdentity(user);
        presence.raid_id = ActiveTownRaid(user);
        RaidTownPresences()[unique_id] = presence;
    } else {
        ForgetTownPresence(user);
    }
    EstablishTownAreaOwners(this, user);
    world_area_protocol::UserAreaNotification notification;
    notification.unique_id = unique_id;
    notification.village_index = static_cast<uint8_t>(village_index);
    notification.area_index =
        static_cast<uint8_t>(user->get_area(true));
    notification.position_x = static_cast<uint16_t>(user->get_posX());
    notification.position_y = static_cast<uint16_t>(user->get_posY());
    notification.direction = static_cast<uint8_t>(user->get_direction());
    notification.visibility_flags =
        static_cast<uint8_t>(user->get_charac_visible_values());
    world_area_protocol::BuildUserAreaNotification(packet, notification);

    if (user->IsCurCharacVisible()) {
        raid_town::Broadcast(this, user, packet);
    } else {
        user->Send(packet);
    }
    SendAreaUsers(this, user);
    village_object::ClientObjectOwnerState client_owner_state =
        village_object::SnapshotClientObjectOwnerState(user);
    if (raid_town::IsPrivateArea(village_index, area_index)) {
        village_object::ClientObjectOwnerState visible_owners;
        for (std::map<uint16_t, CUser*>::const_iterator it = users.begin();
             it != users.end(); ++it) {
            if (raid_town::CanSee(it->second, user) && client_owner_state.IsEstablished(it->first))
                visible_owners.RecordDeliveredOwners(&it->first, 1u, 1);
        }
        // A prior public-deck visit can leave foreign owners in the client's
        // registry. Do not project their stalls/area objects on this deck.
        client_owner_state = visible_owners;
    }

    pvp_assault::GetInstanceAssaultMgr()->OnMoveArea(user);
    std::vector<village_object::IObject*> serialized_area_objects;
    GlobalData::s_villageObjectMgr->on_move_area(
        user, client_owner_state, serialized_area_objects);
    private_store::GetInstancePrivateStoreMgr()->SendPrivateStoreList(
        user, client_owner_state, serialized_area_objects);
    GlobalData::s_villageMonsterMgr->OnMoveArea(user);
}

// IDA_EA: 0x86C2A38
// IDA_NAME: _ZN4Area11delete_userEP5CUser
// DEMANGLED: Area::delete_user(CUser *)
void Area::delete_user(CUser* user) {
    if (town_area_type == TOWN_AREA_GATE) {
        return;
    }

    const uint16_t unique_id =
        static_cast<uint16_t>(user->get_unique_id());
    users.erase(unique_id);

    PacketGuard packet;
    world_area_protocol::UserAreaNotification notification;
    notification.unique_id = unique_id;
    notification.village_index =
        static_cast<uint8_t>(user->getCurCharacVill());
    notification.area_index =
        static_cast<uint8_t>(user->get_area(true));
    // A public-deck observer must not receive the private destination. The
    // destination area's insert publishes the real position to its cohort.
    if (!raid_town::IsPrivateArea(village_index, area_index) &&
        raid_town::IsPrivateArea(user->getCurCharacVill(), user->get_area(false)))
        notification.area_index = 255u;
    notification.position_x = static_cast<uint16_t>(user->get_posX());
    notification.position_y = static_cast<uint16_t>(user->get_posY());
    notification.direction = static_cast<uint8_t>(user->get_direction());
    notification.visibility_flags =
        static_cast<uint8_t>(user->get_charac_visible_values());
    world_area_protocol::BuildUserAreaNotification(packet, notification);
    if (user->IsCurCharacVisible()) {
        raid_town::Broadcast(this, user, packet);
    } else {
        user->Send(packet);
    }
    ForgetTownPresence(user);
}

// IDA_EA: 0x86C2BE4
// IDA_NAME: _ZN4Area10erase_userEP5CUser
// DEMANGLED: Area::erase_user(CUser *)
int Area::erase_user(CUser* user) {
    if (town_area_type == TOWN_AREA_GATE) {
        return static_cast<int>(town_area_type);
    }

    // Every caller of erase_user is an authoritative departure from the
    // current town-area container (dungeon/PvP/WarRoom/altar/world leave).
    // Upgrade Room sessions cannot survive that boundary.
    upgrade_room::OnUserDisconnect(user);

    const uint16_t unique_id =
        static_cast<uint16_t>(user->get_unique_id());
    const int erased = static_cast<int>(users.erase(unique_id));
    if (raid_town::IsPrivateArea(village_index, area_index) && user->IsCurCharacVisible()) {
        PacketGuard departure;
        world_area_protocol::UserAreaNotification notification = {};
        notification.unique_id = unique_id;
        notification.village_index = static_cast<uint8_t>(village_index);
        notification.area_index = 255u;
        notification.position_x = static_cast<uint16_t>(user->get_posX());
        notification.position_y = static_cast<uint16_t>(user->get_posY());
        notification.direction = static_cast<uint8_t>(user->get_direction());
        notification.visibility_flags = static_cast<uint8_t>(user->get_charac_visible_values());
        if (world_area_protocol::BuildUserAreaNotification(departure, notification))
            raid_town::Broadcast(this, user, departure);
    }
    ForgetTownPresence(user);
    return erased;
}

// IDA_EA: 0x86C2D2A
// IDA_NAME: _ZN4Area11send_to_allER11PacketGuard
// DEMANGLED: Area::send_to_all(PacketGuard &)
bool Area::send_to_all(PacketGuard& packet) {
    bool sent = false;
    for (std::map<uint16_t, CUser*>::iterator it = users.begin();
         it != users.end();
         ++it) {
        CUser* user = it->second;
        if (user && user->get_state() > 2) {
            user->Send(packet);
            sent = true;
        }
    }
    return sent;
}

// IDA_EA: 0x86C2E1E
// IDA_NAME: _ZN4Area10send_groupER11PacketGuardP7CBelong
// DEMANGLED: Area::send_group(PacketGuard &,CBelong *)
bool Area::send_group(PacketGuard& packet, CBelong* group) {
    for (std::map<uint16_t, CUser*>::iterator it = users.begin();
         it != users.end();
         ++it) {
        CUser* user = it->second;
        if (user && user->get_state() > 2 && group->IsRight(user)) {
            user->Send(packet);
        }
    }

    // The original returns the final iterator comparison, which is false once
    // the complete recipient set has been traversed.
    return false;
}

// IDA_EA: 0x86C305E
// IDA_NAME: _ZN4Area16get_user_id_listERSt6vectorItSaItEE
// DEMANGLED: Area::get_user_id_list(std::vector<unsigned short,std::allocator<unsigned short>> &)
bool Area::get_user_id_list(std::vector<uint16_t>& user_ids) {
    bool inserted = false;
    for (std::map<uint16_t, CUser*>::iterator it = users.begin();
         it != users.end();
         ++it) {
        CUser* user = it->second;
        if (user && user->get_state() > 2) {
            user_ids.push_back(static_cast<uint16_t>(user->get_unique_id()));
            inserted = true;
        }
    }
    return inserted;
}

// IDA_EA: 0x86D238E
// IDA_NAME: _ZN4Area14get_area_indexEv
// DEMANGLED: Area::get_area_index(void)
int Area::get_area_index() {
    return area_index;
}

// IDA_EA: 0x86D2398
// IDA_NAME: _ZN4Area19get_world_map_indexEv
// DEMANGLED: Area::get_world_map_index(void)
int Area::get_world_map_index() {
    return world_map_index;
}
