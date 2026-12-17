#ifndef CN12_GM_LEGACY_DURABILITY_H_
#define CN12_GM_LEGACY_DURABILITY_H_

#include <stdint.h>
#include <string>

class MySQL;

namespace gm_legacy_durability {

enum Table {
    kInventory = 1u,
    kQuestShop = 2u,
    kCharacterQuest = 4u,
    kCharacterInfo = 8u,
    kCharacterStat = 16u,
    kSkill = 32u,
    kFairPvpSkill = 64u,
    kPostal = 128u,
    kLetter = 256u,
    kTitleBook = 512u,
    kAchievement = 1024u,
};

// Local-file policy only. No SQL, data rewrite, privilege escalation or
// dynamic filenames: all tables are selected by the closed mask above.
// Caller must first close/flush the exact named tables on the local server.
bool SyncClosedMyisamFiles(const std::string& data_directory,
                          const std::string& database, uint32_t tables);

// Native DB-worker boundary. Call after the target owner has fenced ordinary
// writers. A fresh dedicated session owns FLUSH, which implicitly commits;
// the caller's existing transaction is never used for that statement.
// All target-domain updates must ALREADY be committed; this helper does not
// make another connection's uncommitted InnoDB writes durable.
// Metadata/readback alone does not mint this receipt: SQL flush AND explicit
// fsync of MYD, MYI and their directory must all succeed on unchanged inodes.
// The calling owner binds this result to its exact step/payload/postimages.
// Startup must verify direct local mysqld (no loopback proxy). Remote DBs
// require their own storage owner and cannot use this local-file policy.
bool FlushAndSync(MySQL* exact_native_database, uint32_t tables);

}  // namespace gm_legacy_durability
#endif
