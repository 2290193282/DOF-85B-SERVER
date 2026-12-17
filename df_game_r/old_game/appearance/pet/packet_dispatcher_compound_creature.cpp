#include "old_game/appearance/pet/packet_dispatcher_compound_creature.h"

#include <stdint.h>
#include <string.h>

#include "common/config.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/system_time.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/etc/compound_creature_script.h"
#include "old_data/db/creature/compound_creature_marker.h"
#include "old_data/db/creature/creature_item_payload.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/player/core/cuser.h"


namespace {

const int kCompounderItemId = 2675001;
const int kActiveCreatureSlot =
    oldsrv::config::kCreatureInventoryEquippedCreatureSlot;
const INVEN_TYPE kMaterialInventory = static_cast<INVEN_TYPE>(1);
const INVEN_TYPE kCreatureInventory = static_cast<INVEN_TYPE>(3);
const eItemDelReason kCompoundDeleteReason =
    static_cast<eItemDelReason>(8);
const eItemAddReason kCompoundAddReason =
    static_cast<eItemAddReason>(8);

const uint8_t kErrorMissingItem = 17;
const uint8_t kErrorInvalidRequest = 22;
const uint8_t kErrorInvalidCreature = 23;
const uint8_t kErrorItemLocked = 213;

struct PendingCompound {
    PendingCompound()
        : token(0),
          charac_no(0),
          material_slot(0),
          first_slot(0),
          second_slot(0),
          first_uid(0),
          second_uid(0),
          result_item_id(0),
          result_slot(0),
          result_rare(false),
          result_duration_days(0),
          result_delete_tick(0),
          material_snapshot(),
          first_snapshot(),
          second_snapshot(),
          result_item() {}

