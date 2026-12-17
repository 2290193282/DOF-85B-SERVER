#include "old_game/activity/schedule/blue_marble_runtime.h"

#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_guard.h"

// IDA_EA: 0x80D84B4
// IDA_NAME: _ZNK10BlueMarble22sendBlueMarbleRoomInfoEv
// DEMANGLED: BlueMarble::sendBlueMarbleRoomInfo(void)const
void BlueMarble::sendBlueMarbleRoomInfo() const {
    // The current CN client has no registered BLUE_MARBLE_ROOM_INFO
    // consumer.  Keep the server-side room state authoritative, but never
    // route this old body through the current numeric occupant.
}

// IDA_EA: 0x80D8600
// IDA_NAME: _ZNK10BlueMarble22sendBlueMarbleDiceInfoEi
// DEMANGLED: BlueMarble::sendBlueMarbleDiceInfo(int)const
void BlueMarble::sendBlueMarbleDiceInfo(int user_slot) const {
    (void)user_slot;
    // No current-CN BLUE_MARBLE_DICE_INFO reader is registered.
}

// IDA_EA: 0x80D86B2
// IDA_NAME: _ZNK10BlueMarble19sendStartBlueMarbleEv
// DEMANGLED: BlueMarble::sendStartBlueMarble(void)const
void BlueMarble::sendStartBlueMarble() const {
    // No current-CN BLUE_MARBLE_START reader is registered.
}

// IDA_EA: 0x80D8752
// IDA_NAME: _ZNK10BlueMarble20sendFinishBlueMarbleEv
// DEMANGLED: BlueMarble::sendFinishBlueMarble(void)const
void BlueMarble::sendFinishBlueMarble() const {
    // No current-CN BLUE_MARBLE_CLEAR_INFO reader is registered.
}

// IDA_EA: 0x80D8802
// IDA_NAME: _ZNK10BlueMarble23sendBoardZoneActionInfoEiij
// DEMANGLED: BlueMarble::sendBoardZoneActionInfo(int,int,unsigned int)const
void BlueMarble::sendBoardZoneActionInfo(int user_slot,
                                        int dungeon_index,
                                        unsigned int item_index) const {
    (void)user_slot;
    (void)dungeon_index;
    (void)item_index;
    // No current-CN BLUE_MARBLE_ACTION_INFO reader is registered.
}

// IDA_EA: 0x80D88C2
// IDA_NAME: _ZNK10BlueMarble18sendTileGiveUpInfoEi
// DEMANGLED: BlueMarble::sendTileGiveUpInfo(int)const
void BlueMarble::sendTileGiveUpInfo(int user_slot) const {
    (void)user_slot;
    // No current-CN BLUE_MARBLE_TILE_GIVE_UP_INFO reader is registered.
}

// IDA_EA: 0x80D8956
// IDA_NAME: _ZNK10BlueMarble18sendUpdateItemInfoEii
// DEMANGLED: BlueMarble::sendUpdateItemInfo(int,int)const
void BlueMarble::sendUpdateItemInfo(int user_slot, int inventory_slot) const {
    CUser* const user = users_[user_slot].getUser();
    if (!user) {
        return;
    }

    PacketGuard packet;
    packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                      ENUM_NOTIPACKET_UPDATE_ITEM_LIST);
    packet.put_byte(0);
    packet.put_short(1);
    CInventory* const inventory = user->getCurCharacInvenR();
    if (inventory &&
        inventory->MakeItemPacket(static_cast<INVEN_TYPE>(1),
                                  inventory_slot,
                                  packet) == 1 &&
        packet.finalize(true) != 0 && packet.is_finallized() &&
        packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE) {
        user->Send(packet);
    }
}

// IDA_EA: 0x80D99CE
// IDA_NAME: _ZNK10BlueMarble16sendToBlueMarbleER11PacketGuard
// DEMANGLED: BlueMarble::sendToBlueMarble(PacketGuard &)const
void BlueMarble::sendToBlueMarble(PacketGuard& packet) const {
    for (int slot = 0; slot < script_->info_script.player_max; ++slot) {
        CUser* const user = users_[slot].getUser();
        if (user) {
            user->Send(packet);
        }
    }
}
