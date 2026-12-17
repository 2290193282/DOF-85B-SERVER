#ifndef OLDSRV_ABYSS_LEVEL_REWARD_H_
#define OLDSRV_ABYSS_LEVEL_REWARD_H_

#include <stdint.h>
#include <string>
#include "old_data/db/mail/mailbox_payload.h"

class MySQL;
struct SIG_SAVE_CHARAC;

namespace abyss_level_reward {

enum { kFirstLevel = 81, kLastLevel = 85, kItemId = 3330, kItemCount = 500 };
// Token consists of four little-endian u32s: namespace, group, character, level.
const uint32_t kTokenNamespace = 0x34324241u;  // "AB24"

struct SaveIntent {
    uint32_t account_id;
    uint32_t charac_no;
    int32_t server_group;
    int32_t previous_level;
    int32_t target_level;
    bool prepared;
    SaveIntent() : account_id(0), charac_no(0), server_group(0),
        previous_level(0), target_level(0), prepared(false) {}
};

// DB_Q owner only. DB2 owns intent; DB3 owns the native mail/journal.
// Prepare durable intent BEFORE writing character lev.
// Confirm/recovery only activates pre-existing intent after reading persisted lev.
bool PrepareSave(int user_idx, const SIG_SAVE_CHARAC& payload, SaveIntent& intent);
void ConfirmSave(const SaveIntent& intent);
void RecoverFromDatabase(int user_idx, uint32_t account_id, uint32_t charac_no);

enum MailAuthorization { kMailRejected = 0, kMailReady = 1, kMailAlreadyDelivered = 2 };
// Consumer 4 uses the existing signal-128 exact-mail owner, with its own
// per-character progress row. A delivered bit is a durable terminal state.
MailAuthorization AuthorizeMail(MySQL* mail_db,
    const SIG_MAILBOX_PERSISTENCE_CONTEXT& context,
    const SIG_MAILBOX_SEND_NEW_MAIL::Request& request);
enum MailPersistResult { kPersistFailed = 0, kPersistFirstDelivery = 1, kPersistAlreadyDelivered = 2 };
MailPersistResult MarkMailPersisted(MySQL* mail_db,
    const SIG_MAILBOX_PERSISTENCE_CONTEXT& context);
// Game-thread completion does not mutate CUser or run SQL; native monitor
// notification remains responsible for the currently online character.
void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT& context, bool success);

// DB127 only. Restricts the five exact native tokens for this receiver/group
// until DB3's complete delivery receipt matches the canonical payload.
// The returned predicate is built solely from internal identities/hex bytes.
bool BuildVisibleMailCondition(int user_idx, uint32_t charac_no,
                               bool letter_table, std::string& condition);

}  // namespace abyss_level_reward
#endif
