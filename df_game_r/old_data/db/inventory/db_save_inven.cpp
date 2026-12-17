#include "old_data/db/inventory/db_save_inven.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"
#include "old_game/progression/quest/gm_web_job/legacy_save_ack.h"
#include "old_data/db/inventory/db_item_growth_state.h"
#include "old_data/db/inventory/db_carry_gold_expansion.h"
#include "old_data/db/creature/db_creature_growth.h"
#include "core/config/env/environment.h"
#include "common/manager/global_lifecycle.h"

#include "common/config.h"
#include "old_data/db/core/mysql.h"
#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "common/manager/global_tools.h"
#include "infra/network/packet/stream.h"
#include "infra/log/format/log_manager.h"

#include <stdint.h>
#include <string.h>
#include <algorithm>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

extern int compress_zip(char* dest, unsigned int& dest_len,
                        const char* source, unsigned int source_len);

namespace {
template <typename T> std::string InventoryNumber(T value) {
    std::ostringstream stream; stream << value; return stream.str();
}
bool InventorySql(MySQL* db, const std::string& sql) {
    return db && sql.size() < 24000u &&
        db->set_query("%s", sql.c_str()) && db->exec_redacted();
}
std::string InventoryHex(const char* bytes, unsigned count) {
    static const char digits[] = "0123456789abcdef";
    std::string out(count * 2u, '0');
    for (unsigned i=0; i<count; ++i) {
        const unsigned char value=static_cast<unsigned char>(bytes[i]);
        out[i*2u]=digits[value>>4];out[i*2u+1u]=digits[value&15u];
    }
    return out;
}
bool InventoryBlobMatches(MySQL* db, int column, const char* bytes, unsigned size) {
    if (!db || db->get_binary_length(column) != static_cast<int>(size)) return false;
    std::vector<char> copy(size);
    return !size || (db->get_binary(column,copy.data(),size) &&
        std::memcmp(copy.data(),bytes,size)==0);
}
bool InventoryUIntMatches(MySQL* db, int column, unsigned expected) {
    unsigned value=0;return db->get_uint(column,value) && value==expected;
}
// Native DB_Q owns this connection sequentially. Do not send arbitrary binary
// bytes through a GBK SQL literal: escape pairs can become multibyte trails.
// UNHEX and ASCII chunks avoid both charset conversion and backslash modes.
// Pin the session so an automatic reconnect cannot apply stale/NULL variables.
class InventoryBinarySession {
public:
    explicit InventoryBinarySession(MySQL* db):db_(db),id_(0) {}
    bool Pin() {
        return InventorySql(db_,"SELECT CONNECTION_ID()") && db_->get_n_rows()==1 &&
            db_->fetch() && db_->get_uint(0,id_) && id_;
    }
    std::string Guard() const {return "CONNECTION_ID()="+InventoryNumber(id_);}
    bool Same() {
        unsigned id=0;return id_ && InventorySql(db_,"SELECT CONNECTION_ID()") &&
            db_->fetch() && db_->get_uint(0,id) && id==id_;
    }
    bool Stage(const char* name, const char* bytes, unsigned size) {
        if (!id_ || !bytes || size>24575u) return false;
        const std::string variable="@cn12_inventory_"+std::string(name);
        if (!InventorySql(db_,"SET "+variable+"=IF("+Guard()+",UNHEX(''),NULL)")) return false;
        for (unsigned offset=0;offset<size;offset+=8000u) {
            const unsigned count=std::min(8000u,size-offset);
            if (!InventorySql(db_,"SET "+variable+"=IF("+Guard()+",CONCAT("+variable+
                ",UNHEX('"+InventoryHex(bytes+offset,count)+"')),NULL)")) return false;
        }
        return InventorySql(db_,"SELECT "+variable+" FROM DUAL WHERE "+Guard()) &&
            db_->get_n_rows()==1 && db_->fetch() && InventoryBlobMatches(db_,0,bytes,size);
    }
private:
    MySQL* db_;unsigned id_;
};
bool InventorySaveError(unsigned character, const char* stage) {
    LogManager::logFormat(1,__FILE__,"InventoryBinarySave",0,
        "[INVENTORY_SAVE] char=%u stage=%s verified=0",character,stage);
    return false;
}
}


