#include "old_game/economy/inventory/use_jewel_verify_gold_dispatchers.h"

#include <map>
#include <new>
#include <set>
#include <stdint.h>
#include <vector>

#include "common/config.h"
#include "common/manager/global_data.h"
#include "common/manager/user_history_log_abi.h"
#include "infra/security/policy/packet_dispatcher_guard.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/appearance/avatar/avatar_emblem_command_protocol.h"
#include "old_game/appearance/avatar/avatar_emblem_mutation_runtime.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/PacketEnum.h"

namespace {

const char kUseJewelSignature[] =
    "virtual int Dispatcher_UseJewel::dispatch_sig(CUser*, PacketBuf&)";
const INVEN_TYPE kMainInventory = static_cast<INVEN_TYPE>(1);
const INVEN_TYPE kAvatarInventory = static_cast<INVEN_TYPE>(2);
const eItemDelReason kUseEmblemDeleteReason =
    static_cast<eItemDelReason>(8);

struct AggregatedEmblemMaterial {
    uint16_t material_slot;
    uint32_t emblem_item_id;
    int count;
    Inven_Item snapshot;
};

struct UseEmblemCompletionContext {
    std::vector<AggregatedEmblemMaterial> materials;
    uint16_t avatar_slot;
};

void DestroyUseEmblemCompletion(void* raw_context) {
    delete static_cast<UseEmblemCompletionContext*>(raw_context);
}

void CompleteUseEmblem(CUser* user, void* raw_context) {
    UseEmblemCompletionContext* const context =
        static_cast<UseEmblemCompletionContext*>(raw_context);
    if (!user || !context) return;
    cUserHistoryLog* const history = CUser_history_log(user);
    for (std::vector<AggregatedEmblemMaterial>::const_iterator material =
             context->materials.begin();
         material != context->materials.end();
         ++material) {
        const int remaining =
            material->snapshot.get_add_info() - material->count;
        Inven_Item log_item = material->snapshot;
        if (remaining > 0) {
            log_item.set_add_info(remaining);
        }
        if (history) {
            history->ItemDel(kMainInventory,
                             remaining,
                             material->count,
                             log_item,
                             kUseEmblemDeleteReason);
        }
        user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                                 static_cast<ENUM_ITEMSPACE>(0),
                                 material->material_slot);
    }
    user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                             static_cast<ENUM_ITEMSPACE>(1),
                             context->avatar_slot);
}

}  // namespace


// IDA_EA: 0x85968A4
// IDA_NAME: _ZN19Dispatcher_UseJewelC2Ev
// DEMANGLED: Dispatcher_UseJewel::Dispatcher_UseJewel(void)
Dispatcher_UseJewel::Dispatcher_UseJewel()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}

// IDA_EA: 0x82418AE
// IDA_NAME: _ZN19Dispatcher_UseJewelD2Ev
// DEMANGLED: Dispatcher_UseJewel::~Dispatcher_UseJewel()
// IDA_EA: 0x82418DE
// IDA_NAME: _ZN19Dispatcher_UseJewelD0Ev
// DEMANGLED: Dispatcher_UseJewel::~Dispatcher_UseJewel()
Dispatcher_UseJewel::~Dispatcher_UseJewel() {}

