#ifndef CN12_EVENT11_REMAINING_MAIL_H
#define CN12_EVENT11_REMAINING_MAIL_H
#include "old_data/db/mail/mailbox_payload.h"
#include <stdint.h>
#include <vector>
class MySQL;
namespace event11_remaining_mail {
enum{kConsumer=10};
#pragma pack(push,1)
struct Envelope {
 uint32_t feature;uint64_t campaign;uint32_t account;
 uint64_t logical0,logical1;
 SIG_MAILBOX_SEND_NEW_MAIL::Request request;
 uint8_t token[16],payload_sha[32];
};
#pragma pack(pop)
static_assert(sizeof(Envelope)==444,"remaining-event durable native mail envelope");
bool Seal(Envelope&);bool Valid(const Envelope&);
bool SchemaReady(MySQL*);
// These functions participate in the caller's existing feature transaction.
// connection_id pins writes; they never COMMIT or allocate a second connection.
bool Reserve(MySQL*,const Envelope&,uint32_t connection_id,bool authorized);
bool ReleaseAfterInventory(MySQL*,const Envelope&,uint32_t connection_id);
bool Pending(MySQL*,uint32_t feature,uint64_t campaign,uint32_t account,int group,std::vector<Envelope>&);
bool Delivered(MySQL*,const Envelope&,bool&);
bool Submit(const Envelope&);
enum Authorization{Denied=0,Ready=1,AlreadyDelivered=2};
Authorization AuthorizeCore(MySQL*state_db,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
bool MarkCore(MySQL*state_db,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
Authorization AuthorizeMail(MySQL*mail_db,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
bool MarkMailPersisted(MySQL*mail_db,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
typedef void(*Listener)(const SIG_MAILBOX_PERSISTENCE_CONTEXT&,bool);
bool SetListener(uint32_t feature,Listener);
void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&,bool);
}
#endif
