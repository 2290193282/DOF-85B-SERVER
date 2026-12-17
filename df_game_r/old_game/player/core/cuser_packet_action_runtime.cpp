#include "common/manager/data_manager.h"
#include "old_game/economy/inventory/item.h"
#include "common/manager/user.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_guard.h"

CDataManager* G_CDataManager();

// IDA_EA: 0x8656808
// IDA_NAME: _ZN5CUser8SendCoinEv
// DEMANGLED: CUser::SendCoin(void)
void CUser::SendCoin() {
    if (!getCurCharacR()) {
        return;
    }

    PacketGuard packet;
    packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                      ENUM_NOTIPACKET_UPDATE_ITEM_LIST);
    packet.put_byte(0);
    packet.put_short(1);
    CInventory* inventory =
        reinterpret_cast<CInventory*>(getCurCharacInvenR());
    if (inventory->MakeItemPacket(static_cast<INVEN_TYPE>(1), 1, packet) ==
            1 &&
        packet.finalize(1) != 0 && packet.is_finallized() &&
        packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE) {
        Send(packet);
    }
}

// IDA_EA: 0x867C110
// IDA_NAME: _ZN5CUser23SendCmdErrorPacket2ByteE14ENUM_CMDPACKETt
// DEMANGLED: CUser::SendCmdErrorPacket2Byte(ENUM_CMDPACKET,unsigned short)
bool CUser::SendCmdErrorPacket2Byte(ENUM_CMDPACKET command,
                                    unsigned short error) {
    // Retired wire producer. Keep the recovered symbol for link ABI only;
    // the CN common envelope reads u8 success + u8 error at FC77C5/FC7B4C.
    // This API has no command-specific response context, so it cannot safely
    // translate a wide error or synthesize CMD64's remaining fields. Its
    // former callers must use their dedicated CN error writer instead.
    (void)command;
    (void)error;
    return false;
}

// IDA_EA: 0x868F60E
// IDA_NAME: _ZN5CUser26verifyStackableItemProcessEN15StackableAction4TypeEPK5CItem
// DEMANGLED: CUser::verifyStackableItemProcess(StackableAction::Type,CItem const*)
bool CUser::verifyStackableItemProcess(StackableAction::Type action,
                                       const CItem* item) {
    if (!item) {
        return 0;
    }
    if (item->is_stackable() != 1) {
        return 0;
    }
    CStackableItem* stackable = const_cast<CStackableItem*>(
        reinterpret_cast<const CStackableItem*>(item));
    if (!stackable->verifyStackableAction(action)) {
        return 0;
    }
    if (stackable->verifyUsablePlace(this)) {
        return stackable->verifyUsableServerType();
    }
    return 0;
}

// IDA_EA: 0x868F69A
// IDA_NAME: _ZN5CUser30verifyStackableItemActionPlaceEN15StackableAction4TypeEPK5CItem
// DEMANGLED: CUser::verifyStackableItemActionPlace(StackableAction::Type,CItem const*)
bool CUser::verifyStackableItemActionPlace(StackableAction::Type action,
                                           const CItem* item) {
    return verifyStackableItemProcess(action, item);
}

// IDA_EA: 0x868F6BC
// IDA_NAME: _ZN5CUser30verifyStackableItemActionPlaceEN15StackableAction4TypeEj
// DEMANGLED: CUser::verifyStackableItemActionPlace(StackableAction::Type,unsigned int)
bool CUser::verifyStackableItemActionPlace(StackableAction::Type action,
                                           unsigned int item_id) {
    CItem* item = G_CDataManager()->find_item(static_cast<int>(item_id));
    return verifyStackableItemProcess(action, item);
}
