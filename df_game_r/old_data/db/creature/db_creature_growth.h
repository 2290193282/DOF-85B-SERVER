#ifndef CN12_DB_CREATURE_GROWTH_H
#define CN12_DB_CREATURE_GROWTH_H

#include <stdint.h>
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"

class MySQL;

namespace creature_growth_db {

enum {
  kSignal = 814,
  kFenceKind = 18,
  kMagic = 0x43524712,
  kVersion = 1,
  kNativeItemBytes = 61
};

enum Operation {
  kLoad = 1,
  kApply = 2,
  kFinalize = 3
};

enum Code {
  kSuccess = 0,
  kInvalid = 1,
  kConflict = 2,
  kDatabaseFailure = 3,
  kRecoveryPending = 4,
  kNotInstalled = 5
};

#pragma pack(push, 1)

struct Request {
  uint32_t magic, version, operation;
  uint64_t token;
  int32_t user_idx, server_group;
  uint32_t unique_id, account_id, charac_no, login_tick;
  uint32_t material_slot, pet_slot, count, target_item;
  uint8_t material_before[kNativeItemBytes], pet_before[kNativeItemBytes];
};

struct Result {
  Request request;
  uint32_t code;
  uint8_t material_after[kNativeItemBytes], pet_after[kNativeItemBytes];
};

#pragma pack(pop)
static_assert(sizeof(Request) == 182u && sizeof(Result) == 308u,
              "creature-growth pointer-free queue envelope");
bool ValidRequest(const Request&);
bool ValidateFenceEnvelope(const unsigned char*, uint32_t size);
bool Queue(const Request&);
bool ProcessCore(MySQL* identity_db, MySQL* inventory_db, const Request&, Result&);
bool RecoverPendingForCharacter(int group, uint32_t character);
bool CanSaveInventorySnapshot(int group, uint32_t character);

class Database : public DBDispatcher {
public:
  virtual bool dispatch(int signal, int user_idx, Stream*);
};

class Reply : public ISigDispatcher {
public:
  virtual int dispatch_sig(CUser*, char*, int);
};

} // namespace creature_growth_db
#endif