// IDA_EA: 0x8217BD6
// IDA_NAME: _ZN19Dispatcher_UseJewel12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: Dispatcher_UseJewel::dispatch_sig(CUser *,PacketBuf &)
int Dispatcher_UseJewel::dispatch_sig(CUser* user, PacketBuf& packet) {
    avatar_emblem_command_protocol::UseEmblemRequest request = {};
    if (!avatar_emblem_command_protocol::ReadUseEmblemRequest(packet,
                                                               request)) {
        return LineFunc(51682, kUseJewelSignature, 0, 0);
    }
    if (!user || user->get_state() != 3 || !user->getCurCharacR() ||
        !user->getCurCharacInvenR()->is_avatar_inventory_slot_open(
            static_cast<int>(request.avatar_slot))) {
        if (user) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 17);
        }
        return 0;
    }
    const int socket_action_error = user->isEnableAvatarSocketAction();
    if (socket_action_error != 0) {
        user->SendCmdErrorPacket(
            ENUM_CMDPACKET_USE_EMBLEM,
            static_cast<unsigned char>(socket_action_error));
        return 0;
    }

    CInventory* const inventory = user->getCurCharacInvenW();
    if (!inventory) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 17);
        return 0;
    }
    const Inven_Item avatar =
        inventory->GetInvenSlot(kAvatarInventory, request.avatar_slot);
    if (avatar.isEmpty() ||
        static_cast<uint32_t>(avatar.item_id_) != request.avatar_item_id ||
        user->CheckItemLock(kAvatarInventory, request.avatar_slot)) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 4);
        return 0;
    }

    CItem* const avatar_prototype =
        G_CDataManager()->find_item(static_cast<int>(request.avatar_item_id));
    const int avatar_key = avatar.add_info_;
    WongWork::CAvatarItemMgr* const avatar_manager =
        inventory->GetAvatarItemMgrW();
    if (!avatar_prototype ||
        !avatar_prototype->vtable_->is_avatar_item(avatar_prototype) ||
        WongWork::CAvatarItemMgr::IsTempKey(avatar_key) || !avatar_manager) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 17);
        return 0;
    }
    const stAvatarEmblemInfo_t* const current_emblem =
        avatar_manager->getJewelSocketData(avatar_key);
    if (!current_emblem) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 17);
        return 0;
    }

    stAvatarEmblemInfo_t next_emblem = *current_emblem;
    std::set<uint8_t> target_sockets;
    std::vector<AggregatedEmblemMaterial> materials;
    for (unsigned int request_index = 0u;
         request_index < request.material_count;
         ++request_index) {
        const avatar_emblem_command_protocol::UseEmblemMaterialRequest&
            material_request = request.materials[request_index];
        if (material_request.target_socket >= 5u ||
            !target_sockets.insert(material_request.target_socket).second ||
            material_request.material_slot == 0u ||
            material_request.material_slot >=
                oldsrv::config::kMainInventoryItemCount) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 17);
            return 0;
        }

        const Inven_Item material = inventory->GetInvenSlot(
            kMainInventory, material_request.material_slot);
        if (material.isEmpty() ||
            static_cast<uint32_t>(material.item_id_) !=
                material_request.emblem_item_id) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 4);
            return 0;
        }
        if (user->CheckItemLock(kMainInventory,
                                material_request.material_slot)) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 213);
            return 0;
        }
        CItem* const emblem_prototype = G_CDataManager()->find_item(
            static_cast<int>(material_request.emblem_item_id));
        if (!emblem_prototype || emblem_prototype->is_stackable() != 1 ||
            emblem_prototype->vtable_->get_item_type(emblem_prototype) != 20) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 17);
            return 0;
        }
        const int target_mask =
            static_cast<const CStackableItem*>(emblem_prototype)
                ->getJewelTargetSocket();
        const uint16_t socket_type =
            next_emblem.sockets[material_request.target_socket].socket_type;
        if (socket_type == 0u ||
            (target_mask & static_cast<int>(socket_type)) == 0) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 17);
            return 0;
        }

        std::vector<AggregatedEmblemMaterial>::iterator aggregate =
            materials.end();
        for (std::vector<AggregatedEmblemMaterial>::iterator candidate =
                 materials.begin();
             candidate != materials.end();
             ++candidate) {
            if (candidate->material_slot == material_request.material_slot) {
                aggregate = candidate;
                break;
            }
        }
        if (aggregate == materials.end()) {
            AggregatedEmblemMaterial material_use;
            material_use.material_slot = material_request.material_slot;
            material_use.emblem_item_id = material_request.emblem_item_id;
            material_use.count = 1;
            material_use.snapshot = material;
            materials.push_back(material_use);
        } else {
            if (aggregate->emblem_item_id !=
                material_request.emblem_item_id) {
                user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 17);
                return 0;
            }
            ++aggregate->count;
        }
        next_emblem.sockets[material_request.target_socket]
            .emblem_item_index = material_request.emblem_item_id;
    }

    for (std::vector<AggregatedEmblemMaterial>::const_iterator material =
             materials.begin();
         material != materials.end();
         ++material) {
        if (material->snapshot.get_add_info() < material->count) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 4);
            return 0;
        }
    }

    InventoryMemory expected_memory;
    InventoryMemory desired_memory;
    CInventory expected;
    CInventory desired;
    if (!expected.SetInventoryMemory(&expected_memory) ||
        !desired.SetInventoryMemory(&desired_memory) ||
        !expected.copy_transaction_state(*inventory) ||
        !desired.copy_transaction_state(expected)) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 17);
        return 0;
    }
    for (std::vector<AggregatedEmblemMaterial>::const_iterator material =
             materials.begin();
         material != materials.end();
         ++material) {
        if (desired.delete_item(kMainInventory,
                                material->material_slot,
                                material->count,
                                kUseEmblemDeleteReason,
                                false) != 1) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 4);
            return 0;
        }
    }
    WongWork::CAvatarItemMgr* const desired_avatar_manager =
        desired.GetAvatarItemMgrW();
    if (!desired_avatar_manager ||
        desired_avatar_manager->setEmblemSocketData(avatar_key,
                                                     next_emblem) != 1) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 17);
        return 0;
    }

    std::vector<avatar_emblem_command_protocol::UseEmblemMaterialResult>
        response_materials;
    response_materials.reserve(materials.size());
    for (std::vector<AggregatedEmblemMaterial>::const_iterator material =
             materials.begin();
         material != materials.end();
         ++material) {
        const Inven_Item remaining_item = desired.GetInvenSlot(
            kMainInventory, material->material_slot);
        avatar_emblem_command_protocol::UseEmblemMaterialResult result = {
            material->material_slot,
            remaining_item.item_id_ ==
                    static_cast<int32_t>(material->emblem_item_id)
                ? static_cast<uint32_t>(remaining_item.get_add_info())
                : 0u};
        response_materials.push_back(result);
    }

    PacketBuf* const prepared_response = new (std::nothrow) PacketBuf;
    if (!prepared_response ||
        !avatar_emblem_command_protocol::BuildUseEmblemSuccess(
            *prepared_response,
            response_materials.empty() ? 0 : &response_materials[0],
            response_materials.size())) {
        delete prepared_response;
        user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 17);
        return 0;
    }
    UseEmblemCompletionContext* const completion =
        new (std::nothrow) UseEmblemCompletionContext;
    if (!completion) {
        delete prepared_response;
        user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 17);
        return 0;
    }
    try {
        completion->materials = materials;
    } catch (...) {
        delete completion;
        delete prepared_response;
        user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 17);
        return 0;
    }
    completion->avatar_slot = request.avatar_slot;
    avatar_emblem_mutation::DatabaseProjection projection;
    projection.avatar_mutation_kind =
        avatar_emblem_mutation::kDatabaseMutationJewelSocket;
    projection.avatar_ui_id = static_cast<uint32_t>(avatar_key);
    projection.expected_emblem = *current_emblem;
    projection.desired_emblem = next_emblem;
    if (!avatar_emblem_mutation::QueuePreparedMutation(
            user, ENUM_CMDPACKET_USE_EMBLEM, 17, expected, desired,
            prepared_response, projection, CompleteUseEmblem,
            DestroyUseEmblemCompletion, completion)) {
        delete completion;
        delete prepared_response;
        user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_EMBLEM, 17);
    }

    return 0;
}

