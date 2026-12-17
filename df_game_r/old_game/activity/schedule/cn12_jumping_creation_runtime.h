#ifndef CN12_JUMPING_CREATION_RUNTIME_H
#define CN12_JUMPING_CREATION_RUNTIME_H
#include "old_data/db/character/cn12_jumping_creation_mysql.h"
#include "old_data/db/character/cn12_jumping_creation_view.h"
#include "old_game/activity/schedule/cn12_jumping_creation_status.h"
class CUser;class Stream;class CStreamGuard;struct SIG_UPDATE_CHARAC_VIEW;
namespace cn12_jumping_runtime {
// Define1 only in the fully integrated build, after migration/schema preflight.
bool Connected();
bool CanCreate(CUser*,int job);
void OnLogin(CUser*);
void OnDisconnect(CUser*);
bool AppendCreate(CUser*,SIG_CREATE_CHARAC*,CStreamGuard&);
// Returns handled separately; malformed special sizes cannot fall into legacy.
bool HandleDatabase(int uid,Stream*,bool*handled);
bool HandleReply(CUser*,char*,int size);
bool PrepareLoginView(MySQL* game,MySQL* inventory,unsigned account);
bool SaveMergedView(MySQL* game,MySQL* inventory,const SIG_UPDATE_CHARAC_VIEW&);
bool ReadyCharacter(MySQL*,unsigned account,unsigned character);
std::string OrdinaryInsertPredicate();
class OrdinaryCreationGuard {
 struct Impl;Impl*impl_;
public:
 OrdinaryCreationGuard(MySQL*game,MySQL*inventory,unsigned account);
 ~OrdinaryCreationGuard();bool Acquired()const;
 bool HasFreeSlot();
};
}
#endif