// IDA_EA: 0x8416A42
// IDA_NAME: _ZN12DB_SaveInvenC2Ev
// DEMANGLED: DB_SaveInven::DB_SaveInven(void)
DB_SaveInven::DB_SaveInven() {}

// IDA_EA: 0x8416A5E
// IDA_NAME: _ZN12DB_SaveInvenD2Ev
// DEMANGLED: DB_SaveInven::~DB_SaveInven()
// IDA_EA: 0x8416A8E
// IDA_NAME: _ZN12DB_SaveInvenD0Ev
// DEMANGLED: DB_SaveInven::~DB_SaveInven() deleting destructor
// NOTE: The D0 wrapper calls this D2 body and then operator delete.
DB_SaveInven::~DB_SaveInven() {}

// IDA_EA: 0x8416AAC
// IDA_NAME: _ZN12DB_SaveInven8dispatchEiiP6Stream
// DEMANGLED: DB_SaveInven::dispatch(int,int,Stream *)


bool DB_SaveInven::dispatch(int signal, int user_idx, Stream* stream) {
  (void)signal;
  (void)user_idx;

  unsigned char payload_bytes[sizeof(SIG_SAVE_INVENTORY)];
  if (stream->get_binary(payload_bytes, sizeof(payload_bytes)) != 1) {
    return false;
  }

  SIG_SAVE_INVENTORY* const request = reinterpret_cast<SIG_SAVE_INVENTORY*>(payload_bytes);
  gm_legacy_save_ack::DatabaseReceipt ack(stream, signal, user_idx, request, sizeof(*request));
  if (!ack.Allowed())
    return false;
  item_growth_db::LegacySaveProofTrailer proof;
  memset(&proof, 0, sizeof(proof));
  bool has_proof = false;
  if (stream->length() != 0) {
    if (stream->length() != static_cast<int>(sizeof(proof)) ||
        stream->get_binary(&proof, sizeof(proof)) != 1 || stream->length() != 0 ||
        proof.magic != item_growth_db::kLegacyProofMagic ||
        proof.version != item_growth_db::kMessageVersion ||
        proof.proof_kind != item_growth_db::kSagaProofInventory || proof.reserved != 0u ||
        proof.server_group < 0 || proof.server_group >= 0x12 ||
        proof.account_id != request->account_id || proof.charac_no != request->character_no) {
      return false;
    }
    has_proof = true;
  }
  DBMgr* const manager = GlobalData::s_db_mgr;
  if (!manager || (!manager->isActiveGlobalDB() && !G_CEnvironment())) {
    return false;
  }
  const int group = has_proof                     ? proof.server_group
                    : manager->isActiveGlobalDB() ? manager->GetServerType(user_idx)
                                                  : G_CEnvironment()->get_server_group();
  // A global zero denotes a missing queued-session binding, not a fallback
  // to a different shard. Never allow an old snapshot over a durable intent.
  if (group < 0 || group >= 18 || (manager->isActiveGlobalDB() && group == 0) ||
      !carry_gold_db::CanSaveMoneySnapshot(group, request->character_no) ||
      !creature_growth_db::CanSaveInventorySnapshot(group, request->character_no)) {
    return false;
  }
  gm_web_job_legacy::WriteGuard write_guard;
  if (!write_guard.AcquireRouted(user_idx, request->account_id, request->character_no) ||
      (gm_web_job_legacy::Enabled() && write_guard.BoundRoute().group != group)) {
    return false;
  }
  ack.BeforeWrite();
  if (SaveInven(request) != true) {
    return false;
  }
  const unsigned char mode = request->save_mode;
  if ((!mode || mode == 2) && _saveCharacInvenExpand(request) != true) {
    return false;
  }
  if (!write_guard.Finish(true) || !write_guard.StorageCommitted())
    return false;
  if (!ack.Finish(true))
    return false;
  return !has_proof ||
         item_growth_db::QueuePersistedProof(
             user_idx, proof.server_group, proof.account_id, proof.charac_no, proof.proof_kind);
}


