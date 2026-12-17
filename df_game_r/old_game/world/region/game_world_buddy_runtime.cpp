#include "old_game/world/region/game_world.h"

#include "old_game/player/core/cuser.h"
#include "old_game/social/friend/friend_wire.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

// IDA_EA: 0x86C8694
// IDA_NAME: _ZN9GameWorld20send_buddy_conn_listEjP9BuddyListi
// DEMANGLED: GameWorld::send_buddy_conn_list(unsigned int,BuddyList *,int)
void GameWorld::send_buddy_conn_list(unsigned int account_id,
                                     BuddyList* buddy_list,
                                     int count) {
    if (!friend_wire::ValidateBuddyConnectionRecords(buddy_list, count)) {
        return;
    }
    CUser* const user = find_user_from_world_byaccid(account_id);
    if (user) {
        PacketGuard packet;
        if (friend_wire::WriteBuddyConnectionList(
                packet,
                ENUM_NOTIPACKET_BUDDY_CONN_LIST,
                buddy_list,
                count) &&
            packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE) {
            user->Send(packet);
        }
    }
}
