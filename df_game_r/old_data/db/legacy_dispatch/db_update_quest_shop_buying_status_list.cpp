#include "old_data/db/npc/db_update_quest_shop_buying_status_list.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"
#include "old_game/progression/quest/gm_web_job/legacy_save_ack.h"
#include "old_data/db/core/db_mgr.h"

#include "old_data/db/core/mysql.h"
#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "infra/network/packet/stream.h"

#include <stdint.h>
#include <cstring>

namespace {

enum {
    kSigQuestShopDataSize = 0x155,
};

#define DB_QUEST_SHOP_U32(payload, offset) \
    (*reinterpret_cast<uint32_t*>((payload) + (offset)))
#define DB_QUEST_SHOP_U16(payload, offset) \
    (*reinterpret_cast<uint16_t*>((payload) + (offset)))

bool VerifyQuestShopPostImage(MySQL* database, const unsigned char* expected, bool& exists) {
  exists = true;
  uint32_t character = 0; std::memcpy(&character, expected, 4);
  if (!database || !database->set_query("SELECT qp,init_count,max_hp,max_mp,psy_attack,psy_defense,"
      "mag_attack,mag_defence,move_speed,attack_speed,hp_regen,mp_regen,all_element_resist,"
      "fire_element_resist,water_element_resist,light_element_resist,dark_element_resist,"
      "all_element_attack,fire_element_attack,water_element_attack,light_element_attack,dark_element_attack,"
      "psy_critical,mag_critical,good_hit,evasion,hit_recovery,separate_psy_mag_attack,quest_piece "
      "FROM charac_quest_shop WHERE charac_no=%u LIMIT 2", character) || !database->exec_redacted() ||
      !database->is_valid_col(28) || database->is_valid_col(29)) return false;
  const int rows = database->get_n_rows();
  if (rows == 0) { exists = false; return false; }
  if (rows != 1 || !database->fetch()) return false;
  const unsigned offsets[] = {4,8,38,108,12,18,14,16,34,32,40,70,60,52,54,58,56,
      104,96,98,102,100,42,44,78,66,72,118,166};
  for (unsigned index = 0; index < 29; ++index) {
    unsigned value = 0; uint32_t wanted = 0;
    if (index < 2 || index == 28) std::memcpy(&wanted, expected + offsets[index], 4);
    else { uint16_t short_value = 0; std::memcpy(&short_value, expected + offsets[index], 2); wanted = short_value; }
    if (!database->get_uint(index, value) || value != wanted) return false;
  }
  return true;
}

}  // namespace

// IDA_EA: 0x844F7BE
// IDA_NAME: _ZN34DB_UpdateQuestShopBuyingStatusListC2Ev
// DEMANGLED: DB_UpdateQuestShopBuyingStatusList::DB_UpdateQuestShopBuyingStatusList(void)
DB_UpdateQuestShopBuyingStatusList::DB_UpdateQuestShopBuyingStatusList() {}

// IDA_EA: 0x845FB86
// IDA_NAME: _ZN34DB_UpdateQuestShopBuyingStatusListD2Ev
// DEMANGLED: DB_UpdateQuestShopBuyingStatusList::~DB_UpdateQuestShopBuyingStatusList()
// IDA_EA: 0x845FBB6
// IDA_NAME: _ZN34DB_UpdateQuestShopBuyingStatusListD0Ev
// DEMANGLED: DB_UpdateQuestShopBuyingStatusList::~DB_UpdateQuestShopBuyingStatusList() deleting destructor
// NOTE: The D0 wrapper calls this D2 body and then operator delete.
DB_UpdateQuestShopBuyingStatusList::~DB_UpdateQuestShopBuyingStatusList() {}

