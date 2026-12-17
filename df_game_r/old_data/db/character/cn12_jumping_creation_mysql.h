#ifndef CN12_JUMPING_CREATION_MYSQL_H_
#define CN12_JUMPING_CREATION_MYSQL_H_
#include "old_data/db/character/cn12_jumping_creation_store.h"
#include "old_game/activity/schedule/cn12_jumping_creation_profile.h"
class MySQL;
struct SIG_CREATE_CHARAC;
namespace cn12_jumping_creation_store {
class NativeDatabase : public Database {
public:
    explicit NativeDatabase(MySQL* database);
    bool Execute(const std::string& sql,uint64_t* affected);
    bool Query(const std::string& sql,size_t columns,Rows* rows);
    bool Sha256(const Bytes& bytes,std::string* digest32);
    void ResetUncertainSession();
private:
    MySQL* db_;
};

// Trusted server inputs only: payload already passed ordinary name/job/slot
// checks and makeGift, then BuildProfile. creation_coin is captured once from
// CEventMgr::GetCoinCharacCreate before reservation. No current-user effects.
bool BuildNativePlan(const SIG_CREATE_CHARAC& payload,
                     const cn12_jumping_creation::CreationExtension& extension,
                     uint32_t slot_limit,uint32_t created_at,uint32_t creation_coin,
                     Plan* output);

// Exact, metadata-only preflight. Does not claim load/view/delete integration.
// Both schemas must be reachable through the same pinned game DB connection.
bool CheckNativeSchema(Database& db,const Routes& routes);
bool NormalizeCreationPlan(Database& db,const Routes& routes,Plan* plan);
} // namespace cn12_jumping_creation_store
#endif
