#include "old_game/pvp/battlefield/war_room.h"

#include <vector>

#include "common/manager/global_lifecycle.h"
#include "old_game/pvp/battlefield/war_area_counter.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

namespace {

const char kWarRoomFile[] = "WarRoom.cpp";
const char kSendGuildFpFunction[] = "void WarRoom::SendGuildFP()";

}  // namespace

// IDA_EA: 0x86BC0B0
// IDA_NAME: _ZN7WarRoom11SendGuildFPEv
// DEMANGLED: WarRoom::SendGuildFP(void)
void WarRoom::SendGuildFP() {
    const int waiter_count = GetWaiterCount();
    ENUM_WALKOUT_TYPE proposed_walkout_types[6];
    for (int slot = 0; slot <= 5; ++slot) {
        proposed_walkout_types[slot] = war_field_.walkout_types_[slot];
    }

    PacketGuard packet;
    if (packet.put_header(0, ENUM_NOTIPACKET_CLEAR_WARAREA_FP) != 1 ||
        packet.put_byte(waiter_count) != 1) {
        return;
    }

    const int kick_point =
        G_CDataManager()->get_war_area_counter()->kick_point;
    for (int slot = 0; slot <= 5; ++slot) {
        CUser* const user = war_field_.room_users_[slot];
        if (user && user->GetFinishPointTotal() < kick_point) {
            proposed_walkout_types[slot] =
                static_cast<ENUM_WALKOUT_TYPE>(9);
        }
    }

    if (waiter_count > 4) {
        int minimum_finish_point = 0x7fffffff;
        std::vector<int> minimum_slots;
        for (int slot = 0; slot <= 5; ++slot) {
            CUser* const user = war_field_.room_users_[slot];
            if (!user) {
                continue;
            }

            const int finish_point = user->GetFinishPointTotal();
            if (finish_point >= minimum_finish_point) {
                if (finish_point == minimum_finish_point) {
                    minimum_slots.push_back(slot);
                }
            } else {
                minimum_finish_point = finish_point;
                minimum_slots.clear();
                minimum_slots.push_back(slot);
            }
        }

        for (std::vector<int>::const_iterator it = minimum_slots.begin();
             it != minimum_slots.end();
             ++it) {
            proposed_walkout_types[*it] =
                static_cast<ENUM_WALKOUT_TYPE>(10);
        }
    }

    bool ranked_slots[6] = {false, false, false, false, false, false};
    for (int rank = 0; rank < waiter_count; ++rank) {
        int selected_slot = -1;
        int selected_finish_point = -1;
        for (int slot = 0; slot <= 5; ++slot) {
            CUser* const user = war_field_.room_users_[slot];
            if (!user || ranked_slots[slot]) {
                continue;
            }

            const int finish_point = user->GetFinishPointTotal();
            if (finish_point >= selected_finish_point) {
                selected_finish_point = finish_point;
                selected_slot = slot;
            }
        }

        if (selected_slot == -1) {
            LogManager::logFormat(1,
                                  kWarRoomFile,
                                  kSendGuildFpFunction,
                                  0x430,
                                  "maxPlayer (%d)",
                                  -1);
            return;
        }

        ranked_slots[selected_slot] = true;
        if (packet.put_byte(selected_slot) != 1 ||
            packet.put_byte(static_cast<int>(
                proposed_walkout_types[selected_slot])) != 1) {
            return;
        }
    }

    // DNF12 adds a mandatory second list after the ranking list.  Zero details
    // is wire-safe and parse-complete, but it is only a temporary compatibility
    // fallback: the target uses detail_seat to populate result presentation
    // state.  The restored server has no authoritative provider for choosing
    // that subset, so a nonzero record must not be guessed here.
    if (packet.put_byte(0) != 1 || !packet.finalize(true)) {
        return;
    }

    // Commit the computed walkout decisions only after NOTI96 is immutable.
    for (int slot = 0; slot <= 5; ++slot) {
        war_field_.walkout_types_[slot] = proposed_walkout_types[slot];
    }
    SendToRoom(packet);
}