    uint32_t token;
    int charac_no;
    int material_slot;
    int first_slot;
    int second_slot;
    int first_uid;
    int second_uid;
    int result_item_id;
    int result_slot;
    bool result_rare;
    int result_duration_days;
    int result_delete_tick;
    Inven_Item material_snapshot;
    Inven_Item first_snapshot;
    Inven_Item second_snapshot;
    Inven_Item result_item;
};

enum {
    kCompoundContextSignature = 0x2d,
    kCompoundContextSignatureShift = 26,
    kCompoundContextRareShift = 25,
    kCompoundContextSecondShift = 17,
    kCompoundContextFirstShift = 9,
    kCompoundContextMaterialMask = 0x1ff,
    kCompoundContextCreatureMask = 0xff,
};

bool PackCompoundContext(const PendingCompound& pending, uint32_t* value) {
    if (!value || pending.material_slot < 0 ||
        pending.material_slot > oldsrv::config::kMainInventoryLastSlot ||
        pending.first_slot < 0 ||
        pending.first_slot > oldsrv::config::kCreatureInventoryLastSlot ||
        pending.second_slot < 0 ||
        pending.second_slot > oldsrv::config::kCreatureInventoryLastSlot) {
        return false;
    }
    *value = (static_cast<uint32_t>(kCompoundContextSignature)
                  << kCompoundContextSignatureShift) |
             (static_cast<uint32_t>(pending.result_rare ? 1u : 0u)
                  << kCompoundContextRareShift) |
             (static_cast<uint32_t>(pending.second_slot)
                  << kCompoundContextSecondShift) |
             (static_cast<uint32_t>(pending.first_slot)
                  << kCompoundContextFirstShift) |
             static_cast<uint32_t>(pending.material_slot);
    return true;
}

bool UnpackCompoundContext(uint32_t value, PendingCompound* pending) {
    if (!pending ||
        (value >> kCompoundContextSignatureShift) !=
            static_cast<uint32_t>(kCompoundContextSignature)) {
        return false;
    }
    pending->result_rare =
        ((value >> kCompoundContextRareShift) & 1u) != 0u;
    pending->second_slot = static_cast<int>(
        (value >> kCompoundContextSecondShift) &
        kCompoundContextCreatureMask);
    pending->first_slot = static_cast<int>(
        (value >> kCompoundContextFirstShift) &
        kCompoundContextCreatureMask);
    pending->material_slot =
        static_cast<int>(value & kCompoundContextMaterialMask);
    return pending->material_slot <=
               oldsrv::config::kMainInventoryLastSlot &&
           pending->first_slot <=
               oldsrv::config::kCreatureInventoryLastSlot &&
           pending->second_slot <=
               oldsrv::config::kCreatureInventoryLastSlot;
}

bool SendCompoundError(CUser* user, uint8_t error) {
    return user &&
           user->SendCmdErrorPacket(ENUM_CMDPACKET_COMPOUND_CREATURE,
                                    error);
}

bool SameSnapshot(const Inven_Item* item, const Inven_Item& snapshot) {
    return item && memcmp(item, &snapshot, sizeof(snapshot)) == 0;
}

bool IsValidCreaturePrototype(CItem* prototype,
                              bool require_egg,
                              int* subtype) {
    if (!prototype || prototype->is_stackable() != 0) return false;
    CEquipItem* const equipment = static_cast<CEquipItem*>(prototype);
    const int type = equipment->get_sub_type();
    if (equipment->GetItemType() !=
            oldsrv::config::kEquipmentTypeCreature ||
        equipment->IsCreatureItem() == 0 || type < 0 || type > 1 ||
        (require_egg && type != 1)) {
        return false;
    }
    if (subtype) *subtype = type;
    return true;
}

bool IsLiveCreatureRecord(user_creature::CCreatureMgr* manager,
                          const Inven_Item& item,
                          int slot) {
    if (!manager || item.item_category_ != 5u || item.item_id_ <= 0 ||
        item.get_add_info() <= 0 || slot == kActiveCreatureSlot ||
        item.upgrade_separate_.IsTradeRestriction()) {
        return false;
    }
    user_creature::CCreatureItem* const creature =
        const_cast<user_creature::CCreatureItem*>(
            manager->FindCreatureItem(item.get_add_info()));
    return creature && creature->GetUid() == item.get_add_info() &&
           creature->GetSlotNo() == slot &&
           creature->GetItemId() == item.item_id_;
}

bool IsCreatureExpired(user_creature::CCreatureMgr* manager,
                       int creature_uid) {
    if (!manager) return true;
    const int expire_tick = manager->getExpireDate(creature_uid);
    CSystemTime* const system_time = GlobalData::system_time();
    return expire_tick > 0 && system_time &&
           expire_tick <= system_time->getCurSec();
}

void RestoreSources(CInventory* inventory,
                    const PendingCompound& pending) {
    if (!inventory) return;
    (void)inventory->update_item(kMaterialInventory,
                                 pending.material_slot,
                                 pending.material_snapshot);
    (void)inventory->update_item(kCreatureInventory,
                                 pending.first_slot,
                                 pending.first_snapshot);
    (void)inventory->update_item(kCreatureInventory,
                                 pending.second_slot,
                                 pending.second_snapshot);
}

bool PrepareCreatureRowState(user_creature::CDBMsgSender& sender,
                             const Inven_Item& item,
                             int charac_no,
                             int slot,
                             int creature_count,
                             uint8_t state) {
    Inven_Item copy = item;
    if (copy.get_add_info() <= 0 ||
        sender.SendMail(&copy,
                        charac_no,
                        slot,
                        18,
                        creature_count) != 1) {
        return false;
    }
    SIG_CREATURE_ITEM* const payload =
        sender.GetInBuffer<SIG_CREATURE_ITEM>();
    if (!payload) return false;
    // update_kind=0 deliberately suppresses SendMail's unrelated
    // creature_flag owner transition while retaining its stat update.
    payload->update_kind = 0;
    payload->detail.state = state;
    return true;
}

bool QueueNewRowCompensation(CUser* user, SIG_CREATURE_ITEM* signal) {
    return QueueCompoundCreatureInsertCompensation(
        user ? user->GetUID() : -1, signal);
}

void LogCompoundPersistenceBlocked(CUser* user,
                                   uint32_t token,
                                   const char* reason) {
    LogManager::logFormat(
        1,
        "packet_dispatcher_compound_creature.cpp",
        "LogCompoundPersistenceBlocked",
        0,
        "compound creature persistence blocked uid=%d token=%u reason=%s",
        user ? user->GetUID() : -1,
        token,
        reason ? reason : "unknown");
}

bool CompleteCompoundRollback(CUser* user,
                              user_creature::CCreatureMgr* manager,
                              SIG_CREATURE_ITEM* signal,
                              uint32_t token,
                              uint8_t error) {
    if (!manager ||
        !manager->WaitCompoundCreatureCompensation(token, false, false)) {
        LogCompoundPersistenceBlocked(
            user, token, "cannot enter new-row compensation phase");
        return false;
    }
    if (!QueueNewRowCompensation(user, signal)) {
        LogCompoundPersistenceBlocked(
            user, token, "new-row compensation queue rejected");
        return false;
    }

    // A zero ui_id is the signal136 failure result: no row was inserted, so
    // there is no durable work left to acknowledge and the owner can close.
    // A non-zero ui_id is different.  Its compensating signal138/update_kind
    // zero has no result packet, therefore queue acceptance cannot prove that
    // the row was deleted.  Keep the formal owner in compensation phase so a
    // duplicate signal136 can retry without exposing a false completion.
    const bool error_sent = SendCompoundError(user, error);
    if (signal->detail.ui_id == 0u) {
        const bool owner_released =
            manager->EndCompoundCreaturePersistence(token);
        return error_sent && owner_released;
    }

    bool source_rows_published = false;
    bool inventory_snapshot_published = false;
    if (!manager->GetCompoundCreatureCompensationProgress(
            token,
            &source_rows_published,
            &inventory_snapshot_published) ||
        source_rows_published || inventory_snapshot_published) {
        LogCompoundPersistenceBlocked(
            user, token, "new-row compensation owner state was lost");
        return false;
    }
    LogCompoundPersistenceBlocked(
        user,
        token,
        "new-row compensation queued without authoritative DB result; owner retained");
    return error_sent;
}

bool CompletePublishedCompoundRollback(
    CUser* user,
    CInventory* inventory,
    user_creature::CCreatureMgr* manager,
    SIG_CREATURE_ITEM* signal,
    const PendingCompound& pending,
    uint32_t token,
    bool source_rows_published,
    bool inventory_snapshot_published,
    uint8_t error) {
    if (!user || !inventory || !manager || !signal ||
        !manager->WaitCompoundCreatureCompensation(
            token,
            source_rows_published,
            inventory_snapshot_published)) {
        LogCompoundPersistenceBlocked(
            user, token, "cannot enter published-image compensation phase");
        return false;
    }

    Inven_Item result = pending.result_item;
    result.set_add_info(static_cast<int>(signal->detail.ui_id));
    user_creature::CDBMsgSender delete_result(
        static_cast<ENUM_INTERNALPACKET>(138), user);
    if (!PrepareCreatureRowState(delete_result,
                                 result,
                                 pending.charac_no,
                                 pending.result_slot,
                                 manager->GetCreatureItemSize(),
                                 1u)) {
        LogCompoundPersistenceBlocked(
            user, token, "cannot prepare result-row compensation");
        return false;
    }

    bool creature_rows_queued = false;
    if (source_rows_published) {
        user_creature::CDBMsgSender restore_first(
            static_cast<ENUM_INTERNALPACKET>(138), user);
        user_creature::CDBMsgSender restore_second(
            static_cast<ENUM_INTERNALPACKET>(138), user);
        if (!PrepareCreatureRowState(restore_first,
                                     pending.first_snapshot,
                                     pending.charac_no,
                                     pending.first_slot,
                                     manager->GetCreatureItemSize(),
                                     0u) ||
            !PrepareCreatureRowState(restore_second,
                                     pending.second_snapshot,
                                     pending.charac_no,
                                     pending.second_slot,
                                     manager->GetCreatureItemSize(),
                                     0u)) {
            LogCompoundPersistenceBlocked(
                user, token, "cannot prepare source-row compensation");
            return false;
        }
        creature_rows_queued =
            delete_result.SendBatch(restore_first, restore_second) == 1;
    } else {
        creature_rows_queued = delete_result.Send() == 1;
    }

    bool inventory_queued = true;
    if (inventory_snapshot_published) {
        user->enableSaveInven();
        inventory_queued = user->SaveInventory() == 1;
    }
    if (!creature_rows_queued || !inventory_queued) {
        LogCompoundPersistenceBlocked(
            user, token, "published-image compensation queue rejected");
        return false;
    }

    // The creature-row restore/delete messages and SaveInventory are
    // asynchronous queues without a compound-transaction success reply.
    // Preserve the owner plus the published-image bits.  Releasing it here
    // would make queue acceptance indistinguishable from durable rollback.
    bool retained_source_rows = false;
    bool retained_inventory_snapshot = false;
    if (!manager->GetCompoundCreatureCompensationProgress(
            token,
            &retained_source_rows,
            &retained_inventory_snapshot) ||
        retained_source_rows != source_rows_published ||
        retained_inventory_snapshot != inventory_snapshot_published) {
        LogCompoundPersistenceBlocked(
            user, token, "published-image compensation owner state was lost");
        return false;
    }
    LogCompoundPersistenceBlocked(
        user,
        token,
        "published-image compensation queued without authoritative DB result; owner retained");
    return SendCompoundError(user, error);
}

bool RevalidatePending(CUser* user,
                       CInventory* inventory,
                       user_creature::CCreatureMgr* manager,
                       const PendingCompound& pending) {
    if (!user || user->get_state() != 3 || !user->getCurCharacR() ||
        user->getCurCharacNo() != pending.charac_no || user->CheckInTrade() ||
        private_store::GetInstancePrivateStoreMgr()->IsBusyPrivateStore(user) ||
        !inventory || !manager) {
        return false;
    }
    if (user->CheckItemLock(kMaterialInventory, pending.material_slot) ||
        user->CheckItemLock(kCreatureInventory, pending.first_slot) ||
        user->CheckItemLock(kCreatureInventory, pending.second_slot)) {
        return false;
    }
    const Inven_Item* const material = inventory->GetInvenRef(
        kMaterialInventory, pending.material_slot);
    const Inven_Item* const first = inventory->GetInvenRef(
        kCreatureInventory, pending.first_slot);
    const Inven_Item* const second = inventory->GetInvenRef(
        kCreatureInventory, pending.second_slot);
    return SameSnapshot(material, pending.material_snapshot) &&
           SameSnapshot(first, pending.first_snapshot) &&
           SameSnapshot(second, pending.second_snapshot) &&
           IsLiveCreatureRecord(manager, *first, pending.first_slot) &&
           IsLiveCreatureRecord(manager, *second, pending.second_slot) &&
           !IsCreatureExpired(manager, pending.first_uid) &&
           !IsCreatureExpired(manager, pending.second_uid);
}

void DecodeCompatibleItem(const SIG_CREATURE_ITEM& signal,
                          Inven_Item* item) {
    if (!item) return;
    Inven_Item_Compatible compatible;
    compatible.seal_or_state_ = signal.inven_item_copy.item_flag;
    compatible.item_category_ = signal.inven_item_copy.item_type;
    compatible.item_id_ =
        static_cast<int32_t>(signal.inven_item_copy.item_id);
    compatible.item_attr_ = signal.inven_item_copy.item_attr;
    compatible.add_info_ = signal.inven_item_copy.add_info;
    compatible.avatar_select_ = signal.inven_item_copy.endurance;
    compatible.extend_info_ = signal.inven_item_copy.expire_date;
    compatible.amplify_option_ = signal.inven_item_copy.amplify_option;
    compatible.globally_unique_id_ = signal.inven_item_copy.identifier;
    compatible.makeInvenItem(*item);
}

bool BuildPendingFromInsertResult(
    CUser* user,
    CInventory* inventory,
    user_creature::CCreatureMgr* manager,
    SIG_CREATURE_ITEM* signal,
    PendingCompound* pending) {
    if (!user || !inventory || !manager || !signal || !pending ||
        !UnpackCompoundContext(signal->previous_creature_flag, pending)) {
        return false;
    }
    pending->token = signal->previous_charac_no;
    pending->charac_no = static_cast<int>(signal->detail.charac_no);
    pending->result_slot = static_cast<int>(signal->detail.slot);
    pending->result_item_id =
        static_cast<int>(signal->inven_item_copy.item_id);
    pending->result_duration_days = signal->detail.expiration_value;
    pending->result_delete_tick = signal->detail.delete_tick;
    if (pending->charac_no != user->getCurCharacNo() ||
        pending->result_slot != pending->first_slot ||
        pending->first_slot == pending->second_slot ||
        pending->first_slot == kActiveCreatureSlot ||
        pending->second_slot == kActiveCreatureSlot ||
        signal->detail.ui_id == 0u) {
        return false;
    }

    const Inven_Item* const material = inventory->GetInvenRef(
        kMaterialInventory, pending->material_slot);
    const Inven_Item* const first = inventory->GetInvenRef(
        kCreatureInventory, pending->first_slot);
    const Inven_Item* const second = inventory->GetInvenRef(
        kCreatureInventory, pending->second_slot);
    if (!material || material->item_id_ != kCompounderItemId ||
        material->get_add_info() < 1 || !first || !second ||
        first->get_add_info() <= 0 || second->get_add_info() <= 0 ||
        first->get_add_info() == second->get_add_info()) {
        return false;
    }

    CItem* const material_prototype =
        G_CDataManager()->find_item(material->item_id_);
    CItem* const first_prototype =
        G_CDataManager()->find_item(first->item_id_);
    CItem* const second_prototype =
        G_CDataManager()->find_item(second->item_id_);
    CItem* const result_prototype =
        G_CDataManager()->find_item(pending->result_item_id);
    if (!material_prototype || material_prototype->is_stackable() != 1 ||
        !IsValidCreaturePrototype(first_prototype, false, 0) ||
        !IsValidCreaturePrototype(second_prototype, false, 0) ||
        !IsValidCreaturePrototype(result_prototype, true, 0) ||
        compound_creature::IsUncompoundable(first->item_id_) ||
        compound_creature::IsUncompoundable(second->item_id_)) {
        return false;
    }

    pending->material_snapshot = *material;
    pending->first_snapshot = *first;
    pending->second_snapshot = *second;
    pending->first_uid = first->get_add_info();
    pending->second_uid = second->get_add_info();
    DecodeCompatibleItem(*signal, &pending->result_item);
    return pending->result_item.item_id_ == pending->result_item_id &&
           pending->result_item.item_category_ == 5u;
}

bool SendCompoundSuccess(CUser* user, const PendingCompound& pending) {
    if (!user) return false;
    PacketGuard response;
    if (response.put_header(1, ENUM_CMDPACKET_COMPOUND_CREATURE) != 1 ||
        response.put_byte(1) != 1 || response.put_byte(3) != 1 ||
        response.put_byte(0) != 1 ||
        response.put_short(pending.material_slot) != 1 ||
        response.put_int(1) != 1 || response.put_byte(7) != 1 ||
        response.put_short(pending.first_slot) != 1 ||
        response.put_int(1) != 1 || response.put_byte(7) != 1 ||
        response.put_short(pending.second_slot) != 1 ||
        response.put_int(1) != 1 ||
        response.put_short(pending.result_slot) != 1 ||
        response.put_int(pending.result_item_id) != 1 ||
        response.put_byte(pending.result_rare ? 1 : 0) != 1 ||
        response.finalize(true) == 0 || !response.is_finallized() ||
        response.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    return user->Send(response) == 1;
}

}  // namespace

bool QueueCompoundCreatureInsertCompensation(int user_index,
                                              SIG_CREATURE_ITEM* signal) {
    if (!signal) return false;
    if (signal->detail.ui_id == 0u) return true;
    Inven_Item item;
    item.item_id_ = static_cast<int>(signal->inven_item_copy.item_id);
    item.item_category_ = signal->inven_item_copy.item_type;
    item.set_add_info(static_cast<int>(signal->detail.ui_id));
    user_creature::CDBMsgSender sender(static_cast<ENUM_INTERNALPACKET>(138),
                                       user_index);
    if (!PrepareCreatureRowState(sender,
                                 item,
                                 static_cast<int>(signal->detail.charac_no),
                                 static_cast<int>(signal->detail.slot),
                                 1,
                                 1u)) {
        return false;
    }
    return sender.Send() == 1;
}


Dispatcher_CompoundCreature::Dispatcher_CompoundCreature()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}

