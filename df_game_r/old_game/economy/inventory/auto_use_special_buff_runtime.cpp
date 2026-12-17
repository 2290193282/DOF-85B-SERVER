#include "old_game/economy/inventory/auto_use_special_buff_runtime.h"

#include "common/types/stackable_value_types.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

#include <new>

namespace auto_use_special_buff {

static_assert(ENUM_NOTIPACKET_AUTO_USE_SPECIAL_BUFF_ITEM_USE_ITEM == 645,
              "auto-use special buff notification id changed");

bool BuildItemUseNotification(PacketBuf& packet, int32_t item_id) {
    if (item_id <= 0) {
        return false;
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_AUTO_USE_SPECIAL_BUFF_ITEM_USE_ITEM) == 1 &&
        candidate->put_int(item_id) == 1 &&
        candidate->get_index() == PacketBuf::PACKET_HEADER_SIZE + 4 &&
        candidate->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
        candidate->finalize(true) != 0 && candidate->is_finallized() &&
        candidate->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
    if (built) {
        packet.clear();
        packet.copy(*candidate);
    }
    delete candidate;
    return built && packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool Trigger(CUser* user, int32_t item_id) {
    if (!user) {
        return false;
    }
    CItem* const prototype = G_CDataManager()->find_item(item_id);
    if (!prototype || prototype->is_stackable() != 1) {
        return false;
    }
    CStackableItem* const stackable =
        static_cast<CStackableItem*>(prototype);
    if (stackable->GetItemType() !=
        STACKABLE_SERVER_ITEM_TYPE_AUTO_USE_SPECIAL_BUFF) {
        return false;
    }

    PacketGuard notification;
    if (!BuildItemUseNotification(*notification.get(), item_id)) {
        return false;
    }
    user->_processContinuousItem(static_cast<unsigned int>(item_id),
                                 stackable);
    user->Send(notification);
    return true;
}

}  // namespace auto_use_special_buff
