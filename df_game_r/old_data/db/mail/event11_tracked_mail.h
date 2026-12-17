#ifndef CN12_EVENT11_TRACKED_MAIL_H
#define CN12_EVENT11_TRACKED_MAIL_H
#include "old_data/db/mail/mailbox_payload.h"
#include <string>
class MySQL;
// Set in the deployed build ONLY after every actual-group DB3 has the barrier
// migration. It must remain set across restarts and feature disablement.
#ifndef CN12_EVENT11_MAIL_BARRIER_DEPLOYED
#define CN12_EVENT11_MAIL_BARRIER_DEPLOYED 0
#endif
namespace event11_tracked_mail {
enum Authorization { Denied=0, Ready=1, AlreadyDelivered=2 };
enum Completion { Failed=0, First=1, Replay=2 };
bool IsConsumer(unsigned consumer);
int ReplayResult(unsigned consumer);
bool IsSuccessfulReply(unsigned consumer,int result);
// Startup-only publication after feature-specific rule/schema/route validation.
// Default is zero. This cannot enable consumers in an unmigrated build.
bool ConfigureVerifiedConsumers(unsigned consumer_mask);
bool ConsumerEnabled(unsigned consumer);
// Legacy DB_Q only: exact actual-group DB3, never FEATURE_DB3/FEATURE_DB2.
bool SchemaReady(MySQL*);
Authorization Authorize(MySQL*,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,
                        const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
bool MarkFeature(MySQL*,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,
                 const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
// Durable exact reservation MUST precede either native letter or postal INSERT.
bool Reserve(MySQL*,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,const uint8_t sha[32]);
Completion Complete(MySQL*,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,const uint8_t sha[32]);
// Applies regardless of runtime enabled mask. Every list and cleanup uses it.
bool BuildVisibleMailCondition(MySQL* exact_db3,bool letter,std::string& condition);
// Dispatch/game thread only: no SQL; works without a live CUser.
void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&,bool persisted);
}
#endif

