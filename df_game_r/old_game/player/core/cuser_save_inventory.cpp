#include "common/manager/global_data.h"
#include "old_game/appearance/avatar/dream_avatar_bind_runtime.h"
#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "old_data/db/inventory/db_save_inven.h"
#include "old_data/db/inventory/db_item_growth_state.h"
#include "old_game/player/core/cuser.h"
#include "old_game/dungeon/tower/tower_quickslot_runtime.h"
#include "old_game/player/core/charac_expand_data_mgr.h"
#include "old_game/appearance/avatar/avatar_emblem_mutation_runtime.h"
#include "old_game/activity/reward/increase_chance_lottery_runtime.h"
#include "old_game/dungeon/raid/raid_inventory_reward.h"
#include "old_game/economy/equipment/cn_rental_runtime.h"
#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "old_game/appearance/pet/creature_growth_runtime.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"
#include "old_game/progression/quest/gm_web_job/job_runtime.h"
#include "old_game/progression/quest/gm_web_job/legacy_save_ack.h"
#include "old_game/activity/schedule/cn12_event11/event11_inventory_snapshot.h"
#include "infra/log/format/trace.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"

#include <cstring>
#include <stdint.h>

static_assert(oldsrv::config::kOrdinaryEquipmentTypeFirst +
                      oldsrv::config::kOrdinaryEquipmentTypeCount ==
                  oldsrv::config::kEquippedAvatarAndOrdinaryItemCount,
              "save frame must end with the complete ordinary equipment range");
static_assert(oldsrv::config::kEquippedAvatarAndOrdinaryItemCount <=
                  oldsrv::config::kEquipmentTransferItemCount,
              "save frame equipment prefix must fit the physical table");





// IDA_EA: 0x864FE52
// IDA_NAME: _ZN5CUser13SaveInventoryEv
// DEMANGLED: CUser::SaveInventory(void)
// Active reconstructed-tree ABI: _ZN5CUser13SaveInventoryEv.


int CUser::SaveInventory() {
  if (!gm_web_job::CanSaveSnapshot(this)) {
    return 0;
  }
  // CMD201/202/206 keep an independent pre/post image while the durable
  // mutation owner is running.  A generic snapshot queued during that
  // interval could otherwise overtake or overwrite the outbox post-image.
  if ((carry_gold::HasPendingUser(GetUID()) && !carry_gold::ConsumeSavePermit(this, false)) ||
      creature_growth::HasPendingUser(GetUID()) ||
      dream_avatar_bind::HasPendingUser(GetUID()) ||
      avatar_emblem_mutation::HasPendingUser(this->GetUID()) ||
      expert_job_giveup::HasPendingUser(this) ||
      increase_chance_lottery::HasPendingUser(this->GetUID()) ||
      raid_inventory_reward::HasPendingUser(this->GetUID()) ||
      cn_rental::HasPendingUser(this->GetUID())) {
    return 0;
  }
  CAccountCargo* const account_cargo = GetAccountCargo();
  if (account_cargo && account_cargo->HasCargoTransportPersistence() &&
      !account_cargo->CanCargoTransportPersistSnapshots()) {
    return 0;
  }
  if (static_cast<unsigned char>(this->isLocked4DataLoad()) &&
      !event11_inventory_snapshot::ConsumeSavePermit(this)) {
    const int charac_no = this->getCurCharacNo();
    const char* const account_id = NumberToString(static_cast<unsigned int>(this->get_acc_id()), 0);
    cMyTrace trace("bool CUser::SaveInventory()", 6170, 5);
    trace(
        "Can not save character until loading done(m_id: %s, charac_no: %d", account_id, charac_no);
    return 0;
  }
  if (!IsCharacInfoLoaded(static_cast<CACHE_SECTION>(1))) {
    cMyTrace trace("bool CUser::SaveInventory()", 6171, 5);
    trace("Can not save character before inventory section completion");
    return 0;
  }

  if (G_GameWorld()->GetChannelType() == 7) {
    return 0;
  }

  BigStreamPool* const pool = GlobalData::big_stream_pool();
  MsgQueueMgr* const queues = GlobalData::msgq_mgr();
  if (!pool || !queues)
    return 0;
  Stream* const save_stream = pool->Acquire("user.cpp", 6184);
  if (!save_stream)
    return 0;
  CStreamGuard guard(save_stream, true);
  *guard << 35;
  *guard << this->GetUID();

  SIG_SAVE_INVENTORY* const payload_record = guard.GetInBuffer<SIG_SAVE_INVENTORY>();
  if (!payload_record)
    return 0;
  std::memset(payload_record, 0, sizeof(*payload_record));
  _GetSaveInvenBase(payload_record);
  payload_record->save_mode = 0;

  const CInventory* const inventory = static_cast<const CInventory*>(this->getCurCharacInvenR());
  if (!inventory)
    return 0;
  // Work on all 27 physical equipment slots first.  The KC/FP filters scan
  // that complete table; passing the 23-record save prefix to them makes
  // slots 23..26 alias stackable_items[0..3].
  Inven_Item equipment_snapshot[oldsrv::config::kEquipmentTransferItemCount];
  std::memcpy(equipment_snapshot, inventory->equipment_items_, sizeof(equipment_snapshot));
  std::memcpy(payload_record->stackable_items,
              inventory->GetInvenStart(1),
              sizeof(payload_record->stackable_items));
  CInventory::RemoveKCItem(equipment_snapshot, payload_record->stackable_items);
  if (this->get_state() == 10) {
    CInventory::RemoveFPItem(equipment_snapshot, payload_record->stackable_items);
  }
  // Filtering applies to the live tower view. Restore the protected normal
  // six only on this detached save image, after broad legacy range filters.
  if (!tower_quickslot::ProjectSavedQuickSlots(this,
                                               inventory,
                                               GetServerGroup(),
                                               static_cast<uint32_t>(getCurCharacNo()),
                                               payload_record->stackable_items,
                                               sizeof(payload_record->stackable_items) /
                                                   sizeof(Inven_Item))) {
    return 0;
  }

  // SIG_SAVE_INVENTORY stores the complete avatar+ordinary equipment
  // prefix (slots 0..22).  GetInvenStart(0) deliberately returns the
  // ordinary-equipment subrange at slot 11; copying the 23-record payload
  // from there reads seven records past CInventory::equipment_items_ and
  // persists adjacent pointers as equipment data.
  std::memcpy(
      payload_record->equipment_items, equipment_snapshot, sizeof(payload_record->equipment_items));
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

  const CCargo* const cargo = getCurCharacCargoR();
  if (!cargo)
    return 0;
  payload_record->cargo_capacity = static_cast<uint32_t>(cargo->GetCapacity());
  std::memcpy(
      payload_record->cargo_items, cargo->get_cargo_start(), sizeof(payload_record->cargo_items));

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
  // Callers that sequence a durable follow-up behind this snapshot need the
  // real DB_Q acceptance result.  Returning success unconditionally lets a
  // later request overtake a snapshot that was never queued.
  Stream* const queued_stream = guard.Get();
  if (!gm_legacy_save_ack::Prepare(this,
                                   queued_stream,
                                   35,
                                   gm_legacy_save_ack::kInventory | gm_legacy_save_ack::kCargo,
                                   payload_record,
                                   sizeof(*payload_record))) {
    return 0;
  }
  const int queued = queues->put(MsgQueueMgr::DB_Q, guard);
  if (queued != 1)
    gm_legacy_save_ack::QueueFailed(queued_stream);
  return queued == 1 ? 1 : 0;
}


