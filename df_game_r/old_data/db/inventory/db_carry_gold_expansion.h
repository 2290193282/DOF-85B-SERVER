#ifndef OLDSRV_DB_CARRY_GOLD_EXPANSION_H_
#define OLDSRV_DB_CARRY_GOLD_EXPANSION_H_

#include <stdint.h>
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"

namespace carry_gold_db {
enum {
  kSignal = 821,
  kFenceKind = 17,
  kMagic = 0x47434e12,
  kVersion = 1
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
  uint32_t account_id, charac_no, login_tick;
  uint32_t unique_id;
  uint64_t session_generation;
  uint32_t before_money, after_money;
  uint8_t before_stage, target_stage;
  uint16_t reserved;
};

struct Result {
  Request request;
  uint32_t code, money;
  uint8_t stage;
  uint8_t reserved[3];
};

#pragma pack(pop)
static_assert(sizeof(Request) == 64u && sizeof(Result) == 76u,
              "carry-gold native DB message ABI drift");
bool ValidRequest(const Request& request);
bool Queue(const Request& request);
bool ValidateFenceEnvelope(const unsigned char* bytes, uint32_t size);
// Called before the legacy inventory load reads MyISAM money. Absent optional
// tables retain stage zero; an incomplete durable fee is recovered, never redrawn.
bool RecoverPendingForCharacter(int group, uint32_t character);
// Defense in depth for queued snapshots during a hybrid journal operation.
// Root's ordinary Save/SaveOnly gates provide the stronger live user fence.
bool CanSaveMoneySnapshot(int group, uint32_t character);

class Database : public DBDispatcher {
public:
  virtual bool dispatch(int signal, int user_idx, Stream* stream);
};

class Reply : public ISigDispatcher {
public:
  virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};
} // namespace carry_gold_db
#endif
