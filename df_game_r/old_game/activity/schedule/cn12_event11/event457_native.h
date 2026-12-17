#ifndef CN12_EVENT457_NATIVE_H
#define CN12_EVENT457_NATIVE_H
#include "event457_policy.h"
#include <stdint.h>
#include <stddef.h>
#include <string>
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"
#ifdef EVENT457_HOST_FIXTURE
#include "event457_mail_abi_fixture.h"
#else
#include "old_data/db/mail/mailbox_payload.h"
#endif
class MySQL;class PacketBuf;
namespace event457_native {
enum {kSignal=810,kMailConsumer=7,kMagic=0x37353445,kVersion=1,kMailBytes=364};
static const uint64_t kCampaign=202609270457ULL;
enum Operation{kVisit=1,kChoose=2,kMailAck=3};
enum Scope{kUnknownScope=0,kAccountScope=1};
enum Code{kOk=0,kDenied=1,kConflict=2,kDatabaseError=3};
#pragma pack(push,1)
// Fixed projection: native policy State padding differs between MSVC/i386 GCC.
struct StateImage {
 uint32_t account,day,item,base_count,accrued,recipient,group;uint64_t revision;uint32_t phase;
 operator cn12_event457::State()const{cn12_event457::State s;s.account=account;s.day=day;s.item=item;s.base_count=base_count;s.accrued=accrued;s.recipient=recipient;s.group=group;s.revision=revision;s.phase=static_cast<cn12_event457::Phase>(phase);return s;}
 StateImage&operator=(const cn12_event457::State&s){account=s.account;day=s.day;item=s.item;base_count=s.base_count;accrued=s.accrued;recipient=s.recipient;group=s.group;revision=s.revision;phase=s.phase;return *this;}
};
struct MailImage {cn12_event457::Claim claim;uint8_t token[16],sha[32],request[kMailBytes];};
struct Message {
 uint32_t magic,version,operation,code;int32_t user_idx,group;
 uint32_t unique,account,character,session,request_serial,utc,day,draw,action,scope;
 uint64_t campaign,expected_revision;
 StateImage state;MailImage mail;uint32_t has_mail,mail_persisted;
};
#pragma pack(pop)
static_assert(sizeof(SIG_MAILBOX_SEND_NEW_MAIL::Request)==kMailBytes,"actual mail ABI");
static_assert(sizeof(StateImage)==40&&sizeof(cn12_event457::Claim)==32,"fixed state and claim");
static_assert(sizeof(Message)+8<2048,"bounded native stream");
const cn12_event457::Rules& Rules();
bool BuildCanonicalMail(const cn12_event457::Claim&,MailImage&);
bool ValidMail(const MailImage&);
// Startup-built prototype projection, immutable after Ready publication.
bool CanonicalTemplate(uint32_t item,SIG_MAILBOX_SEND_NEW_MAIL::Request&);
bool ProcessCore(MySQL*,Message&,uint32_t now,bool scheduled);
bool MailPreflight(MySQL*,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
bool MailAlreadyPersisted(MySQL*,const SIG_MAILBOX_PERSISTENCE_CONTEXT&);
// Caller MUST first verify the ordinary signal128 physical postal+letter receipt.
bool MarkMailPersisted(MySQL*,const SIG_MAILBOX_PERSISTENCE_CONTEXT&,const SIG_MAILBOX_SEND_NEW_MAIL::Request&);
bool BuildVisibleMailCondition(bool letter,std::string& condition);
bool Queue(const Message&);
class Database:public DBDispatcher {public:virtual bool dispatch(int,int,Stream*);};
class Reply:public ISigDispatcher {public:virtual int dispatch_sig(CUser*,char*,int);};
// Defaults are intentionally closed until scope/day and consumer7 are approved.
bool Initialize(Scope approved_scope,unsigned approved_reset_hour,bool mail_route_ready);
bool Ready();void OnCharacterReady(CUser*);void OnDisconnect(CUser*);
bool IsReadyForUser(CUser*);
int OnRequest(CUser*,PacketBuf&);void OnDatabaseResult(CUser*,const Message&);
void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&,bool);
void Tick();
}
#endif
