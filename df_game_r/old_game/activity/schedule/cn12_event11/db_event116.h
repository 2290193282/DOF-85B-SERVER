#ifndef CN12_DB_EVENT116_H
#define CN12_DB_EVENT116_H
#include "event116_policy.h"
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"
#include "old_data/db/mail/mailbox_payload.h"
class MySQL;
namespace event116_db {
enum {kMagic=0x36313145,kVersion=1};
enum Operation {Load=1,Decide=2,Reserve=3,Confirm=4};
enum Code {Ok=0,Unavailable=1,SchemaUnavailable=5,AlreadyDecided=18,NotEligible=19,Pending=20,DatabaseError=255};
enum Phase {Absent=0,Prepared=1,Delivered=2};
#pragma pack(push,1)
struct Plan {
 event116::ClaimKey key;
 uint32_t milestone,owner_character;int32_t owner_group;
 uint8_t delivery_token[16];
 SIG_MAILBOX_SEND_NEW_MAIL::Request request;
 uint8_t payload_sha[32];
};
struct Message {
 uint32_t magic,version,operation,code;
 int32_t user_idx,server_group;
 uint32_t unique_id,account_id,character_id,session_token,request_token;
 uint64_t campaign;
 uint32_t target,main_delivered,sub_delivered_mask;
 uint32_t kind,milestone,phase;
 uint64_t state_version;
 Plan plan;
};
#pragma pack(pop)
static_assert(sizeof(Message)+8<2048,"116 single exact-mail plan native Stream size");
bool HashPlan(Plan&);
bool ValidPlan(const Plan&);
bool Queue(const Message&);
bool QueueAfterCharacterSave(const Message&);
bool ValidateFenceEnvelope(const uint8_t*,size_t);
// Invoked by shared signal128 worker BEFORE any postal mutation. The common
// idempotent postal+receipt path must read an existing receipt before insert.
enum MailAuthorization {MailDenied=0,MailReady=1,MailAlreadyDelivered=2};
MailAuthorization AuthorizeMail(MySQL* exact_db3,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
class Database:public DBDispatcher {public:virtual bool dispatch(int,int,Stream*);};
class Reply:public ISigDispatcher {public:virtual int dispatch_sig(CUser*,char*,int);};
}
#endif
