#include "old_game/economy/equipment/packet_dispatcher_purify_item.h"

#include "common/manager/global_data.h"
#include "common/manager/global_tools.h"
#include "old_game/economy/equipment/equipment_material_mutation.h"
#include "old_game/economy/equipment/item_amplifier_abi.h"
#include "old_game/economy/equipment/item_upgrade_protocol.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/dispatcher/packet_dispatcher_msg_template.tpp"
#include "infra/network/packet/packet_guard.h"

// The original dispatcher throws this named integral enum for checked
// inventory races.  Its owning network-frame catch remains outside this
// derived handler, exactly as in the old binary.
enum ENUM_ERROR : int {};

namespace {

const char kPurifyReadSignature[] =
    "virtual int Dispatcher_PurifyItem::read(PacketBuf&, MSG_BASE&)";
const char kPurifyProcessSignature[] =
    "virtual int Dispatcher_PurifyItem::process(CUser*, MSG_BASE&, ParamBase&)";

const eItemDelReason kPurifyMaterialDeleteReason =
    static_cast<eItemDelReason>(3);
const eApplyItemReason kPurifyApplyItemReason =
    static_cast<eApplyItemReason>(2);

enum PurifyMaterialScriptCategory {
    kPurifyMaterialIdentify = 0,
    kPurifyMaterialReset = 1,
    kPurifyMaterialCeraReset = 2,
};

int GetPurifyMaterialScriptCategory(int material_lookup_slot) {
    if (material_lookup_slot == 0) {
        return kPurifyMaterialIdentify;
    }
    if (material_lookup_slot == 1 || material_lookup_slot == 2) {
        return kPurifyMaterialReset;
    }
    if (material_lookup_slot == 3) {
        return kPurifyMaterialCeraReset;
    }
    return -1;
}

}  // namespace

// The original state-0 specialization is the sole CMD204 template/vtable
// provider.  It is deliberately not registered into PacketDispatcher's
// 606-slot root during derived-provider closure.
// IDA_EA: 0x82484F4
// IDA_NAME: _ZN17IPacketDispatcherI15MSG_PURIFY_ITEM9ParamBaseL8ch_state0EE17dispatch_templateEP5CUserR9PacketBuf
// DEMANGLED: IPacketDispatcher<MSG_PURIFY_ITEM,ParamBase,(ch_state)0>::dispatch_template(CUser *,PacketBuf &)
// IDA_EA: 0x8248650
// IDA_NAME: _ZN17IPacketDispatcherI15MSG_PURIFY_ITEM9ParamBaseL8ch_state0EE12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: IPacketDispatcher<MSG_PURIFY_ITEM,ParamBase,(ch_state)0>::dispatch_sig(CUser *,PacketBuf &)
// IDA_EA: 0x824865A
// IDA_NAME: _ZN17IPacketDispatcherI15MSG_PURIFY_ITEM9ParamBaseL8ch_state0EE11check_stateEP5CUserR9PacketBuf
// DEMANGLED: IPacketDispatcher<MSG_PURIFY_ITEM,ParamBase,(ch_state)0>::check_state(CUser *,PacketBuf &)
// IDA_EA: 0x825AFBA
// IDA_NAME: _ZN17IPacketDispatcherI15MSG_PURIFY_ITEM9ParamBaseL8ch_state0EED2Ev
// DEMANGLED: IPacketDispatcher<MSG_PURIFY_ITEM,ParamBase,(ch_state)0>::~IPacketDispatcher()
// IDA_EA: 0x825AFEA
// IDA_NAME: _ZN17IPacketDispatcherI15MSG_PURIFY_ITEM9ParamBaseL8ch_state0EED0Ev
// DEMANGLED: IPacketDispatcher<MSG_PURIFY_ITEM,ParamBase,(ch_state)0>::~IPacketDispatcher()
// IDA_EA: 0x82486EC
// IDA_NAME: _ZN17IPacketDispatcherI15MSG_PURIFY_ITEM9ParamBaseL8ch_state0EE4sendEP5CUserRS1_
// DEMANGLED: IPacketDispatcher<MSG_PURIFY_ITEM,ParamBase,(ch_state)0>::send(CUser *,ParamBase&)
// IDA_EA: 0x859879E
// IDA_NAME: _ZN17IPacketDispatcherI15MSG_PURIFY_ITEM9ParamBaseL8ch_state0EEC2Ev
// DEMANGLED: IPacketDispatcher<MSG_PURIFY_ITEM,ParamBase,(ch_state)0>::IPacketDispatcher(void)
template class IPacketDispatcher<MSG_PURIFY_ITEM,
                                 ParamBase,
                                 static_cast<ch_state>(0)>;

