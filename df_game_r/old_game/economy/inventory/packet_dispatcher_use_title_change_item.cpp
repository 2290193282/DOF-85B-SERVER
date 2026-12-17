#include "old_game/economy/inventory/packet_dispatcher_use_title_change_item.h"

#include <stddef.h>
#include <stdint.h>
#include <cstring>

#include "common/config.h"
#include "common/manager/global_tools.h"
#include "common/manager/server_utility.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/etc/arad_title_change_script.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/economy/trade/item_trade_notification_protocol.h"
#include "old_game/player/core/cuser.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

#include <vector>

namespace {

const INVEN_TYPE kTitleChangeInventory = static_cast<INVEN_TYPE>(1);
const ENUM_ITEMSPACE kTitleChangeItemSpace = static_cast<ENUM_ITEMSPACE>(0);
const eItemDelReason kTitleChangeMaterialDeleteReason = static_cast<eItemDelReason>(3);

const uint8_t kErrorMissingItem = 4;
const uint8_t kErrorInvalidItem = 17;
const uint8_t kErrorOnlyEquipment = 19;
const uint8_t kErrorItemLocked = 213;

// Weighted pick over one parsed aradtitlechange_sub.etc outcome list.


int32_t PickTitleChangeOutcome(const std::vector<arad_title_change::Outcome>& outcomes) {
  int64_t total_weight = 0;
  for (std::vector<arad_title_change::Outcome>::const_iterator it = outcomes.begin();
       it != outcomes.end();
       ++it) {
    total_weight += it->weight;
  }
  if (total_weight <= 0 || total_weight > static_cast<int64_t>(INT32_MAX)) {
    return 0;
  }
  uint32_t roll = get_rand_int(static_cast<int>(total_weight));
  for (std::vector<arad_title_change::Outcome>::const_iterator it = outcomes.begin();
       it != outcomes.end();
       ++it) {
    if (roll < static_cast<uint32_t>(it->weight)) {
      return it->item_id;
    }
    roll -= static_cast<uint32_t>(it->weight);
  }
  return 0;
}


void SendTitleChangeError(CUser* user, uint8_t error) {
  if (user) {
    user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_TITLE_CHANGE_ITEM, error);
  }
}


bool IsTitlePrototype(CItem* item) {
  return item && !item->is_stackable() && item->vtable_ &&
         item->vtable_->get_item_type(item) == oldsrv::config::kEquipmentTypeTitle;
}


bool BuildTitleChangeInventoryProjection(CInventory& inventory,
                                         uint16_t material_slot,
                                         uint16_t target_slot,
                                         PacketGuard& packet) {
  // Current-CN NOTI14 reuses an existing ordinary equipment prototype even
  // when its incoming item ID changes. Its -1 row removes that object; the
  // following row at the same slot then constructs the new prototype.
  // Keep all three ordered rows in one finalized network-only projection.
  item_trade_notification::ItemNotificationTail empty_tail = {};
  return packet.get() && packet.put_header(0, ENUM_NOTIPACKET_UPDATE_ITEM_LIST) == 1 &&
         packet.put_byte(static_cast<int>(kTitleChangeItemSpace)) == 1 &&
         packet.put_short(3) == 1 &&
         item_trade_notification::AppendEmptyItemNotificationRecord(
             *packet.get(), target_slot, -1, 0, empty_tail) &&
         inventory.MakeItemPacket(kTitleChangeInventory, target_slot, packet) == 1 &&
         inventory.MakeItemPacket(kTitleChangeInventory, material_slot, packet) == 1 &&
         packet.finalize(true) != 0 && packet.is_finallized() &&
         packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}


} // namespace


Dispatcher_UseTitleChangeItem::Dispatcher_UseTitleChangeItem()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {
}


Dispatcher_UseTitleChangeItem::~Dispatcher_UseTitleChangeItem() {
}