// IDA_EA: 0x8416B38
// IDA_NAME: _ZNK12DB_SaveInven22_saveCharacInvenExpandEP18SIG_SAVE_INVENTORY
// DEMANGLED: DB_SaveInven::_saveCharacInvenExpand(SIG_SAVE_INVENTORY *)const
bool DB_SaveInven::_saveCharacInvenExpand(SIG_SAVE_INVENTORY* payload_data) const {
    if (!payload_data || !payload_data->character_no) return false;
    char cargo_zip[11138];
    memset(cargo_zip, 0, sizeof(cargo_zip));
    unsigned int cargo_zip_len = sizeof(cargo_zip);
    if (compress_zip(cargo_zip,
                     cargo_zip_len,
                     reinterpret_cast<const char*>(payload_data->cargo_items),
                     sizeof(payload_data->cargo_items)) != 1) {
        return false;
    }

    char jewel_zip[4623];
    memset(jewel_zip, 0, sizeof(jewel_zip));
    unsigned int jewel_zip_len = sizeof(jewel_zip);
    if (compress_zip(jewel_zip,
                     jewel_zip_len,
                     reinterpret_cast<const char*>(
                         payload_data->stackable_items +
                         oldsrv::config::kMainInventoryPrimaryItemCount),
                     sizeof(Inven_Item) *
                         oldsrv::config::kMainInventoryExpandedItemCount) != 1) {
        return false;
    }

    MySQL* db_handle = GlobalData::s_db_mgr->GetDBHandle(
        DB_HANDLE_3, SERVER_GROUP_DEFAULT);
    InventoryBinarySession session(db_handle);
    if (!session.Pin() || !session.Stage("cargo",cargo_zip,cargo_zip_len) ||
        !session.Stage("jewel",jewel_zip,jewel_zip_len))
        return InventorySaveError(payload_data->character_no,"expand-stage");
    const std::string key="charac_no="+InventoryNumber(payload_data->character_no)+" AND "+session.Guard();
    if (!InventorySql(db_handle,"UPDATE charac_inven_expand SET cargo_capacity="+
        InventoryNumber(payload_data->cargo_capacity)+",cargo=@cn12_inventory_cargo,jewel=@cn12_inventory_jewel WHERE "+key) ||
        !InventorySql(db_handle,"SELECT cargo_capacity,cargo,jewel FROM charac_inven_expand WHERE "+key) ||
        db_handle->get_n_rows()!=1 || !db_handle->fetch() ||
        !InventoryUIntMatches(db_handle,0,payload_data->cargo_capacity) ||
        !InventoryBlobMatches(db_handle,1,cargo_zip,cargo_zip_len) ||
        !InventoryBlobMatches(db_handle,2,jewel_zip,jewel_zip_len) || !session.Same())
        return InventorySaveError(payload_data->character_no,"expand-readback");
    return true;
}

