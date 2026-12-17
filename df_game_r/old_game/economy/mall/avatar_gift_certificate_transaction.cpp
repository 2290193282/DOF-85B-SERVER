#include "old_game/economy/mall/avatar_gift_certificate_transaction.h"

#include <new>

#include "common/config.h"
#include "common/manager/os_api.h"
#include "common/manager/user_history_log_abi.h"
#include "common/types/stackable_value_types.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

namespace avatar_gift_certificate {
namespace {

const INVEN_TYPE kMainInventory = static_cast<INVEN_TYPE>(1);
const eItemDelReason kCertificateDeleteReason =
    static_cast<eItemDelReason>(3);
const eAvatarItemAddReason kAvatarAddReason =
    static_cast<eAvatarItemAddReason>(0);

bool BuildSuccessPacket(PacketGuard& packet,
                        uint32_t goods_no,
                        int item_order,
                        int item_count) {
    return packet.put_header(1, ENUM_CMDPACKET_BUY_CERASHOP_ITEM) == 1 &&
           packet.put_byte(1) == 1 &&
           packet.put_byte(0) == 1 &&
           packet.put_int(0) == 1 &&
           packet.put_int(static_cast<int>(goods_no)) == 1 &&
           packet.put_int(item_order) == 1 &&
           packet.put_int(item_count) == 1 &&
           packet.put_int(-1) == 1 &&
           packet.put_short(0) == 1 &&
           packet.finalize(true) != 0 && packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

int GiftTypeToCertificateItemId(int gift_type) {
    switch (gift_type) {
    case 1: return 2681588;
    case 2: return 2681589;
    case 3: return 2681590;
    case 4: return 2681591;
    case 5: return 2681592;
    case 6: return 2681593;
    case 9: return 2681594;
    default: return -1;
    }
}

int ResolveGiftType(int avatar_grade, uint8_t duration_tier) {
    if (avatar_grade < 1 || avatar_grade > 3 ||
        duration_tier < 1u || duration_tier > 3u) {
        return -1;
    }
    const int gift_type = (avatar_grade - 1) * 3 + duration_tier;
    return GiftTypeToCertificateItemId(gift_type) > 0 ? gift_type : -1;
}

bool IsCertificatePrototype(int item_id, int expected_gift_type) {
    CItem* const item = G_CDataManager()->find_item(item_id);
    if (!item || item->is_stackable() != 1) {
        return false;
    }
    const CStackableItem* const stackable =
        static_cast<const CStackableItem*>(item);
    return stackable->GetItemType() ==
               STACKABLE_SERVER_ITEM_TYPE_AVATAR_GIFT &&
           stackable->avatar_gift_type() == expected_gift_type;
}

int FindCertificateSlot(const CInventory& inventory,
                        int certificate_item_id,
                        const int* reserved_per_slot,
                        int reserved_slot_count) {
    for (int slot = oldsrv::config::kMainInventoryQuickSlotFirst;
         slot <= oldsrv::config::kMainInventoryLastSlot;
         ++slot) {
        const Inven_Item* const item = inventory.GetInvenRef(1, slot);
        if (!item || item->item_id_ != certificate_item_id) {
            continue;
        }
        const int reserved = reserved_per_slot && slot < reserved_slot_count
            ? reserved_per_slot[slot]
            : 0;
        if (item->get_add_info() > reserved) {
            return slot;
        }
    }
    return -1;
}

bool CompletePurchase(CUser* user,
                      uint32_t goods_no,
                      int avatar_item_id,
                      int usable_period,
                      uint8_t avatar_option,
                      uint8_t duration_tier,
                      int certificate_item_id,
                      int certificate_slot,
                      int item_order,
                      int item_count,
                      const char* agency_no) {
    if (!user || !user->getCurCharacR() || !agency_no ||
        item_order <= 0 || item_count <= 0 || item_order > item_count) {
        return false;
    }
    CItem* const avatar_item = G_CDataManager()->find_item(avatar_item_id);
    const int gift_type = avatar_item
        ? ResolveGiftType(avatar_item->get_grade(), duration_tier)
        : -1;
    if (!avatar_item || !avatar_item->vtable_->is_avatar_item(avatar_item) ||
        gift_type < 0 ||
        GiftTypeToCertificateItemId(gift_type) != certificate_item_id ||
        !IsCertificatePrototype(certificate_item_id, gift_type)) {
        return false;
    }

    CInventory* const live = user->getCurCharacInvenW();
    const Inven_Item* const live_certificate = live
        ? live->GetInvenRef(1, certificate_slot)
        : 0;
    if (!live || !live_certificate ||
        live_certificate->item_id_ != certificate_item_id ||
        live_certificate->get_add_info() < 1) {
        return false;
    }
    const Inven_Item certificate_snapshot = *live_certificate;

    InventoryMemory* const expected_memory =
        new (std::nothrow) InventoryMemory;
    InventoryMemory* const desired_memory =
        new (std::nothrow) InventoryMemory;
    CInventory* const expected = new (std::nothrow) CInventory;
    CInventory* const desired = new (std::nothrow) CInventory;
    if (!expected_memory || !desired_memory || !expected || !desired ||
        !expected->SetInventoryMemory(expected_memory) ||
        !desired->SetInventoryMemory(desired_memory) ||
        !expected->copy_transaction_state(*live) ||
        !desired->copy_transaction_state(*expected)) {
        delete desired;
        delete expected;
        delete desired_memory;
        delete expected_memory;
        return false;
    }
    desired->detach_transaction_observers();

    stAvatarEmblemInfo_t emblem;
    emblem.init();
    static_cast<const CEquipItem*>(avatar_item)->getAvatarSocket(
        avatar_option, emblem);
    WongWork::CAvatarItemMgr* const desired_avatar_manager =
        desired->GetAvatarItemMgrW();
    const int avatar_key = desired_avatar_manager
        ? desired_avatar_manager->RegistNotAssignedAvatarItem(
              usable_period,
              OS_API::GetDateTimeTick(),
              agency_no,
              false,
              emblem)
        : -1;

    Inven_Item planned_avatar;
    planned_avatar.reset();
    planned_avatar.item_id_ = avatar_item_id;
    planned_avatar.add_info_ = avatar_key;
    planned_avatar.item_category_ = 8;
    planned_avatar.avatar_select_ = avatar_option;
    planned_avatar.seal_or_state_ = 0;
    planned_avatar.extend_info_ = 0;
    planned_avatar.ResetItemAttr();
    // CAvatarItemMgr marks unassigned keys with bit 31, so every valid
    // temporary key is negative as a signed int; zero alone is invalid.
    const int avatar_slot = avatar_key != 0
        ? desired->insertAvatarIntoInventory(
              planned_avatar, kAvatarAddReason, false)
        : -1;

    PacketGuard success_packet;
    const bool staged = avatar_slot >= 0 &&
        desired->delete_item(kMainInventory,
                             certificate_slot,
                             1,
                             kCertificateDeleteReason,
                             false) == 1 &&
        BuildSuccessPacket(success_packet, goods_no, item_order, item_count);
    if (!staged) {
        delete desired;
        delete expected;
        delete desired_memory;
        delete expected_memory;
        return false;
    }

    WongWork::CAvatarItemMgr replaced_avatar_manager;
    if (!live->commit_transaction_state_reversible(
            *expected, *desired, replaced_avatar_manager)) {
        delete desired;
        delete expected;
        delete desired_memory;
        delete expected_memory;
        return false;
    }

    const Inven_Item committed_avatar = live->GetInvenSlot(2, avatar_slot);
    const Inven_Item committed_certificate =
        live->GetInvenSlot(1, certificate_slot);
    cUserHistoryLog* const history = CUser_history_log(user);
    if (history) {
        history->ItemDel(kMainInventory,
                         committed_certificate.item_id_ == certificate_item_id
                             ? committed_certificate.get_add_info()
                             : 0,
                         1,
                         certificate_snapshot,
                         kCertificateDeleteReason);
        history->AvatarItemAdd(avatar_item_id,
                               -1,
                               agency_no,
                               kAvatarAddReason);
    }

    stAvatarExpansionInfo_t expansion;
    expansion.init();
    const WongWork::CAvatarItemMgr* const live_avatar_manager =
        live->GetAvatarItemMgrR();
    const int expire_date = live_avatar_manager
        ? live_avatar_manager->GetExpireDate(committed_avatar.add_info_)
        : 0;
    live->_SaveAvatarItem(
        avatar_slot,
        expire_date,
        false,
        static_cast<char>(avatar_option),
        emblem,
        agency_no,
        static_cast<unsigned long>(
            static_cast<uint16_t>(committed_avatar.extend_info_)),
        expansion);
    user->SaveInventory();
    user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                             static_cast<ENUM_ITEMSPACE>(0),
                             certificate_slot);
    user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                             static_cast<ENUM_ITEMSPACE>(1),
                             avatar_slot);
    user->Send(success_packet);

    delete desired;
    delete expected;
    delete desired_memory;
    delete expected_memory;
    return true;
}

}  // namespace avatar_gift_certificate
