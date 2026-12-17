#ifndef OLDSRV_OLD_GAME_APPEARANCE_AVATAR_DREAM_AVATAR_BIND_CATALOG_H_
#define OLDSRV_OLD_GAME_APPEARANCE_AVATAR_DREAM_AVATAR_BIND_CATALOG_H_

#include <stdint.h>
#include <string>
#include <vector>

#include "common/config.h"

namespace dream_avatar_bind_catalog {

enum { kPartCount = 8, kRecipeItem = 10007246, kActionType = 114 };

struct Token {
    enum Kind { kInteger, kString, kType };
    Kind kind;
    int integer;
    std::string text;
};

struct Catalog {
    Catalog();
    // Indexed by native ENUM_CHARACTERJOB and native avatar equipment type.
    // Knight's current invalid job mapping is preserved, not repaired here.
    uint32_t results[oldsrv::config::kCharacterJobCount][kPartCount];
    int plus_values[kPartCount][3];
    int goal_values[kPartCount];
};

// Pure, bounded grammar. Failure leaves output untouched.
bool Parse(const std::vector<Token>& tokens, Catalog* output);
// Startup only: never re-enter the global RDAR lexer from a packet worker.
bool Initialize();
const Catalog* Get();
bool FindResult(int job, uint32_t item_id, int* native_part);

}  // namespace dream_avatar_bind_catalog

#endif
