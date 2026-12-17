#ifndef OLDSRV_GAMEPLAY_REGRESSION_TRACE_H_
#define OLDSRV_GAMEPLAY_REGRESSION_TRACE_H_
#include "infra/network/packet/PacketEnum.h"

namespace gameplay_regression_trace {
inline bool Selected(unsigned int command) {
    switch (command) {
    case ENUM_CMDPACKET_ENTER_SELECT_DUNGEON:
    case ENUM_CMDPACKET_SELECT_DUNGEON:
    case ENUM_CMDPACKET_COMPOUND_ITEM:
    case ENUM_CMDPACKET_FINISH_LOADING:
    case ENUM_CMDPACKET_CHANGE_CHARAC_NAME:
    case ENUM_CMDPACKET_DEATH_TOWER_STAGE_CMD:
    case ENUM_CMDPACKET_USE_BOOSTER_ITEM:
    case ENUM_CMDPACKET_USE_LOTTERY_ITEM:
    case ENUM_CMDPACKET_COMPOUND_ITEM_BY_EXPERT_JOB:
    case ENUM_CMDPACKET_SECRET_SHOP_BUY_ITEM:
    case ENUM_CMDPACKET_SECRET_SHOP_OPEN_CLOSE:
    case ENUM_CMDPACKET_USE_RENAME_CARD:
    case ENUM_CMDPACKET_ADVANCE_ALTAR_START_GAME:
    case ENUM_CMDPACKET_DUNGEON_NPC_SHOP_OPEN_CLOSE:
    case ENUM_CMDPACKET_BREAK_TRAP_RESULT:
        return true;
    default:return false;
    }
}
inline bool RedactBody(unsigned int command) {
    return command==ENUM_CMDPACKET_CHANGE_CHARAC_NAME ||
           command==ENUM_CMDPACKET_USE_RENAME_CARD;
}
}  // namespace gameplay_regression_trace
#endif