// IDA_EA: 0x822E42E
// IDA_NAME: _ZN15MSG_PURIFY_ITEMC2Ev
// DEMANGLED: MSG_PURIFY_ITEM::MSG_PURIFY_ITEM(void)
MSG_PURIFY_ITEM::MSG_PURIFY_ITEM()
    : MSG_BASE(), target_slot(0), target_item_id(0), material_slot(0),
      material_item_id(0) {}

// IDA_EA: 0x85968DC
// IDA_NAME: _ZN21Dispatcher_PurifyItemC2Ev
// DEMANGLED: Dispatcher_PurifyItem::Dispatcher_PurifyItem(void)
Dispatcher_PurifyItem::Dispatcher_PurifyItem()
    : IPacketDispatcher<MSG_PURIFY_ITEM,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

// IDA_EA: 0x8241812
// IDA_NAME: _ZN21Dispatcher_PurifyItemD2Ev
// DEMANGLED: Dispatcher_PurifyItem::~Dispatcher_PurifyItem()
// IDA_EA: 0x8241842
// IDA_NAME: _ZN21Dispatcher_PurifyItemD0Ev
// DEMANGLED: Dispatcher_PurifyItem::~Dispatcher_PurifyItem()
Dispatcher_PurifyItem::~Dispatcher_PurifyItem() {}

// IDA_EA: 0x8218B94
// IDA_NAME: _ZN21Dispatcher_PurifyItem4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_PurifyItem::read(PacketBuf &,MSG_BASE &)
int Dispatcher_PurifyItem::read(PacketBuf& packet, MSG_BASE& message) {
    MSG_PURIFY_ITEM& request = static_cast<MSG_PURIFY_ITEM&>(message);
    equipment::PurifyItemRequest target_request;
    if (!equipment::ReadPurifyItemRequest(packet, &target_request)) {
        return LineFunc(52165, kPurifyReadSignature, 0, 0);
    }
    request.target_slot = target_request.target_item_index;
    request.target_item_id = target_request.target_item_template_id;
    request.material_slot = target_request.material_item_index;
    request.material_item_id = target_request.material_item_template_id;
    return 0;
}