int Dispatcher_UseTitleChangeItem::dispatch_sig(CUser* user, PacketBuf& packet) {
  uint16_t material_slot = 0;
  uint16_t target_slot = 0;
  if (packet.get_short(material_slot) != 1 || packet.get_short(target_slot) != 1) {
    return 0;
  }

  // CLIENT_IDA_EVIDENCE: sub_9AC5F0 writes exactly the two u16 slots.
  // The title-change window is a town inventory action; preserve the same
  // mutation guards used by the other ordinary-inventory item dispatchers.
  // GetInstancePrivateStoreMgr owns a function-local static manager and
  // therefore cannot return null during this guard.
  if (!user || user->get_state() != 3 || user->CheckInTrade() ||
      private_store::GetInstancePrivateStoreMgr()->IsBusyPrivateStore(user) ||
      !user->getCurCharacR()) {
    SendTitleChangeError(user, kErrorOnlyEquipment);
    return 0;
  }
  if (material_slot == target_slot) {
    SendTitleChangeError(user, kErrorInvalidItem);
    return 0;
  }
  LogManager::logFormat(1,
                        "title_change",
                        __PRETTY_FUNCTION__,
                        0,
                        "[TITLE_CHANGE][REQUEST] charac=%d material_slot=%u target_slot=%u",
                        user->getCurCharacNo(),
                        material_slot,
                        target_slot);

  const CInventory* const readable_inventory = user->getCurCharacInvenR();
  if (readable_inventory->CheckValidSlot(static_cast<int>(kTitleChangeInventory),
                                         static_cast<int>(material_slot)) != 1 ||
      readable_inventory->CheckValidSlot(static_cast<int>(kTitleChangeInventory),
                                         static_cast<int>(target_slot)) != 1) {
    SendTitleChangeError(user, kErrorMissingItem);
    return 0;
  }
  const Inven_Item* const material =
      readable_inventory->GetInvenRef(kTitleChangeInventory, static_cast<int>(material_slot));
  const Inven_Item* const target =
      readable_inventory->GetInvenRef(kTitleChangeInventory, static_cast<int>(target_slot));
  if (!material || material->get_add_info() < 1 || !target || !target->item_id_) {
    SendTitleChangeError(user, kErrorMissingItem);
    return 0;
  }

  const arad_title_change::MaterialRule* const material_rule =
      arad_title_change::FindMaterialRule(material->item_id_);
  CItem* const material_prototype = G_CDataManager()->find_item(material->item_id_);
  if (!material_rule || !material_prototype || !material_prototype->is_stackable()) {
    SendTitleChangeError(user, kErrorInvalidItem);
    return 0;
  }

  const arad_title_change::SourceRule* const rule =
      arad_title_change::FindSourceRule(target->item_id_);
  const int32_t success_rate =
      rule ? arad_title_change::GetSuccessRate(*material_rule, target->item_id_) : -1;
  if (!rule || success_rate < 0) {
    SendTitleChangeError(user, kErrorInvalidItem);
    return 0;
  }
  CItem* const source_prototype = G_CDataManager()->find_item(target->item_id_);
  if (target->item_category_ != 1 || !IsTitlePrototype(source_prototype)) {
    SendTitleChangeError(user, kErrorOnlyEquipment);
    return 0;
  }
  if (user->CheckItemLock(kTitleChangeInventory, static_cast<int>(material_slot)) ||
      user->CheckItemLock(kTitleChangeInventory, static_cast<int>(target_slot))) {
    SendTitleChangeError(user, kErrorItemLocked);
    return 0;
  }

  const int32_t source_item_id = target->item_id_;
  const bool succeeded =
      success_rate > 0 && static_cast<int32_t>(get_rand_int(10000)) < success_rate;
  const int32_t result_item_id =
      PickTitleChangeOutcome(succeeded ? rule->success_items : rule->failure_items);
  if (result_item_id <= 0) {
    SendTitleChangeError(user, kErrorInvalidItem);
    return 0;
  }
  CItem* const result_prototype = G_CDataManager()->find_item(result_item_id);
  if (!IsTitlePrototype(result_prototype)) {
    SendTitleChangeError(user, kErrorInvalidItem);
    return 0;
  }

  // Both outcome descriptions say the old magic/enchant state disappears.
  // Generate from the result prototype instead of retaining any per-instance
  // fields from the source.  CEquipItem::make_item resets attributes,
  // extension/amplification/random-option state and creates a new identity.
  Inven_Item replacement;
  replacement.item_id_ = result_item_id;
  result_prototype->vtable_->make_item(result_prototype, replacement);
  replacement.item_id_ = result_item_id;
  if (replacement.item_category_ != 1) {
    SendTitleChangeError(user, kErrorOnlyEquipment);
    return 0;
  }

  // Preflight against an isolated inventory copy.  The live update then has
  // no slot/capacity failure point after the material is consumed.
  Inven_Item material_snapshot;
  std::memcpy(&material_snapshot, material, sizeof(material_snapshot));
  CInventory shadow_inventory;
  InventoryMemory shadow_memory;
  if (!shadow_inventory.SetInventoryMemory(&shadow_memory) ||
      !shadow_inventory.setCopy(*user->getCurCharacInvenRefR())) {
    SendTitleChangeError(user, kErrorInvalidItem);
    return 0;
  }
  shadow_inventory.set_parent(0);
  Inven_Item* const shadow_material =
      shadow_inventory.GetInvenRef(kTitleChangeInventory, static_cast<int>(material_slot));
  Inven_Item* const shadow_target =
      shadow_inventory.GetInvenRef(kTitleChangeInventory, static_cast<int>(target_slot));
  if (!shadow_material || !shadow_target) {
    SendTitleChangeError(user, kErrorMissingItem);
    return 0;
  }
  // Gameplay setCopy omits opaque GUID bytes. Preserve the real material
  // snapshot before deriving its postimage, without touching the live stack.
  std::memcpy(shadow_material, &material_snapshot, sizeof(material_snapshot));
  if (shadow_inventory.delete_item(kTitleChangeInventory,
                                   static_cast<int>(material_slot),
                                   1,
                                   kTitleChangeMaterialDeleteReason,
                                   false) != 1 ||
      shadow_inventory.update_item(
          kTitleChangeInventory, static_cast<int>(target_slot), replacement) != 1) {
    SendTitleChangeError(user, kErrorMissingItem);
    return 0;
  }
  std::memcpy(shadow_target, &replacement, sizeof(replacement));
  shadow_inventory.set_parent(user);
  PacketGuard inventory_projection;
  PacketGuard response;
  if (!BuildTitleChangeInventoryProjection(
          shadow_inventory, material_slot, target_slot, inventory_projection) ||
      response.put_header(1, ENUM_CMDPACKET_USE_TITLE_CHANGE_ITEM) != 1 ||
      response.put_byte(1) != 1 || response.put_byte(succeeded ? 1 : 0) != 1 ||
      response.put_int(result_item_id) != 1 || response.put_int(material_snapshot.item_id_) != 1 ||
      response.finalize(true) == 0 || !response.is_finallized() ||
      response.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
    LogManager::logFormat(1,
                          "title_change",
                          __PRETTY_FUNCTION__,
                          0,
                          "[TITLE_CHANGE][PROJECTION_REFUSED] source=%d result=%d target_slot=%u",
                          source_item_id,
                          result_item_id,
                          target_slot);
    SendTitleChangeError(user, kErrorInvalidItem);
    return 0;
  }

  CInventory* const writable_inventory = user->getCurCharacInvenW();
  Inven_Item* const published_target =
      writable_inventory->GetInvenRef(kTitleChangeInventory, static_cast<int>(target_slot));
  if (!published_target) {
    SendTitleChangeError(user, kErrorMissingItem);
    return 0;
  }
  if (writable_inventory->delete_item(kTitleChangeInventory,
                                      static_cast<int>(material_slot),
                                      1,
                                      kTitleChangeMaterialDeleteReason,
                                      true) != 1) {
    SendTitleChangeError(user, kErrorMissingItem);
    return 0;
  }
  if (writable_inventory->update_item(
          kTitleChangeInventory, static_cast<int>(target_slot), replacement) != 1) {
    // This cannot occur after the shadow preflight in the single-threaded
    // user transaction, but restore the consumed stack if the invariant is
    // ever broken by a later inventory implementation.
    Inven_Item* const restore =
        writable_inventory->GetInvenRef(kTitleChangeInventory, static_cast<int>(material_slot));
    if (restore)
      std::memcpy(restore, &material_snapshot, sizeof(material_snapshot));
    SendTitleChangeError(user, kErrorInvalidItem);
    return 0;
  }
  // The by-value generic update copies gameplay fields only. Preserve the
  // generated replacement's complete identity, matching the prebuilt row.
  std::memcpy(published_target, &replacement, sizeof(replacement));

  // Current-CN CLIENT_IDA_EVIDENCE: sub_B14CE0 consumes outcome(u8), title ID
  // (u32), then material ID(u32) after the standard CMD success byte.
  // sub_B14CE0 immediately dispatches event425 and refreshes the open title
  // window. Send success only after the slot object's remove/recreate rows
  // have been accepted by transport. A send refusal does not roll back an
  // already committed material consumption or fabricate a successful ACK.
  const int projection_result = user->Send(inventory_projection);
  const int ack_result = projection_result == 1 ? user->Send(response) : 0;
  LogManager::logFormat(1,
                        "title_change",
                        __PRETTY_FUNCTION__,
                        0,
                        "[TITLE_CHANGE][RESULT] charac=%d material=%d source=%d result=%d rate=%d "
                        "outcome=%d material_slot=%u target_slot=%u rebuild=1 projection_rc=%d "
                        "ack_rc=%d",
                        user->getCurCharacNo(),
                        material_snapshot.item_id_,
                        source_item_id,
                        result_item_id,
                        success_rate,
                        succeeded ? 1 : 0,
                        material_slot,
                        target_slot,
                        projection_result,
                        ack_result);
  return 0;
}


int Dispatcher_UseTitleChangeItem::read(PacketBuf& packet, MSG_BASE& message) {
  (void)packet;
  (void)message;
  return 0;
}


int Dispatcher_UseTitleChangeItem::process(CUser* user, MSG_BASE& message, ParamBase& param) {
  (void)user;
  (void)message;
  (void)param;
  return 0;
}
