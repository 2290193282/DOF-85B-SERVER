#ifndef CN12_DB_EVENT380_H
#define CN12_DB_EVENT380_H
#include "event_special_policy.h"
#include "event11_remaining_mail.h"
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"
class PacketBuf;

namespace event380_db {
enum {
  kSignal = 805,
  kFenceKind = 16,
  kMagic = 0x30383345,
  kVersion = 1
};

static const uint64_t kCampaign = 202609270380ULL;

enum Kind {
  kFreeTicket = 0,
  kPull = 1
};

enum Operation {
  kLoad = 1,
  kPrepare = 2,
  kFinalize = 3,
  kClear = 4,
  kPoolInfo = 5,
  kReceipt = 6
};

enum Code {
  kOk = 0,
  kUnavailable = 1,
  kConflict = 2,
  kBusy = 3,
  kDatabaseError = 4,
  kSchemaUnavailable = 5,
  kStaleTarget = 6,
  kOtherCharacter = 7
};

enum Phase {
  kNone = 0,
  kPrepared = 1,
  kDone = 2,
  kWaitingMail = 3
};

#pragma pack(push, 1)

struct Slot {
  uint16_t index, reserved;
  uint8_t before[61], after[61];
};

struct Plan {
  uint32_t kind, day, ordinal, utc_time;
  int32_t origin_group;
  uint32_t origin_character, account;
  uint64_t attempt_id, pool_revision;
  uint32_t target_item, next_item, won, roll, rate, via_mail, slot_count, event_coin;
  uint16_t ticket_slot, reward_slot;
  uint8_t reward[61];
  Slot slots[2];
  uint8_t before_sha[32], after_sha[32];
  event11_remaining_mail::Envelope envelope;
  uint8_t plan_sha[32];
};

struct Notice {
  uint64_t id;
  uint32_t item;
  char name[30];
};

struct Message {
  uint32_t magic, version, operation, code;
  int32_t user_idx, server_group;
  uint32_t unique_id, account_id, character_id, session_token;
  uint64_t campaign, sequence, pending_id, pool_revision, cursor, receipt_id, run_key;
  uint32_t utc_time, day, initial_item, pool_item, phase, login_flag, clear_count, clear_tickets,
      due_day, due_ordinal, due, mail_count, notice_count, initial_poll;
  Plan plan;
  event11_remaining_mail::Envelope mail;
  Notice notices[4];
};

#pragma pack(pop)
static_assert(sizeof(Plan) == 933, "380 immutable debit/award image");
static_assert(sizeof(Message) + 8 < 2048, "380 worker envelope bound");
bool HashPlan(Plan&);
bool ValidPlan(const Plan&);
bool Queue(const Message&);
bool QueueFenced(const Message&);
bool ValidateFenceEnvelope(const uint8_t*, size_t);

class Database : public DBDispatcher {
public:
  virtual bool dispatch(int, int, Stream*);
};

class Reply : public ISigDispatcher {
public:
  virtual int dispatch_sig(CUser*, char*, int);
};
} // namespace event380_db

namespace event380_runtime {
const event11_special::SwordRules& Config();
bool Initialize(bool);
bool IsReadyForUser(CUser*);
bool HasPendingUser(int);
void OnCharacterReady(CUser*);
void OnDisconnect(CUser*);
void OnProperDungeonClear(CUser*, int dungeon_index, uint64_t);
void Tick();
int OnRequest(CUser*, PacketBuf&);
void OnDatabaseResult(CUser*, const event380_db::Message&);
void OnMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&, bool);
} // namespace event380_runtime
#endif
