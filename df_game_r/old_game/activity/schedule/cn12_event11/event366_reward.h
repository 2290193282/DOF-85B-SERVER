#ifndef CN12_EVENT366_REWARD_H
#define CN12_EVENT366_REWARD_H
#include "event366_policy.h"
#include <stdint.h>
#include <string>
#ifdef EVENT366_HOST_MAIL_FIXTURE
#include "event366_mail_abi_fixture.h"
#else
#include "old_data/db/mail/mailbox_payload.h"
#endif
class MySQL;
struct SIG_SAVE_CHARAC;
namespace event366_reward {
static const uint32_t kCampaign=20260927u;
static const uint32_t kTokenNamespace=0x36364c45u;
struct Identity{uint32_t account,character;int group;};
struct SaveIntent {Identity identity;int previous_level,target_level;bool prepared;
 SaveIntent():identity(),previous_level(0),target_level(0),prepared(false){} };
// Startup-only PVF rule/template validation, before accepting players.
// false remains unavailable; no automatic shared-mail route registration.
bool Initialize(bool mail_consumer9_ready);
bool Ready();
// Sole DB_Q owner hooks. Never call from the game/dispatch actor thread.
bool PrepareSave(int user_idx,const SIG_SAVE_CHARAC&,SaveIntent&);
void ConfirmSave(const SaveIntent&);
void RecoverAtLogin(int user_idx,uint32_t account,uint32_t character);
// Explicit DB-bound core is exercised by isolated fixtures. Supplied db is
// the exact actor-group DB2 connection, not group0/default/log fallback.
bool PrepareCore(MySQL*,const Identity&,int proposed_level,bool campaign_open,SaveIntent&);
bool ConfirmCore(MySQL*,const Identity&);
bool LoginCore(MySQL*,const Identity&,bool campaign_open);
bool BuildCanonicalMail(const Identity&,unsigned tier,SIG_MAILBOX_SEND_NEW_MAIL::Request&);
bool BuildToken(const Identity&,unsigned tier,uint8_t out[16]);
enum MailAuthorization{kReject=0,kReady=1,kAlreadyDelivered=2};
MailAuthorization AuthorizeCore(MySQL* exact_state_db,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,
                                const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
bool MarkCore(MySQL* exact_state_db,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,
              const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
MailAuthorization AuthorizeMail(MySQL* actual_group_mail_db,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,
                                const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
// Call only after exact physical postal+letter delivery is independently
// established by consumer9's deterministic native-mail route.
bool MarkMailPersisted(MySQL* actual_group_mail_db,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,
                       const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&,bool persisted);
bool BuildVisibleMailCondition(int user_idx,uint32_t character,bool letter,std::string&condition);
}
#endif
