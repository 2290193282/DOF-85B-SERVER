#ifndef CN12_EVENT116_RUNTIME_H
#define CN12_EVENT116_RUNTIME_H
#include "event116_policy.h"
class CUser;class PacketBuf;struct _Charac_info;struct SIG_MAILBOX_PERSISTENCE_CONTEXT;
namespace event116_db {struct Message;}
namespace event116_runtime {
// Startup only. normal_only_server must be backed by the current CMD5 path
// rejecting Hardcore/Level60 and no external importer introducing such rows.
bool Initialize(bool normal_only_server);
const event116::Rule& Config();
bool NormalOnlyServer();
bool RosterEligible(const _Charac_info&);
bool IsReadyForUser(CUser*);
void OnLogin(CUser*);
void OnCharacterReady(CUser*);
void OnLevelUp(CUser*);
void OnGrowTypeChanged(CUser*);
void OnDisconnect(CUser*);
void Tick();
int OnDecide(CUser*,PacketBuf&);
void OnDatabaseResult(CUser*,const event116_db::Message&);
void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&,bool persisted);
}
#endif
