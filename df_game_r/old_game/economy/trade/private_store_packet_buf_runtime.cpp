#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/economy/trade/private_store_notification_projection.h"
#include "old_game/economy/trade/private_store_notifications.h"

#include <cstring>

#include "common/manager/os_api.h"
#include "old_game/economy/equipment/item_option.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/equipment/avatar_equipment_value_types.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"

namespace private_store {

namespace {

bool PutPrivateStoreItemDetails(CPacketBufPrivate& packet,
                                CInventory* inventory,
                                const Inven_Item& item) {
    if (!inventory ||
        packet.put_byte(item.amplify_option_.getAbilityType()) != 1 ||
        packet.put_byte(item.amplify_option_.GetLock()) != 1 ||
        packet.put_short(item.amplify_option_.getAbilityValue()) != 1) {
        return false;
    }
    if (item.item_category_ == 8) {
        const WongWork::CAvatarItemMgr* const avatar_manager =
            inventory->GetAvatarItemMgrR();
        if (!avatar_manager) return false;
        const stAvatarEmblemInfo_t* const jewel =
            avatar_manager->getJewelSocketData(item.get_add_info());
        stAvatarEmblemInfo_t empty_jewel;
        empty_jewel.init();
        const stAvatarExpansionInfo_t* const expansion =
            avatar_manager->GetExpansionInfo(item.get_add_info());
        stAvatarExpansionInfo_t empty_expansion;
        empty_expansion.init();
        if (packet.put_int(30) != 1 ||
            packet.put_binary(reinterpret_cast<const char*>(
                                  jewel ? jewel : &empty_jewel),
                              30) != 1 ||
            packet.put_int(4) != 1 ||
            packet.put_binary(reinterpret_cast<const char*>(
                                  expansion ? expansion : &empty_expansion),
                              4) != 1) {
            return false;
        }
    }
    return packet.put_standard_item_tail(item) == 1;
}

}  // namespace

// IDA_EA: 0x85CB972
// IDA_NAME: _ZN13private_store17CPacketBufPrivateC2Ev
CPacketBufPrivate::CPacketBufPrivate() : PacketGuard() {}

// IDA_EA: 0x85CB986
int CPacketBufPrivate::MakeCmdpacketCreatePrivateStore() {
    clear();
    put_header(1, ENUM_CMDPACKET_CREATE_PRIVATE_STORE);
    put_byte(1);
    return finalize(true);
}

// IDA_EA: 0x85CB9DA
int CPacketBufPrivate::MakeNotipacketCreatePrivateStore(
    uint16_t seller_index, PrivateStorePos& position, bool doll_created) {
    return BuildCreatePrivateStoreNotification(
        *this, seller_index, position.zone.village, position.zone.area,
        static_cast<uint16_t>(position.x),
        static_cast<uint16_t>(position.y), doll_created) ? 1 : 0;
}

// IDA_EA: 0x85CBAD8
int CPacketBufPrivate::MakeCmdpacketRemovePrivateStore() {
    clear();
    put_header(1, ENUM_CMDPACKET_REMOVE_PRIVATE_STORE);
    put_byte(1);
    return finalize(true);
}

// IDA_EA: 0x85CBB2C
int CPacketBufPrivate::MakeNotipacketRemovePrivateStore(uint16_t seller_index) {
    return BuildRemovePrivateStoreNotification(*this, seller_index) ? 1 : 0;
}

// IDA_EA: 0x85CBB88
int CPacketBufPrivate::MakeNotipacketForceRemovePrivateStore() {
    return BuildForceRemovePrivateStoreNotification(*this) ? 1 : 0;
}

// IDA_EA: 0x85CBBCA
int CPacketBufPrivate::MakeCmdpacketCompleteDisplay(bool doll_created) {
    clear();
    put_header(1, ENUM_CMDPACKET_COMPLETE_DISPLAY);
    put_byte(1);
    put_byte(doll_created ? 1 : 0);
    return finalize(true);
}

// IDA_EA: 0x85CBC52
int CPacketBufPrivate::MakeNotipacketCompleteDisplay(
    uint16_t seller_index, std::string& display_name, bool /*doll_created*/) {
    return BuildCompletePrivateStoreDisplayNotification(
        *this, seller_index, display_name.c_str(), display_name.length()) ? 1 : 0;
}

// IDA_EA: 0x85CBD38
int CPacketBufPrivate::MakeCmdpacketBuyPrivateStoreItem(
    CUser* user,
    Inven_Item& item,
    int /*arg4*/,
    int /*arg5*/,
    int slot,
    int item_add_info) {
    clear();
    put_header(1, ENUM_CMDPACKET_BUY_PRIVATE_STORE_ITEM);
    put_byte(1);
    CInventory* const inventory = user->getCurCharacInvenR();
    put_int(inventory->get_money());
    put_int(user->GetWinPoint());
    put_int(user->GetCera());
    put_short(slot);
    put_int(item.item_id_);
    const int date_time_tick = OS_API::GetDateTimeTick();

    if (item.item_category_ == 8) {
        const WongWork::CAvatarItemMgr* const avatar_manager =
            inventory->GetAvatarItemMgrR();
        put_int(avatar_manager->GetRemainDate(item_add_info,
                                               date_time_tick));
    } else {
        put_int(item_add_info);
    }

    put_byte(item.GetItemAttr());
    put_short(item.avatar_select_);
    put_int(item.item_category_ == 1u
                ? item.GetEnchantCardId() : item.extend_info_);
    if (!PutPrivateStoreItemDetails(*this, inventory, item)) return 0;
    return finalize(true);
}

// IDA_EA: 0x85CBFEA
int CPacketBufPrivate::MakeNotipacketBuyPrivateStoreItem(
    CUser* user,
    int purchased_item_id,
    int store_item_slot,
    int purchased_item_count,
    const char* buyer_name,
    int total_price,
    int commission) {
    if (!user || !user->getCurCharacInvenR() || !buyer_name) {
        return 0;
    }
    const size_t buyer_name_length = std::strlen(buyer_name);
    return BuildBuyPrivateStoreItemSuccessNotification(
        *this, user->getCurCharacInvenR()->get_money(), purchased_item_id,
        static_cast<uint16_t>(store_item_slot), purchased_item_count,
        buyer_name, buyer_name_length, total_price, commission) ? 1 : 0;
}

// IDA_EA: 0x85CC0FA
int CPacketBufPrivate::MakeNotipacketPrivateStoreItem(int store_item_slot,
                                                     int sold_item_count) {
    return BuildPrivateStoreItemDeltaNotification(
        *this, static_cast<uint16_t>(store_item_slot), sold_item_count) ? 1 : 0;
}

// IDA_EA: 0x85CC160
int CPacketBufPrivate::MakeCmdpacketEnterPrivateStore(
    CUser* user, uint16_t seller_index, std::vector<PrivateStoreItem>& items) {
    clear();
    put_header(1, ENUM_CMDPACKET_ENTER_PRIVATE_STORE);
    put_byte(1);
    put_short(seller_index);
    int count_index = get_index();
    put_byte(0);

    const int date_time_tick = OS_API::GetDateTimeTick();
    int count = 0;
    for (int index = 0; index <= 13; ++index) {
        PrivateStoreItem& stored_item = items[index];
        if (stored_item.GetState() != 3) continue;

        const Inven_Item& item = stored_item.item;
        put_short(index);
        put_int(stored_item.price);
        put_int(item.item_id_);
        if (item.item_category_ == 8) {
            const WongWork::CAvatarItemMgr* const avatar_manager =
                user->getCurCharacInvenR()->GetAvatarItemMgrR();
            put_int(avatar_manager->GetRemainDate(item.get_add_info(),
                                                   date_time_tick));
        } else {
            put_int(item.get_add_info());
        }
        put_byte(item.GetItemAttr());
        put_short(item.avatar_select_);
        put_int(item.item_category_ == 1u
                    ? item.GetEnchantCardId() : item.extend_info_);
        if (!PutPrivateStoreItemDetails(
                *this, user->getCurCharacInvenR(), item)) {
            return 0;
        }
        ++count;
    }
    put_byte(count_index, count);
    return finalize(true);
}

// IDA_EA: 0x85CC568
int CPacketBufPrivate::MakeCmdpacketExitPrivateStore() {
    clear();
    put_header(1, ENUM_CMDPACKET_EXIT_PRIVATE_STORE);
    put_byte(1);
    return finalize(true);
}

// IDA_EA: 0x85CC5BC
int CPacketBufPrivate::MakeNotipacketPrivateStoreInfo(SIG_PRIVATE_STORE* payload) {
    if (!payload) {
        return -1;
    }
    PrivateStoreInfoNotification projected = {};
    if (!ProjectPrivateStoreInfoNotification(*payload, &projected) ||
        !BuildPrivateStoreInfoNotification(*this, projected)) {
        return -1;
    }
    return projected.listed_item_count;
}

// IDA_EA: 0x85CC7DC
int CPacketBufPrivate::MakeCmdpacketMoveToGate() {
    clear();
    put_header(1, ENUM_CMDPACKET_MOVE_TO_GATE);
    put_byte(1);
    return finalize(true);
}

// IDA_EA: 0x85CC830
int CPacketBufPrivate::MakeErrorReturnPacket(
    int packet_class, int packet_id, int error_code) {
    if (packet_class == ENUM_PACKETCLASS_NOTIPACKET &&
        packet_id == ENUM_NOTIPACKET_BUY_PRIVATE_STORE_ITEM) {
        return BuildBuyPrivateStoreItemErrorNotification(
            *this, static_cast<uint8_t>(error_code)) ? 1 : 0;
    }
    clear();
    put_header(packet_class, packet_id);
    put_byte(0);
    put_byte(error_code);
    return finalize(true);
}

// IDA_EA: 0x85CCAAC
CPacketBufPrivate::~CPacketBufPrivate() {}

}  // namespace private_store
