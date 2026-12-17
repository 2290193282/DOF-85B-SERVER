#include "old_game/activity/schedule/lucky_character_inter.h"

#include <string.h>

#include "old_data/db/event/lucky_character_db_contract.h"
#include "old_game/activity/schedule/lucky_character_runtime.h"

InterLuckyCharacterSchedule::InterLuckyCharacterSchedule()
    : TaiwanInterfaceInterDispatcher(
          static_cast<TaiwanInternalPack::T>(
              lucky_character_db::kTaiwanInnerCode)) {}

InterLuckyCharacterSchedule::~InterLuckyCharacterSchedule() {}

int InterLuckyCharacterSchedule::dispatch_sig(CUser* user,
                                               char* payload,
                                               int payload_size) {
    (void)user;
    if (!payload ||
        payload_size != static_cast<int>(sizeof(lucky_character_db::Result))) {
        return 0;
    }
    lucky_character_db::Result result = {};
    memcpy(&result, payload, sizeof(result));
    if (!lucky_character_db::IsValidResult(result)) {
        return 0;
    }
    // DISPATCH_Q owns all game/session state.  The DB thread only materializes
    // a complete, pointer-free snapshot and never iterates live CUser objects.
    lucky_character::ApplySnapshot(result);
    return 1;
}