// IDA_EA: 0x840568A
// IDA_NAME: _ZN34DB_UpdateQuestShopBuyingStatusList8dispatchEiiP6Stream
// DEMANGLED: DB_UpdateQuestShopBuyingStatusList::dispatch(int,int,Stream *)
bool DB_UpdateQuestShopBuyingStatusList::dispatch(int signal, int user_idx, Stream* stream) {
  (void)signal;
  (void)user_idx;

  MySQL* db_handle = GlobalData::s_db_mgr->GetDBHandle(static_cast<ENUM_DB_HANDLE_IDX>(2),
                                                       static_cast<ENUM_SERVER_GROUP>(0));
  unsigned char payload[kSigQuestShopDataSize];
  if (stream->get_binary(payload, sizeof(payload)) != 1) {
    return false;
  }
  gm_legacy_save_ack::DatabaseReceipt ack(stream, signal, user_idx, payload, sizeof(payload));
  if (!ack.Allowed())
    return false;
  gm_web_job_legacy::WriteGuard write_guard;
  if (!write_guard.AcquireRouted(user_idx, 0, DB_QUEST_SHOP_U32(payload, 0)))
    return false;

  db_handle->set_query(
      "upDate charac_quest_shop set qp=%u, init_count=%u, max_hp=%d, max_mp=%d, psy_attack=%d, psy_defense=%d, mag_attack=%d, mag_defence=%d, move_speed=%d, attack_speed=%d, hp_regen=%d, mp_regen=%d, all_element_resist=%d, fire_element_resist=%d, water_element_resist=%d, light_element_resist=%d, dark_element_resist=%d, all_element_attack=%d,fire_element_attack=%d, water_element_attack=%d, light_element_attack=%d, dark_element_attack=%d, psy_critical=%d, mag_critical=%d, good_hit=%d, evasion=%d, hit_recovery=%d, separate_psy_mag_attack=%d, quest_piece=%d where charac_no=%u",
      DB_QUEST_SHOP_U32(payload, 4),
      DB_QUEST_SHOP_U32(payload, 8),
      DB_QUEST_SHOP_U16(payload, 38),
      DB_QUEST_SHOP_U16(payload, 108),
      DB_QUEST_SHOP_U16(payload, 12),
      DB_QUEST_SHOP_U16(payload, 18),
      DB_QUEST_SHOP_U16(payload, 14),
      DB_QUEST_SHOP_U16(payload, 16),
      DB_QUEST_SHOP_U16(payload, 34),
      DB_QUEST_SHOP_U16(payload, 32),
      DB_QUEST_SHOP_U16(payload, 40),
      DB_QUEST_SHOP_U16(payload, 70),
      DB_QUEST_SHOP_U16(payload, 60),
      DB_QUEST_SHOP_U16(payload, 52),
      DB_QUEST_SHOP_U16(payload, 54),
      DB_QUEST_SHOP_U16(payload, 58),
      DB_QUEST_SHOP_U16(payload, 56),
      DB_QUEST_SHOP_U16(payload, 104),
      DB_QUEST_SHOP_U16(payload, 96),
      DB_QUEST_SHOP_U16(payload, 98),
      DB_QUEST_SHOP_U16(payload, 102),
      DB_QUEST_SHOP_U16(payload, 100),
      DB_QUEST_SHOP_U16(payload, 42),
      DB_QUEST_SHOP_U16(payload, 44),
      DB_QUEST_SHOP_U16(payload, 78),
      DB_QUEST_SHOP_U16(payload, 66),
      DB_QUEST_SHOP_U16(payload, 72),
      DB_QUEST_SHOP_U16(payload, 118),
      DB_QUEST_SHOP_U32(payload, 166),
      DB_QUEST_SHOP_U32(payload, 0));
  ack.BeforeWrite();
  if (db_handle->exec(true) != true) {
    return false;
  }

  bool result = true;
  const bool unchanged = !db_handle->getAffectedRowCount();
  bool exists = false;
  const bool confirmed =
      gm_legacy_save_ack::Enabled() && VerifyQuestShopPostImage(db_handle, payload, exists);
  if (gm_legacy_save_ack::Enabled() && !confirmed && exists)
    return false;
  if (unchanged && !confirmed) {
    db_handle->set_query(
        "inSert into charac_quest_shop(charac_no, qp, init_count, max_hp, max_mp, psy_attack, psy_defense, mag_attack, mag_defence, move_speed, attack_speed, hp_regen, mp_regen, all_element_resist, fire_element_resist, water_element_resist, light_element_resist, dark_element_resist, all_element_attack,fire_element_attack, water_element_attack, light_element_attack, dark_element_attack, psy_critical, mag_critical, good_hit , evasion , hit_recovery , separate_psy_mag_attack , quest_piece) values(%u, %u, %u, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d)",
        DB_QUEST_SHOP_U32(payload, 0),
        DB_QUEST_SHOP_U32(payload, 4),
        DB_QUEST_SHOP_U32(payload, 8),
        DB_QUEST_SHOP_U16(payload, 38),
        DB_QUEST_SHOP_U16(payload, 108),
        DB_QUEST_SHOP_U16(payload, 12),
        DB_QUEST_SHOP_U16(payload, 18),
        DB_QUEST_SHOP_U16(payload, 14),
        DB_QUEST_SHOP_U16(payload, 16),
        DB_QUEST_SHOP_U16(payload, 34),
        DB_QUEST_SHOP_U16(payload, 32),
        DB_QUEST_SHOP_U16(payload, 40),
        DB_QUEST_SHOP_U16(payload, 70),
        DB_QUEST_SHOP_U16(payload, 60),
        DB_QUEST_SHOP_U16(payload, 52),
        DB_QUEST_SHOP_U16(payload, 54),
        DB_QUEST_SHOP_U16(payload, 58),
        DB_QUEST_SHOP_U16(payload, 56),
        DB_QUEST_SHOP_U16(payload, 104),
        DB_QUEST_SHOP_U16(payload, 96),
        DB_QUEST_SHOP_U16(payload, 98),
        DB_QUEST_SHOP_U16(payload, 102),
        DB_QUEST_SHOP_U16(payload, 100),
        DB_QUEST_SHOP_U16(payload, 42),
        DB_QUEST_SHOP_U16(payload, 44),
        DB_QUEST_SHOP_U16(payload, 78),
        DB_QUEST_SHOP_U16(payload, 66),
        DB_QUEST_SHOP_U16(payload, 72),
        DB_QUEST_SHOP_U16(payload, 118),
        DB_QUEST_SHOP_U32(payload, 166));
    if (db_handle->exec(true) != true) {
      return false;
    }
  }
  if (gm_legacy_save_ack::Enabled() && !confirmed &&
      !VerifyQuestShopPostImage(db_handle, payload, exists))
    return false;
  const bool saved = write_guard.Finish(result);
  return ack.Finish(saved && write_guard.StorageCommitted());
}


#undef DB_QUEST_SHOP_U32
#undef DB_QUEST_SHOP_U16