// IDA_EA: 0x8233D12
// IDA_NAME: _ZN19Dispatcher_UseJewel4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_UseJewel::read(PacketBuf &,MSG_BASE &)
int Dispatcher_UseJewel::read(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

// IDA_EA: 0x8233D1C
// IDA_NAME: _ZN19Dispatcher_UseJewel7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_UseJewel::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_UseJewel::process(CUser* user,
                                 MSG_BASE& message,
                                 ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

// IDA_EA: 0x8596F18
// IDA_NAME: _ZN21Dispatcher_VerifyGoldC2Ev
// DEMANGLED: Dispatcher_VerifyGold::Dispatcher_VerifyGold(void)
Dispatcher_VerifyGold::Dispatcher_VerifyGold()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}

// IDA_EA: 0x8240B94
// IDA_NAME: _ZN21Dispatcher_VerifyGoldD2Ev
// DEMANGLED: Dispatcher_VerifyGold::~Dispatcher_VerifyGold()
// IDA_EA: 0x8240BC4
// IDA_NAME: _ZN21Dispatcher_VerifyGoldD0Ev
// DEMANGLED: Dispatcher_VerifyGold::~Dispatcher_VerifyGold()
Dispatcher_VerifyGold::~Dispatcher_VerifyGold() {}

// IDA_EA: 0x8223BC0
// IDA_NAME: _ZN21Dispatcher_VerifyGold12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: Dispatcher_VerifyGold::dispatch_sig(CUser *,PacketBuf &)
int Dispatcher_VerifyGold::dispatch_sig(CUser* user, PacketBuf& packet) {
    if (user->get_state() <= 2) {
        return 0;
    }

    unsigned short request_id = 0;
    if (packet.get_short(request_id) != 1) {
        return LineFunc(
            56945,
            "virtual int Dispatcher_VerifyGold::dispatch_sig(CUser*, PacketBuf&)",
            0,
            0);
    }
    // All three proven 140828 senders append a fixed u32 zero and finalize.
    uint32_t native_reserved_zero = 0xffffffffu;
    if (packet.get_int(native_reserved_zero) != 1 ||
        native_reserved_zero != 0u) {
        return LineFunc(
            56946,
            "virtual int Dispatcher_VerifyGold::dispatch_sig(CUser*, PacketBuf&)",
            0,
            0);
    }
    PacketGuard response;
    response.put_header(1, static_cast<int>(ENUM_CMDPACKET_VERIFY_GOLD));
    response.put_byte(1);
    response.put_short(request_id);
    response.put_int(user->getCurCharacMoney());
    response.finalize(true);
    user->Send(response);
    return 0;
}

// IDA_EA: 0x823405A
// IDA_NAME: _ZN21Dispatcher_VerifyGold4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_VerifyGold::read(PacketBuf &,MSG_BASE &)
int Dispatcher_VerifyGold::read(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

// IDA_EA: 0x8234064
// IDA_NAME: _ZN21Dispatcher_VerifyGold7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_VerifyGold::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_VerifyGold::process(CUser* user,
                                   MSG_BASE& message,
                                   ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}
