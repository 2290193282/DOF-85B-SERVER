#include "old_game/economy/equipment/packet_dispatcher_upgrade_item.h"

#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "common/config.h"
#include "infra/security/policy/secu_protection_field_abi.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/genuine_upgrade_table.h"
#include "old_game/economy/equipment/item_upgrade_protocol.h"
#include "old_game/economy/equipment/cn_lucky_upgrade_policy.h"
#include "old_game/economy/equipment/equipment_material_mutation.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/equipment/upgrade_item_request.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/PacketEnum.h"

#include <cstring>

namespace {

const char kUpgradeItemDispatchSignature[] =
    "virtual int Dispatcher_UpgradeItem::dispatch_sig(CUser*, PacketBuf&)";
const char kUpgradeItemSeparateReadSignature[] =
    "virtual int Dispatcher_UpgradeItemSeparate::read(PacketBuf&, MSG_BASE&)";

int ProcessLuckyUpgrade(CUser* user, const equipment::UpgradeItemRequest& request) {
    // CN12 1AE4A70 uses method 5 for both action115 variants and 1078270
    // explicitly sends FFFF for protection. Never route this to ProcUpgrade:
    // neither ordinary destruction nor its money/material table applies.
    if (!user || request.upgrade_method != 5u || request.target_item_space != 0u ||
        request.optional_protection_ticket_item_index_or_sentinel != 0xffffu ||
        request.target_item_index == request.material_item_index ||
        user->CheckItemLock(1, request.material_item_index)) return 19;
    CInventory* const inventory = user->getCurCharacInvenW();
    if (!inventory || inventory->CheckValidSlot(1, request.target_item_index) != 1 ||
        inventory->CheckValidSlot(1, request.material_item_index) != 1) return 4;
    const Inven_Item before = inventory->GetInvenSlot(1, request.target_item_index);
    const Inven_Item coupon = inventory->GetInvenSlot(1, request.material_item_index);
    if (before.item_category_ != 1u || before.item_id_ == 0u ||
        before.item_id_ != request.target_item_template_id ||
        coupon.item_id_ == 0u || coupon.add_info_ <= 0 ||
        coupon.item_category_ == 1u) return 4;
    CDataManager* const manager = G_CDataManager();
    if (!manager) return 4;
    CItem* const prototype = manager->find_item(before.item_id_);
    CItem* const coupon_prototype = manager->find_item(coupon.item_id_);
    if (!prototype || prototype->is_stackable() != 0 || !coupon_prototype ||
        coupon_prototype->is_stackable() != 1) return 4;
    const CStackableItem* const ticket = static_cast<CStackableItem*>(coupon_prototype);
    const std::vector<int>& values = ticket->action_values();
    if (!ticket->verifyStackableAction(static_cast<StackableAction::Type>(115)) ||
        values.size() != 1u || values[0] < 0 || values[0] > 1) return 19;
    const int kind = values[0];
    if (before.amplify_option_.isIdentified() != 1 ||
        before.amplify_option_.hasAbility() != (kind == 1)) return 23;
    const int equipment_type = prototype->vtable_->get_item_type(prototype);
    if (equipment_type < oldsrv::config::kOrdinaryEquipmentTypeFirst ||
        equipment_type > oldsrv::config::kOrdinaryEquipmentTypeLast ||
        equipment_type == oldsrv::config::kEquipmentTypeTitle ||
        (kind == 0 ? prototype->vtable_->is_impossible_upgrade(prototype) :
                     prototype->vtable_->is_impossible_amplify(prototype))) return 19;
    CEquipItem* const equipment_item = static_cast<CEquipItem*>(prototype);
    if (!equipment_item->isUpgradableLevel(
            static_cast<ItemUpgradeType::T>(kind == 0 ? 1 : 2), user->get_charac_level()) ||
        prototype->get_rarity() < 0 || prototype->get_rarity() > 6) return 19;
    if (static_cast<int>(before.avatar_select_) != equipment_item->get_endurance()) return 7;
    if (ticket->has_usable_item_level_range() &&
        (prototype->getUsableLevel() < ticket->usable_item_level_min() ||
         prototype->getUsableLevel() > ticket->usable_item_level_max())) return 19;
    int new_level = 0;
    if (!cn_lucky_upgrade::ResolveLoaded(kind, before.GetUpgrade(), 0, &new_level)) return 19;
    uint32_t remaining = 0;
    if (!equipment::PredictMaterialRemainingStackCount(coupon, 1, &remaining) ||
        !cn_lucky_upgrade::DrawLoaded(kind, before.GetUpgrade(), &new_level)) return 4;
    Inven_Item after = before;
    after.SetUpgrade(static_cast<uint8_t>(new_level));
    equipment::UpgradeItemResultBody result = {};
    result.upgrade_method = 5;
    result.material_item_index = request.material_item_index;
    result.material_remaining_stack_count = remaining;
    result.consumed_protection_ticket_item_index_or_sentinel = 0xffffu;
    result.upgrade_source_kind = 4;
    result.old_upgrade_level = before.GetUpgrade();
    result.result_code = new_level > before.GetUpgrade() ? 0 :
                         new_level == before.GetUpgrade() ? 1 : 2;
    result.new_upgrade_level = static_cast<uint8_t>(new_level);
    result.target_item_space = 0;
    result.target_item_index = request.target_item_index;
    result.protection_ticket_type_hint_item_index_or_sentinel = 0xffffu;
    PacketGuard response;
    response.put_header(1, ENUM_CMDPACKET_UPGRADE_ITEM);
    response.put_byte(1);
    if (!equipment::AppendUpgradeItemResultBody(response, result) ||
        response.finalize(true) == 0 || !response.is_finallized() ||
        response.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) return 4;
    Inven_Item material_after;
    const equipment::EquipmentMaterialMutationResult committed =
        equipment::CommitEquipmentTransformWithMaterial(
            inventory, request.target_item_index, before, after,
            request.material_item_index, coupon, 1,
            static_cast<eItemDelReason>(12), true, &material_after);
    if (committed != equipment::EQUIPMENT_MATERIAL_MUTATION_COMMITTED) {
        user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                                static_cast<ENUM_ITEMSPACE>(0), 0);
        return 17;
    }
    user->history_log().apply_Item(coupon.item_id_, before.item_id_,
                                  static_cast<eApplyItemReason>(1));
    user->history_log().UpgradeItem(before.item_id_, before.GetUpgrade(), new_level,
                                   new_level > before.GetUpgrade());
    user->Send(response);
    user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                            static_cast<ENUM_ITEMSPACE>(0), 0);
    return 0;
}

}  // namespace