Dispatcher_CompoundCreature::~Dispatcher_CompoundCreature() {}

int Dispatcher_CompoundCreature::dispatch_sig(CUser* user,
                                                PacketBuf& packet) {
    uint16_t material_slot_wire = 0;
    uint16_t first_slot_wire = 0;
    uint16_t second_slot_wire = 0;
    if (packet.get_short(material_slot_wire) != 1 ||
        packet.get_short(first_slot_wire) != 1 ||
        packet.get_short(second_slot_wire) != 1) {
        SendCompoundError(user, kErrorMissingItem);
        return 0;
    }

    if (!user || user->get_state() != 3 || !user->getCurCharacR() ||
        user->CheckInTrade() ||
        private_store::GetInstancePrivateStoreMgr()->IsBusyPrivateStore(user)) {
        SendCompoundError(user, kErrorInvalidRequest);
        return 0;
    }

    const int material_slot = static_cast<int>(material_slot_wire);
    const int first_slot = static_cast<int>(first_slot_wire);
    const int second_slot = static_cast<int>(second_slot_wire);
    if (first_slot == second_slot || first_slot == kActiveCreatureSlot ||
        second_slot == kActiveCreatureSlot) {
        SendCompoundError(user, kErrorInvalidCreature);
        return 0;
    }

    CInventory* const inventory = user->getCurCharacInvenW();
    user_creature::CCreatureMgr* const manager =
        inventory ? inventory->GetCreatureMgrW() : 0;
    if (!inventory || !manager ||
        inventory->CheckValidSlot(kMaterialInventory, material_slot) != 1 ||
        inventory->CheckValidSlot(kCreatureInventory, first_slot) != 1 ||
        inventory->CheckValidSlot(kCreatureInventory, second_slot) != 1) {
        SendCompoundError(user, kErrorMissingItem);
        return 0;
    }
    if (user->CheckItemLock(kMaterialInventory, material_slot) ||
        user->CheckItemLock(kCreatureInventory, first_slot) ||
        user->CheckItemLock(kCreatureInventory, second_slot)) {
        SendCompoundError(user, kErrorItemLocked);
        return 0;
    }

    const Inven_Item* const material_ref = inventory->GetInvenRef(
        kMaterialInventory, material_slot);
    const Inven_Item* const first_ref = inventory->GetInvenRef(
        kCreatureInventory, first_slot);
    const Inven_Item* const second_ref = inventory->GetInvenRef(
        kCreatureInventory, second_slot);
    if (!material_ref || material_ref->item_id_ != kCompounderItemId ||
        material_ref->get_add_info() < 1 || !first_ref || !second_ref) {
        SendCompoundError(user, kErrorMissingItem);
        return 0;
    }
    CItem* const material_prototype =
        G_CDataManager()->find_item(material_ref->item_id_);
    if (!material_prototype || material_prototype->is_stackable() != 1) {
        SendCompoundError(user, kErrorInvalidRequest);
        return 0;
    }

    int first_subtype = -1;
    int second_subtype = -1;
    CItem* const first_prototype =
        G_CDataManager()->find_item(first_ref->item_id_);
    CItem* const second_prototype =
        G_CDataManager()->find_item(second_ref->item_id_);
    if (!IsValidCreaturePrototype(first_prototype, false, &first_subtype) ||
        !IsValidCreaturePrototype(second_prototype, false, &second_subtype) ||
        compound_creature::IsUncompoundable(first_ref->item_id_) ||
        compound_creature::IsUncompoundable(second_ref->item_id_) ||
        first_ref->get_add_info() == second_ref->get_add_info() ||
        !IsLiveCreatureRecord(manager, *first_ref, first_slot) ||
        !IsLiveCreatureRecord(manager, *second_ref, second_slot) ||
        IsCreatureExpired(manager, first_ref->get_add_info()) ||
        IsCreatureExpired(manager, second_ref->get_add_info())) {
        SendCompoundError(user, kErrorInvalidCreature);
        return 0;
    }

    int result_item_id = 0;
    bool result_rare = false;
    const int egg_count = (first_subtype == 1 ? 1 : 0) +
                          (second_subtype == 1 ? 1 : 0);
    if (!compound_creature::SelectResult(egg_count,
                                          result_item_id,
                                          result_rare)) {
        SendCompoundError(user, kErrorInvalidRequest);
        return 0;
    }
    CItem* const result_prototype =
        G_CDataManager()->find_item(result_item_id);
    if (!IsValidCreaturePrototype(result_prototype, true, 0)) {
        SendCompoundError(user, kErrorInvalidRequest);
        return 0;
    }

    Inven_Item result_item;
    result_item.item_id_ = result_item_id;
    static_cast<CEquipItem*>(result_prototype)->make_item(result_item);
    if (result_item.item_category_ != 5u ||
        !user_creature::CCreatureItemConverter::SetEggItem(&result_item) ||
        result_item.item_id_ != result_item_id) {
        SendCompoundError(user, kErrorInvalidRequest);
        return 0;
    }

    // Shadow the exact three deletes and deterministic reuse of the first
    // creature slot before allocating any DB request or mutating live state.
    CInventory shadow;
    InventoryMemory shadow_memory;
    shadow.SetInventoryMemory(&shadow_memory);
    shadow.setCopy(*user->getCurCharacInvenRefR());
    if (shadow.delete_item(kMaterialInventory,
                           material_slot,
                           1,
                           kCompoundDeleteReason,
                           false) != 1 ||
        shadow.delete_item(kCreatureInventory,
                           first_slot,
                           1,
                           kCompoundDeleteReason,
                           false) != 1 ||
        shadow.delete_item(kCreatureInventory,
                           second_slot,
                           1,
                           kCompoundDeleteReason,
                           false) != 1 ||
        shadow.insertCreatureIntoSpecificSlot(result_item,
                                               first_slot,
                                               kCompoundAddReason,
                                               false) != first_slot) {
        SendCompoundError(user, kErrorMissingItem);
        return 0;
    }

    PendingCompound pending;
    pending.charac_no = user->getCurCharacNo();
    pending.material_slot = material_slot;
    pending.first_slot = first_slot;
    pending.second_slot = second_slot;
    pending.first_uid = first_ref->get_add_info();
    pending.second_uid = second_ref->get_add_info();
    pending.result_item_id = result_item_id;
    pending.result_slot = first_slot;
    pending.result_rare = result_rare;
    pending.result_duration_days = result_prototype->getUsablePeriod();
    pending.result_delete_tick = result_prototype->getExpirationDate();
    pending.material_snapshot = *material_ref;
    pending.first_snapshot = *first_ref;
    pending.second_snapshot = *second_ref;
    pending.result_item = result_item;
    uint32_t context = 0u;
    if (!PackCompoundContext(pending, &context) ||
        !manager->BeginCompoundCreaturePersistence(&pending.token)) {
        SendCompoundError(user, kErrorInvalidRequest);
        return 0;
    }

    user_creature::CDBMsgSender sender(static_cast<ENUM_INTERNALPACKET>(135),
                                       user);
    if (sender.InsertCreatureItem(user,
                                  &pending.result_item,
                                  pending.result_slot,
                                  8,
                                  manager->GetCreatureItemSize(),
                                  pending.result_duration_days,
                                  pending.result_delete_tick) != 1) {
        (void)manager->EndCompoundCreaturePersistence(pending.token);
        SendCompoundError(user, kErrorInvalidRequest);
        return 0;
    }
    SIG_CREATURE_ITEM* const insert =
        sender.GetInBuffer<SIG_CREATURE_ITEM>();
    if (!insert) {
        (void)manager->EndCompoundCreaturePersistence(pending.token);
        SendCompoundError(user, kErrorInvalidRequest);
        return 0;
    }
    insert->update_kind = compound_creature::kInsertUpdateKind;
    insert->previous_charac_no = pending.token;
    insert->previous_creature_flag = context;
    if (sender.Send() != 1) {
        (void)manager->EndCompoundCreaturePersistence(pending.token);
        SendCompoundError(user, kErrorInvalidRequest);
    }
    // Success is intentionally deferred until signal136 supplies a durable
    // creature_items.ui_id.  No source record has changed at this point.
    return 0;
}

