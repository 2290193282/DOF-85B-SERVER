#include "old_game/player/core/cuser.h"
#include "old_game/appearance/avatar/dream_avatar_bind_runtime.h"
#include "old_game/dungeon/tower/tower_quickslot_runtime.h"
#include "common/config.h"
#include "old_game/player/core/charac_expand_data_mgr.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"
#include "old_game/progression/quest/gm_web_job/job_runtime.h"
#include "old_game/progression/quest/gm_web_job/legacy_save_ack.h"
#include "old_game/appearance/avatar/avatar_emblem_mutation_runtime.h"
#include "old_game/activity/reward/increase_chance_lottery_runtime.h"
#include "old_game/dungeon/raid/raid_inventory_reward.h"
#include "old_game/economy/equipment/cn_rental_runtime.h"
#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "old_game/appearance/pet/creature_growth_runtime.h"

#include "old_data/db/inventory/db_save_inven.h"
#include "old_data/db/inventory/db_item_growth_state.h"
#include "old_game/economy/inventory/inventory.h"
#include "common/manager/global_data.h"
#include "common/manager/global_tools.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/world/region/game_world.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"

#include <cstring>
#include <stdint.h>

static_assert(oldsrv::config::kOrdinaryEquipmentTypeFirst +
                      oldsrv::config::kOrdinaryEquipmentTypeCount ==
                  oldsrv::config::kEquippedAvatarAndOrdinaryItemCount,
              "save-only frame must end with the ordinary equipment range");
static_assert(oldsrv::config::kEquippedAvatarAndOrdinaryItemCount <=
                  oldsrv::config::kEquipmentTransferItemCount,
              "save-only equipment prefix must fit the physical table");





// IDA_EA: 0x86501C8
// IDA_NAME: _ZN5CUser17SaveInventoryOnlyEv
// DEMANGLED: CUser::SaveInventoryOnly(void)


int CUser::SaveInventoryOnly() {
  if (!gm_web_job::CanSaveSnapshot(this)) {
    return 0;
  }
  if ((carry_gold::HasPendingUser(GetUID()) && !carry_gold::ConsumeSavePermit(this, true)) ||
      creature_growth::HasPendingUser(GetUID()) ||
      dream_avatar_bind::HasPendingUser(GetUID()) ||
      avatar_emblem_mutation::HasPendingUser(this->GetUID()) ||
      expert_job_giveup::HasPendingUser(this) ||
      increase_chance_lottery::HasPendingUser(this->GetUID()) ||
      raid_inventory_reward::HasPendingUser(this->GetUID()) ||
      cn_rental::HasPendingUser(this->GetUID())) {
    return 0;
  }
  if (this->isLocked4DataLoad() != 0) {
    const int charac_no = this->getCurCharacNo();
    const char* const account_id = NumberToString(static_cast<unsigned int>(this->get_acc_id()), 0);
    cMyTrace trace("bool CUser::SaveInventoryOnly()", 6266, 5);
    trace(
        "Can not save character until loading done(m_id: %s, charac_no: %d", account_id, charac_no);
    return 0;
  }
  if (!IsCharacInfoLoaded(static_cast<CACHE_SECTION>(1))) {
    cMyTrace trace("bool CUser::SaveInventoryOnly()", 6267, 5);
    trace("Can not save character before inventory section completion");
    return 0;
  }
  if (G_GameWorld()->GetChannelType() == 7) {
    return 0;
  }

  CStreamGuard guard(GlobalData::big_stream_pool()->Acquire("user.cpp", 6280), true);
  *guard << 35;
  *guard << this->GetUID();
  SIG_SAVE_INVENTORY* const payload_record = guard.GetInBuffer<SIG_SAVE_INVENTORY>();
  std::memset(payload_record, 0, sizeof(*payload_record));
  _GetSaveInvenBase(payload_record);
  payload_record->save_mode = 2;

  const CInventory* const inventory =
      reinterpret_cast<const CInventory*>(this->getCurCharacInvenR());
  // The save frame owns slots 0..22, while GetInvenStart(0) starts at the
  // ordinary-equipment subrange (slot 11).  Copy from the physical table
  // origin so the DB compressor's [11, 23) slice is the real ordinary set
  // and never reads beyond CInventory::equipment_items_.
  std::memcpy(payload_record->equipment_items,
              inventory->equipment_items_,
              sizeof(payload_record->equipment_items));
  std::memcpy(payload_record->stackable_items,
              inventory->GetInvenStart(1),
              sizeof(payload_record->stackable_items));
  if (tower_quickslot::Epoch(this) != 0) {
    Inven_Item tower_equipment[oldsrv::config::kEquipmentTransferItemCount];
    std::memcpy(tower_equipment, inventory->equipment_items_, sizeof(tower_equipment));
    CInventory::RemoveFPItem(tower_equipment, payload_record->stackable_items);
    std::memcpy(
        payload_record->equipment_items, tower_equipment, sizeof(payload_record->equipment_items));
  }
  if (!tower_quickslot::ProjectSavedQuickSlots(this,
                                               inventory,
                                               GetServerGroup(),
                                               static_cast<uint32_t>(getCurCharacNo()),
                                               payload_record->stackable_items,
                                               sizeof(payload_record->stackable_items) /
                                                   sizeof(Inven_Item))) {
    return 0;
  }

  const CCargo* const cargo = getCurCharacCargoR();
  payload_record->cargo_capacity = static_cast<uint32_t>(cargo->GetCapacity());
  std::memcpy(
      payload_record->cargo_items, cargo->get_cargo_start(), sizeof(payload_record->cargo_items));

  std::memcpy(payload_record->creature_region.creature_items,
              inventory->GetInvenStart(3),
              sizeof(payload_record->creature_region.creature_items));
  for (int index = 0; index < oldsrv::config::kCreatureArtifactEquipmentTypeCount; ++index) {
    const Inven_Item* const item =
        inventory->GetEquipmentSlotR(oldsrv::config::kCreatureArtifactEquipmentTypeFirst + index);
    if (!item) {
      return 0;
    }
    payload_record->creature_region.creature_and_equipment_tail.equipment_tail[index] = *item;
  }
  charac_expand_data_.update(this, static_cast<ENUM_CHARAC_EXPAND_TYPE>(9));
  this->removeRentalItemInfoFromInvenBuf(payload_record, 1);
  this->removeRentalItemInfoFromInvenBuf(payload_record, 2);
  item_growth_db::LegacySaveProofTrailer* const proof =
      reinterpret_cast<item_growth_db::LegacySaveProofTrailer*>(
          guard.GetInBufferUntyped(sizeof(item_growth_db::LegacySaveProofTrailer)));
  if (!proof)
    return 0;
  item_growth_db::InitLegacySaveProofTrailer(proof,
                                             this->GetServerGroup(),
                                             payload_record->account_id,
                                             payload_record->character_no,
                                             item_growth_db::kSagaProofInventory);
  Stream* const queued_stream = guard.Get();
  if (!gm_legacy_save_ack::Prepare(this,
                                   queued_stream,
                                   35,
                                   gm_legacy_save_ack::kInventory | gm_legacy_save_ack::kCargo,
                                   payload_record,
                                   sizeof(*payload_record))) {
    return 0;
  }
  const int queued = GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q, guard);
  if (queued != 1)
    gm_legacy_save_ack::QueueFailed(queued_stream);
  return queued == 1 ? 1 : 0;
}


