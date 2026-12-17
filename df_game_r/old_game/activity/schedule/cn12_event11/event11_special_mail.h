#ifndef CN12_EVENT11_SPECIAL_MAIL_H
#define CN12_EVENT11_SPECIAL_MAIL_H
#include "mahjong_mail_policy.h"
#include "old_data/db/mail/mailbox_payload.h"
class MySQL;
namespace event11_special_mail {
enum MailAuthorization { kMailRejected=0,kMailReady=1,kMailAlreadyDelivered=2 };
enum MailPersistResult { kPersistFailed=0,kPersistFirstDelivery=1,kPersistAlreadyDelivered=2 };
// DB feature worker ONLY; caller owns a live state transaction and must commit
// both state/revision and this outbox insert together before QueueReservedMail.
bool ReserveInCurrentStateTransaction(MySQL* state_db,
    const event11_special::MahjongMailPlan& plan,uint32_t transaction_connection_id);
bool QueueReservedMail(int server_group,const uint8_t token[16]);
MailAuthorization AuthorizeMail(MySQL* mail_db,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,
    const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
// Called by native signal-128 owner only after its exact-token durable postal
// receipt. Works offline; round outbox row is the persisted commit authority.
MailPersistResult MarkMailPersisted(MySQL* mail_db,const SIG_MAILBOX_PERSISTENCE_CONTEXT&);
bool ReadRoundCommitProof(int server_group,const uint8_t token[16],
    event11_special::RoundRewardCommitProof&);
typedef void (*MailResultCallback)(const SIG_MAILBOX_PERSISTENCE_CONTEXT&,bool);
void SetMailResultCallback(MailResultCallback);
// Game-thread callback; no SQL. DB already recorded delivery before this ACK.
void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&,bool success);
} // namespace event11_special_mail
#endif