// IDA_EA: 0x8416CFA
// IDA_NAME: _ZN12DB_SaveInven9SaveInvenEP18SIG_SAVE_INVENTORY
// DEMANGLED: DB_SaveInven::SaveInven(SIG_SAVE_INVENTORY *)
bool DB_SaveInven::SaveInven(SIG_SAVE_INVENTORY* payload_data) {
    if (!payload_data || !payload_data->character_no || !payload_data->account_id ||
        payload_data->save_mode>2u) return false;
    char equip_zip[890];
    char inven_zip[18238];
    char creature_zip[7478];
    memset(equip_zip, 0, sizeof(equip_zip));
    memset(inven_zip, 0, sizeof(inven_zip));
    memset(creature_zip, 0, sizeof(creature_zip));

    unsigned int equip_zip_len = sizeof(equip_zip);
    unsigned int inven_zip_len = sizeof(inven_zip);
    unsigned int creature_zip_len = sizeof(creature_zip);
    const unsigned char mode = payload_data->save_mode;
    if (!mode || mode == 2) {
        if (compress_zip(equip_zip,
                         equip_zip_len,
                         reinterpret_cast<const char*>(
                             payload_data->equipment_items +
                             oldsrv::config::kOrdinaryEquipmentTypeFirst),
                         sizeof(Inven_Item) *
                             oldsrv::config::kOrdinaryEquipmentTypeCount) !=
            1) {
            return false;
        }
        if (compress_zip(inven_zip,
                         inven_zip_len,
                         reinterpret_cast<const char*>(
                             payload_data->stackable_items),
                         sizeof(Inven_Item) *
                             oldsrv::config::kMainInventoryPrimaryItemCount) !=
            1) {
            return false;
        }
        if (compress_zip(creature_zip,
                         creature_zip_len,
                         reinterpret_cast<const char*>(
                             payload_data->creature_region.creature_items +
                             140),
                         sizeof(Inven_Item) * 102u) != 1) {
            return false;
        }
    }

    MySQL* db_handle = GlobalData::s_db_mgr->GetDBHandle(
        DB_HANDLE_3, SERVER_GROUP_DEFAULT);
    InventoryBinarySession session(db_handle);
    if (!session.Pin()) return InventorySaveError(payload_data->character_no,"pin");
    if (mode!=1 && (!session.Stage("equipment",equip_zip,equip_zip_len) ||
        !session.Stage("items",inven_zip,inven_zip_len) ||
        !session.Stage("creature",creature_zip,creature_zip_len)))
        return InventorySaveError(payload_data->character_no,"primary-stage");
    std::string assignments="money="+InventoryNumber(payload_data->money);
    if (mode!=2) assignments+=",coin="+InventoryNumber(payload_data->coin)+
        ",pay_coin="+InventoryNumber(payload_data->pay_coin)+",event_coin="+InventoryNumber(payload_data->event_coin);
    if (mode!=1) assignments+=",equipslot=@cn12_inventory_equipment,inventory=@cn12_inventory_items,creature=@cn12_inventory_creature";
    const std::string key="charac_no="+InventoryNumber(payload_data->character_no)+" AND "+session.Guard();
    if (!InventorySql(db_handle,"UPDATE inventory SET "+assignments+" WHERE "+key) ||
        !InventorySql(db_handle,"SELECT money,coin,pay_coin,event_coin,equipslot,inventory,creature FROM inventory WHERE "+key) ||
        db_handle->get_n_rows()!=1 || !db_handle->fetch() || !InventoryUIntMatches(db_handle,0,payload_data->money) ||
        (mode!=2 && (!InventoryUIntMatches(db_handle,1,payload_data->coin) ||
          !InventoryUIntMatches(db_handle,2,payload_data->pay_coin) || !InventoryUIntMatches(db_handle,3,payload_data->event_coin))) ||
        (mode!=1 && (!InventoryBlobMatches(db_handle,4,equip_zip,equip_zip_len) ||
          !InventoryBlobMatches(db_handle,5,inven_zip,inven_zip_len) || !InventoryBlobMatches(db_handle,6,creature_zip,creature_zip_len))) ||
        !session.Same()) return InventorySaveError(payload_data->character_no,"primary-readback");
    // Preserve the original voucher owner; report failure instead of silently
    // issuing an old/truncated query. No binary value appears in this SQL.
    return InventorySql(db_handle,"INSERT INTO member_avatar_coin(m_id,avatar_coin) SELECT "+
        InventoryNumber(payload_data->account_id)+","+InventoryNumber(payload_data->avatar_coin)+
        " FROM DUAL WHERE "+session.Guard()+" ON DUPLICATE KEY UPDATE avatar_coin=VALUES(avatar_coin)") && session.Same();
}

// IDA_EA: 0x8417204
// IDA_NAME: _ZN12DB_SaveInven10SendResultEiiP18SIG_SAVE_INVENTORY
// DEMANGLED: DB_SaveInven::SendResult(int,int,SIG_SAVE_INVENTORY *)
bool DB_SaveInven::SendResult(int signal,
                              int user_idx,
                              SIG_SAVE_INVENTORY* payload) {
    (void)signal;
    (void)user_idx;
    (void)payload;
    return true;
}