// IDA_EA: 0x8218CB6
// IDA_NAME: _ZN21Dispatcher_PurifyItem7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_PurifyItem::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_PurifyItem::process(CUser* user,
                                   MSG_BASE& message,
                                   ParamBase& param) {
    try {
    (void)param;
    if (user->get_state() != 3) {
        return LineFunc(52171, kPurifyProcessSignature, 0, 0);
    }
    if (G_GameWorld()->GetChannelType() == 7) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_PURIFY_ITEM, 17);
        return 0;
    }

    MSG_PURIFY_ITEM& request = static_cast<MSG_PURIFY_ITEM&>(message);
    if (user->CheckItemLock(static_cast<ENUM_ITEMSPACE>(1), request.target_slot)) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_PURIFY_ITEM, 213);
        return 0;
    }

    const int material_lookup_slot =
        GlobalData::s_itemAmplifier_->getPurifyMaterialType(
            static_cast<int>(request.material_item_id));
    if (material_lookup_slot == -1 ||
        GlobalData::s_itemAmplifier_->getPurifyMaterialItemIdx(
            material_lookup_slot) !=
            static_cast<int>(request.material_item_id)) {
        throw static_cast<ENUM_ERROR>(17);
    }

    CInventory* const read_inventory = user->getCurCharacInvenR();
    Inven_Item target_item = read_inventory->GetInvenSlot(1, request.target_slot);
    if (static_cast<unsigned long>(target_item.item_id_) != request.target_item_id ||
        target_item.amplify_option_.isIdentified()) {
        throw static_cast<ENUM_ERROR>(17);
    }
    const Inven_Item target_before = target_item;

    Inven_Item material_item =
        read_inventory->GetInvenSlot(1, request.material_slot);
    const int material_count =
        GlobalData::s_itemAmplifier_->getPurifyMaterialItemCount(
            material_lookup_slot);
    if (static_cast<unsigned long>(material_item.item_id_) !=
            request.material_item_id ||
        material_item.add_info_ < material_count) {
        throw static_cast<ENUM_ERROR>(17);
    }

    if (processPurifyType(material_lookup_slot, target_item) != 1) {
        throw static_cast<ENUM_ERROR>(22);
    }

    uint32_t material_remaining_stack_count = 0u;
    if (!equipment::PredictMaterialRemainingStackCount(
            material_item,
            material_count,
            &material_remaining_stack_count)) {
        throw static_cast<ENUM_ERROR>(22);
    }
    PacketGuard response;
    response.put_header(ENUM_PACKETCLASS_CMDPACKET,
                        ENUM_CMDPACKET_PURIFY_ITEM);
    response.put_byte(1);
    equipment::PurifyItemResultBody result_body = {};
    result_body.material_item_index = request.material_slot;
    result_body.material_remaining_stack_count =
        material_remaining_stack_count;
    result_body.target_item_index = request.target_slot;
    result_body.amplify_ability_type =
        target_item.amplify_option_.getAbilityType();
    result_body.amplify_ability_value =
        target_item.amplify_option_.getAbilityValue();
    if (!equipment::AppendPurifyItemResultBody(response, result_body)) {
        throw static_cast<ENUM_ERROR>(22);
    }
    if (response.finalize(true) == 0) {
        throw static_cast<ENUM_ERROR>(22);
    }

    CInventory* const write_inventory = user->getCurCharacInvenW();
    if (equipment::CommitEquipmentTransformWithMaterial(
            write_inventory,
            request.target_slot,
            target_before,
            target_item,
            request.material_slot,
            material_item,
            material_count,
            kPurifyMaterialDeleteReason,
            true,
            0) != equipment::EQUIPMENT_MATERIAL_MUTATION_COMMITTED) {
        throw static_cast<ENUM_ERROR>(22);
    }

    user->history_log().apply_Item(material_item.item_id_,
                                   target_item.item_id_,
                                   kPurifyApplyItemReason);
    user->Send(response);
    return 0;
    } catch (ENUM_ERROR error) {
        user->SendCmdErrorPacket(
            ENUM_CMDPACKET_PURIFY_ITEM,
            equipment::EncodeCommandErrorByte(error));
        return 0;
    }
}

// IDA_EA: 0x82194B6
// IDA_NAME: _ZN21Dispatcher_PurifyItem17processPurifyTypeEiR10Inven_Item
// DEMANGLED: Dispatcher_PurifyItem::processPurifyType(int,Inven_Item &)
int Dispatcher_PurifyItem::processPurifyType(int material_lookup_slot,
                                             Inven_Item& target_item) {
    // The legacy getter returns four unique lookup slots.  Translate them to
    // the DNF12 script categories 0/1/1/2 recovered from the client importer;
    // the category itself is not present on the CMD204 wire.
    const int script_category =
        GetPurifyMaterialScriptCategory(material_lookup_slot);
    if (script_category == kPurifyMaterialIdentify) {
        return target_item.amplify_option_.identify();
    }
    if (script_category != kPurifyMaterialReset &&
        script_category != kPurifyMaterialCeraReset) {
        return 0;
    }
    target_item.amplify_option_.reset();
    return 1;
}