// IDA_EA: 0x8595CF0
// IDA_NAME: _ZN22Dispatcher_UpgradeItemC2Ev
// DEMANGLED: Dispatcher_UpgradeItem::Dispatcher_UpgradeItem(void)
Dispatcher_UpgradeItem::Dispatcher_UpgradeItem()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}

// IDA_EA: 0x8243294
// IDA_NAME: _ZN22Dispatcher_UpgradeItemD2Ev
// DEMANGLED: Dispatcher_UpgradeItem::~Dispatcher_UpgradeItem()
// IDA_EA: 0x82432C4
// IDA_NAME: _ZN22Dispatcher_UpgradeItemD0Ev
// DEMANGLED: Dispatcher_UpgradeItem::~Dispatcher_UpgradeItem()
Dispatcher_UpgradeItem::~Dispatcher_UpgradeItem() {}

// IDA_EA: 0x82006D0
// IDA_NAME: _ZN22Dispatcher_UpgradeItem12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: Dispatcher_UpgradeItem::dispatch_sig(CUser *,PacketBuf &)
int Dispatcher_UpgradeItem::dispatch_sig(CUser* user, PacketBuf& packet) {
    if (!user || user->CheckInTrade()) {
        return 0;
    }
    if (user->get_state() != static_cast<ch_state>(3) ||
        !user->getCurCharacR()) {
        return LineFunc(38168, kUpgradeItemDispatchSignature, 0, 0);
    }
    if (user->CheckInTrade()) {
        return 0;
    }

    equipment::UpgradeItemRequest request;
    if (!equipment::ReadUpgradeItemRequest(packet, &request) ||
        request.target_item_display_name_cp936.size() >=
            sizeof(((MSG_ITEM_UPGRADE_BODY*)0)->guild_item_name)) {
        return LineFunc(38210, kUpgradeItemDispatchSignature, 0, 0);
    }

    // The restored Taiwan transaction owns inventory-space items only.  The
    // target transport is wired now, but equipped-item space 3 remains behind
    // its dedicated inventory/DB adapter instead of being silently treated as
    // an inventory index.  The restored transaction has exact business
    // branches only for methods 0 and 1. Lucky tickets (5) have their own
    // action115/table/atomic-commit owner below; high-ranking (2) and forge
    // (3) remain closed instead of falling into ordinary destruction.
    if (request.target_item_space != 0u ||
        (request.upgrade_method != 0u && request.upgrade_method != 1u &&
         request.upgrade_method != 5u)) {
        user->SendCmdErrorPacket(
            ENUM_CMDPACKET_UPGRADE_ITEM,
            equipment::EncodeCommandErrorByte(19));
        return 0;
    }

    MSG_ITEM_UPGRADE message;
    message.body_.unconstructed_0d_19[0] = request.target_item_space;
    message.body_.mode = request.upgrade_method;
    message.body_.target_slot = request.target_item_index;
    message.body_.target_item_id = request.target_item_template_id;
    message.body_.material_slot = request.material_item_index;
    message.body_.ticket_slot =
        request.optional_protection_ticket_item_index_or_sentinel;
    if (!request.target_item_display_name_cp936.empty()) {
        std::memcpy(
            message.body_.guild_item_name,
            request.target_item_display_name_cp936.data(),
            request.target_item_display_name_cp936.size());
    }
    message.body_.guild_item_name[
        request.target_item_display_name_cp936.size()] = '\0';

    if (ARAD::Singleton<ServiceRestrictManager>::Get()->isRestricted(
            user, RestrictCategory::AuthMobile, 7)) {
        user->SendCmdErrorPacket(
            ENUM_CMDPACKET_UPGRADE_ITEM,
            equipment::EncodeCommandErrorByte(209));
        return 0;
    }

    const int protection_result = GlobalData::s_pSecuProtectionField->Check(
        user, static_cast<SECURITY_PROTCTION>(37));
    if (protection_result != 0) {
        user->SendCmdErrorPacket(
            ENUM_CMDPACKET_UPGRADE_ITEM,
            equipment::EncodeCommandErrorByte(protection_result));
        return 0;
    }
    if (user->CheckItemLock(1, message.body_.target_slot)) {
        user->SendCmdErrorPacket(
            ENUM_CMDPACKET_UPGRADE_ITEM,
            equipment::EncodeCommandErrorByte(213));
        return 0;
    }

    if (request.upgrade_method == 5u) {
        const int error = ProcessLuckyUpgrade(user, request);
        if (error != 0) user->SendCmdErrorPacket(
            ENUM_CMDPACKET_UPGRADE_ITEM, equipment::EncodeCommandErrorByte(error));
        return 0;
    }

    G_CDataManager()->get_item_upgrade()->item_upgrade_system(
        user, &message, ENUM_CMDPACKET_UPGRADE_ITEM);
    return 0;
}

