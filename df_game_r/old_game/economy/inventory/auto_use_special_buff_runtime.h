#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_AUTO_USE_SPECIAL_BUFF_RUNTIME_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_AUTO_USE_SPECIAL_BUFF_RUNTIME_H_

#include <stdint.h>

class CUser;
class PacketBuf;

namespace auto_use_special_buff {

bool BuildItemUseNotification(PacketBuf& packet, int32_t item_id);
bool Trigger(CUser* user, int32_t item_id);

}  // namespace auto_use_special_buff

#endif  // OLDSRV_OLD_GAME_ECONOMY_INVENTORY_AUTO_USE_SPECIAL_BUFF_RUNTIME_H_