int Dispatcher_CompoundCreature::read(PacketBuf& packet,
                                       MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_CompoundCreature::process(CUser* user,
                                          MSG_BASE& message,
                                          ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

bool HandleCompoundCreatureInsertResult(CUser* user,
                                        SIG_CREATURE_ITEM* signal) {
    if (!signal ||
        signal->update_kind != compound_creature::kInsertUpdateKind) {
        return false;
    }

    const uint32_t token = signal->previous_charac_no;
    CInventory* const inventory =
        user ? user->getCurCharacInvenW() : 0;
    user_creature::CCreatureMgr* const manager =
        inventory ? inventory->GetCreatureMgrW() : 0;
    if (!manager ||
        !manager->ClaimCompoundCreaturePersistence(token)) {
        // Duplicate, reset, or session-mismatched callback: retry any
        // compensation still owned by this manager.  An unmatched callback
        // has no safe in-process owner and is drained by DB compensation only.
        bool owner_waiting = false;
        bool source_rows_published = false;
        bool inventory_snapshot_published = false;
        if (manager) {
            owner_waiting =
                manager->GetCompoundCreatureCompensationProgress(
                    token,
                    &source_rows_published,
                    &inventory_snapshot_published) ||
                manager->WaitCompoundCreatureCompensation(
                    token, false, false);
        }
        if (owner_waiting &&
            (source_rows_published || inventory_snapshot_published)) {
            PendingCompound pending;
            if (!BuildPendingFromInsertResult(
                    user, inventory, manager, signal, &pending)) {
                LogCompoundPersistenceBlocked(
                    user,
                    token,
                    "cannot rebuild published-image compensation");
                return false;
            }
            return CompletePublishedCompoundRollback(
                user,
                inventory,
                manager,
                signal,
                pending,
                token,
                source_rows_published,
                inventory_snapshot_published,
                kErrorInvalidRequest);
        }
        if (!QueueNewRowCompensation(user, signal)) {
            LogCompoundPersistenceBlocked(
                user, token, "stale result compensation queue rejected");
            return false;
        }
        if (owner_waiting) {
            if (signal->detail.ui_id == 0u) {
                if (!manager->EndCompoundCreaturePersistence(token)) {
                    LogCompoundPersistenceBlocked(
                        user,
                        token,
                        "failed-insert compensation owner release failed");
                    return false;
                }
            } else {
                bool retained_source_rows = false;
                bool retained_inventory_snapshot = false;
                if (!manager->GetCompoundCreatureCompensationProgress(
                        token,
                        &retained_source_rows,
                        &retained_inventory_snapshot) ||
                    retained_source_rows || retained_inventory_snapshot) {
                    LogCompoundPersistenceBlocked(
                        user,
                        token,
                        "stale compensation owner state was lost");
                    return false;
                }
                LogCompoundPersistenceBlocked(
                    user,
                    token,
                    "stale compensation retried without authoritative DB result; owner retained");
            }
        } else if (signal->detail.ui_id != 0u) {
            LogCompoundPersistenceBlocked(
                user,
                token,
                "stale compensation queued without a live owner or authoritative DB result");
        }
        return true;
    }

    PendingCompound pending;
    if (!BuildPendingFromInsertResult(
            user, inventory, manager, signal, &pending)) {
        return CompleteCompoundRollback(user,
                                        manager,
                                        signal,
                                        token,
                                        kErrorInvalidRequest);
    }

    if (!RevalidatePending(user, inventory, manager, pending)) {
        return CompleteCompoundRollback(user,
                                        manager,
                                        signal,
                                        token,
                                        kErrorInvalidCreature);
    }

    // Allocate both old-row update streams before touching memory.  They use
    // the existing signal138/stat=1 owner and deliberately suppress its mail
    // ownership branch with update_kind=0.
    user_creature::CDBMsgSender delete_first(
        static_cast<ENUM_INTERNALPACKET>(138), user);
    user_creature::CDBMsgSender delete_second(
        static_cast<ENUM_INTERNALPACKET>(138), user);
    if (!PrepareCreatureRowState(delete_first,
                                 pending.first_snapshot,
                                 pending.charac_no,
                                 pending.first_slot,
                                 manager->GetCreatureItemSize(),
                                 1u) ||
        !PrepareCreatureRowState(delete_second,
                                 pending.second_snapshot,
                                 pending.charac_no,
                                 pending.second_slot,
                                 manager->GetCreatureItemSize(),
                                 1u)) {
        return CompleteCompoundRollback(user,
                                        manager,
                                        signal,
                                        token,
                                        kErrorInvalidRequest);
    }

    if (!RevalidatePending(user, inventory, manager, pending)) {
        return CompleteCompoundRollback(user,
                                        manager,
                                        signal,
                                        token,
                                        kErrorInvalidCreature);
    }

    if (inventory->delete_item(kMaterialInventory,
                               pending.material_slot,
                               1,
                               kCompoundDeleteReason,
                               true) != 1 ||
        inventory->delete_item(kCreatureInventory,
                               pending.first_slot,
                               1,
                               kCompoundDeleteReason,
                               true) != 1 ||
        inventory->delete_item(kCreatureInventory,
                               pending.second_slot,
                               1,
                               kCompoundDeleteReason,
                               true) != 1) {
        RestoreSources(inventory, pending);
        return CompleteCompoundRollback(user,
                                        manager,
                                        signal,
                                        token,
                                        kErrorInvalidCreature);
    }

    if (inventory->insertCreatureIntoSpecificSlot(pending.result_item,
                                                   pending.result_slot,
                                                   kCompoundAddReason,
                                                   true) !=
        pending.result_slot) {
        RestoreSources(inventory, pending);
        return CompleteCompoundRollback(user,
                                        manager,
                                        signal,
                                        token,
                                        kErrorMissingItem);
    }

    const int expire_time = pending.result_duration_days != 0 ||
                            pending.result_delete_tick == 0
        ? 86400 * pending.result_duration_days
        : pending.result_delete_tick -
              (GlobalData::system_time()
                   ? GlobalData::system_time()->getCurSec()
                   : 0);
    manager->setTempExpireTime(expire_time);
    if (manager->InsertCreatureItemResult(signal) != 1) {
        manager->setTempExpireTime(-1);
        user_creature::CCreatureItem* const inserted =
            const_cast<user_creature::CCreatureItem*>(
                manager->FindCreatureItem(signal->detail.ui_id));
        if (inserted && inserted->GetSlotNo() == pending.result_slot &&
            inserted->GetItemId() == pending.result_item_id) {
            (void)manager->UnregisterCreatureItem(signal->detail.ui_id);
        }
        RestoreSources(inventory, pending);
        return CompleteCompoundRollback(user,
                                        manager,
                                        signal,
                                        token,
                                        kErrorInvalidRequest);
    }

    user->enableSaveInven();
    const bool source_deletes_queued =
        delete_first.SendBatch(delete_second) == 1;
    const bool inventory_queued = user->SaveInventory() == 1;
    if (!source_deletes_queued || !inventory_queued) {
        manager->setTempExpireTime(-1);
        user_creature::CCreatureItem* const inserted =
            const_cast<user_creature::CCreatureItem*>(
                manager->FindCreatureItem(signal->detail.ui_id));
        if (inserted && inserted->GetSlotNo() == pending.result_slot &&
            inserted->GetItemId() == pending.result_item_id) {
            (void)manager->UnregisterCreatureItem(signal->detail.ui_id);
        }
        RestoreSources(inventory, pending);
        return CompletePublishedCompoundRollback(
            user,
            inventory,
            manager,
            signal,
            pending,
            token,
            source_deletes_queued,
            inventory_queued,
            kErrorInvalidRequest);
    }

    if (manager->ConsumeCompoundCreatureItems(pending.first_uid,
                                              pending.second_uid) != 1) {
        manager->setTempExpireTime(-1);
        user_creature::CCreatureItem* const inserted =
            const_cast<user_creature::CCreatureItem*>(
                manager->FindCreatureItem(signal->detail.ui_id));
        if (inserted && inserted->GetSlotNo() == pending.result_slot &&
            inserted->GetItemId() == pending.result_item_id) {
            (void)manager->UnregisterCreatureItem(signal->detail.ui_id);
        }
        RestoreSources(inventory, pending);
        return CompletePublishedCompoundRollback(
            user,
            inventory,
            manager,
            signal,
            pending,
            token,
            true,
            true,
            kErrorInvalidRequest);
    }

    const bool creature_info_sent = manager->SendCreatureItemInfo(signal) == 1;
    const bool success_sent = creature_info_sent &&
                              SendCompoundSuccess(user, pending);
    const bool owner_released =
        manager->EndCompoundCreaturePersistence(token);
    return success_sent && creature_info_sent && owner_released;
}

namespace user_creature {

int CCreatureMgr::ConsumeCompoundCreatureItems(int first_uid,
                                               int second_uid) {
    if (first_uid <= 0 || second_uid <= 0 || first_uid == second_uid) {
        return 0;
    }
    CCreatureItemMap::iterator first = creature_items_.find(first_uid);
    CCreatureItemMap::iterator second = creature_items_.find(second_uid);
    if (first == creature_items_.end() || second == creature_items_.end() ||
        !first->second || !second->second || first->second == second->second) {
        return 0;
    }

    CCreatureItem* const first_item = first->second;
    CCreatureItem* const second_item = second->second;
    creature_items_.erase(first);
    creature_items_.erase(second);
    GetInstanceCreatureItemFactory()->FreeCreatureItem(first_item);
    GetInstanceCreatureItemFactory()->FreeCreatureItem(second_item);
    return 1;
}

}  // namespace user_creature