// IDA_EA: 0x82335BC
// IDA_NAME: _ZN22Dispatcher_UpgradeItem4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_UpgradeItem::read(PacketBuf &,MSG_BASE &)
int Dispatcher_UpgradeItem::read(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

// IDA_EA: 0x82335C6
// IDA_NAME: _ZN22Dispatcher_UpgradeItem7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_UpgradeItem::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_UpgradeItem::process(CUser* user,
                                    MSG_BASE& message,
                                    ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

// IDA_EA: 0x8595D0C
// IDA_NAME: _ZN30Dispatcher_UpgradeItemSeparateC2Ev
// DEMANGLED: Dispatcher_UpgradeItemSeparate::Dispatcher_UpgradeItemSeparate(void)
Dispatcher_UpgradeItemSeparate::Dispatcher_UpgradeItemSeparate()
    : IPacketDispatcher<MSG_ITEM_UPGRADE,
                        STUdateItemParam,
                        static_cast<ch_state>(0)>() {}

// IDA_EA: 0x8246096
// IDA_NAME: _ZN30Dispatcher_UpgradeItemSeparateD2Ev
// DEMANGLED: Dispatcher_UpgradeItemSeparate::~Dispatcher_UpgradeItemSeparate()
// IDA_EA: 0x82460C6
// IDA_NAME: _ZN30Dispatcher_UpgradeItemSeparateD0Ev
// DEMANGLED: Dispatcher_UpgradeItemSeparate::~Dispatcher_UpgradeItemSeparate()
Dispatcher_UpgradeItemSeparate::~Dispatcher_UpgradeItemSeparate() {}

// IDA_EA: 0x81CBE84
// IDA_NAME: _ZN30Dispatcher_UpgradeItemSeparate11check_errorEP5CUserR8MSG_BASE
// DEMANGLED: Dispatcher_UpgradeItemSeparate::check_error(CUser *,MSG_BASE &)
int Dispatcher_UpgradeItemSeparate::check_error(CUser* user,
                                                MSG_BASE& base_message) {
    const MSG_ITEM_UPGRADE& message =
        static_cast<const MSG_ITEM_UPGRADE&>(base_message);
    if (user->get_state() != static_cast<ch_state>(3) ||
        !user->getCurCharacR()) {
        return 7;
    }
    if (message.body_.mode != 0u) {
        return 4;
    }
    const int protection_result = GlobalData::s_pSecuProtectionField->Check(
        user, static_cast<SECURITY_PROTCTION>(39));
    if (protection_result != 0) {
        return protection_result;
    }
    return user->CheckItemLock(1, message.body_.target_slot) ? 213 : 0;
}

// IDA_EA: 0x81CBF24
// IDA_NAME: _ZN30Dispatcher_UpgradeItemSeparate4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_UpgradeItemSeparate::read(PacketBuf &,MSG_BASE &)
int Dispatcher_UpgradeItemSeparate::read(PacketBuf& packet,
                                         MSG_BASE& base_message) {
    MSG_ITEM_UPGRADE& message = static_cast<MSG_ITEM_UPGRADE&>(base_message);
    equipment::UpgradeItemSeparateRequest request;
    if (!equipment::ReadUpgradeItemSeparateRequest(packet, &request) ||
        request.target_item_display_name_cp936.size() >=
            sizeof(((MSG_ITEM_UPGRADE_BODY*)0)->guild_item_name)) {
        return LineFunc(8861, kUpgradeItemSeparateReadSignature, 0, 0);
    }

    // Preserve the target-only fields in named legacy storage until the
    // equipped-item adapter is closed: mode carries item-space and
    // upgrade_rate carries the request-mode byte.  The separate-upgrade
    // transaction does not otherwise consume either legacy member.
    message.body_.mode = request.target_item_space;
    message.body_.target_slot = request.target_item_index;
    message.body_.target_item_id = request.target_item_template_id;
    message.body_.material_slot = request.material_item_index;
    message.body_.upgrade_rate = request.request_mode;
    if (!request.target_item_display_name_cp936.empty()) {
        std::memcpy(
            message.body_.guild_item_name,
            request.target_item_display_name_cp936.data(),
            request.target_item_display_name_cp936.size());
    }
    message.body_.guild_item_name[
        request.target_item_display_name_cp936.size()] = '\0';
    return 0;
}

// IDA_EA: 0x81CC106
// IDA_NAME: _ZN30Dispatcher_UpgradeItemSeparate7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_UpgradeItemSeparate::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_UpgradeItemSeparate::process(CUser* user,
                                            MSG_BASE& base_message,
                                            ParamBase& param) {
    const int error = check_error(user, base_message);
    if (error > 0) {
        user->SendCmdErrorPacket(
            ENUM_CMDPACKET_UPGRADE_ITEM_SEPARATE,
            equipment::EncodeCommandErrorByte(error));
        return -1;
    }

    (void)param;
    G_CDataManager()->get_item_upgrade_separate()->item_upgrade_system(
        user,
        &static_cast<MSG_ITEM_UPGRADE&>(base_message),
        ENUM_CMDPACKET_UPGRADE_ITEM_SEPARATE);
    return 0;
}
