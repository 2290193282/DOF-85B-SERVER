#include <cstring>

#include "infra/log/format/trace.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "old_game/social/party/party.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/cn_only_part3_wire.h"
#include "infra/network/packet/packet_guard.h"

// These are the original const member symbols.  CDungeon's complete C-owned
// layout is not needed by this party-side admission transaction.
// IDA_EA: 0x85ABC80
// IDA_NAME: _ZN6CParty26checkInoutConditionDungeonEPK8CDungeon17ENUM_DUNGEON_MODE14ENUM_CMDPACKET
// DEMANGLED: CParty::checkInoutConditionDungeon(
//     CDungeon const*,ENUM_DUNGEON_MODE,ENUM_CMDPACKET)
int CParty::checkInoutConditionDungeon(const CDungeon* dungeon,
                                       ENUM_DUNGEON_MODE mode,
                                       ENUM_CMDPACKET command) {
    if (!dungeon) {
        return 1;
    }

    PacketGuard packet;
    const auto send_command_failure =
        [this, &packet, command, dungeon](int error,
                                bool include_failed_member,
                                unsigned char failed_member) -> bool {
        LogManager::logFormat(
            1, __FILE__, "CParty::checkInoutConditionDungeon", __LINE__,
            "[DUNGEON_ADMISSION][REJECT] command=%d dungeon=%d error=%d "
            "members=%d max_members=%d blood_type=%d failed_member=%u",
            static_cast<int>(command), dungeon->get_index(), error,
            get_member_count(), dungeon->get_limit_party_count(),
            dungeon->get_blood_dungeon_type(),
            static_cast<unsigned int>(failed_member));
        uint8_t wire_error = 0u;
        if (!cn_only_part3_wire::MapPositiveCommandError(
                error, wire_error)) {
            cMyTrace trace("CMD444CNWire", __LINE__, 5);
            trace("[party command wire reject] command(%d) error(%d)",
                  static_cast<int>(command), error);
            return false;
        }
        packet.clear();
        if (packet.put_header(1, command) != 1) {
            return false;
        }
        if (command == ENUM_CMDPACKET_REGISTER_QUICK_PARTY) {
            if (!cn_only_part3_wire::PutQuickPartyFailure(
                    packet, wire_error)) {
                return false;
            }
        } else if (packet.put_byte(0) != 1 ||
                   packet.put_byte(wire_error) != 1 ||
                   ((include_failed_member ||
                     command == ENUM_CMDPACKET_SELECT_DUNGEON) &&
                    packet.put_byte(include_failed_member ? failed_member : 0u) != 1)) {
            return false;
        }
        if (packet.finalize(true) == 0 || !packet.is_finallized() ||
            packet.getLastError() != 0) {
            return false;
        }
        send_to_party(packet);
        return true;
    };
    unsigned char failed_member = 0;

    // BlueMarble activity/session state and the DGN catalog flag are
    // independent owners.  A move-space 1 session may start only a dungeon
    // whose DNF12 [bluemarble] flag was imported.  Ordinary sessions are not
    // rejected here solely because a catalog entry is flagged.
    CUser* const activity_manager = getManager();
    if (activity_manager && activity_manager->getMoveSpace() == 1 &&
        !dungeon->isBlueMarbleDungeon()) {
        (void)send_command_failure(21, false, 0u);
        return 21;
    }

    // The original constructs four Inven_Item objects, then deliberately
    // clears their serialised state before CheckEnterAncientDungeon fills it.
    // Keep both the concrete object lifetime and that post-C2 zeroing.
    Inven_Item required_items[4];
    std::memset(required_items, 0, sizeof(required_items));
    int required_item_slots[4];
    std::memset(required_item_slots, 0, sizeof(required_item_slots));

    if (command == ENUM_CMDPACKET_REGISTER_QUICK_PARTY) {
        // IDA executes this preliminary four-seat validation pass before the
        // stamina rejection pass; retain it even though its result is unused.
        for (int seat = 0; seat <= 3; ++seat) {
            (void)checkValidUser(seat);
        }

        for (int seat = 0; seat <= 3; ++seat) {
            CUser* const user = get_user(seat);
            if (checkValidUser(seat) == 1 && user &&
                user->getCurCharacStamina() != 100) {
                (void)send_command_failure(234, false, 0u);
                return 234;
            }
        }
    }

    if (!CheckEnterAncientDungeon(dungeon, failed_member, required_items,
                                  required_item_slots)) {
        (void)send_command_failure(17, true, failed_member);
        return 17;
    }

    if (reinterpret_cast<const CDungeon*>(dungeon)->get_index() == 100 &&
        UseAncientDungeonItems(dungeon, required_items, required_item_slots) !=
            1) {
        PacketGuard select_dungeon_packet;
        // CN12's common CMD16 error handler unconditionally consumes one
        // member byte after the u8 error, even when error 1 does not use it.
        if (select_dungeon_packet.put_header(
                1, ENUM_CMDPACKET_SELECT_DUNGEON) == 1 &&
            select_dungeon_packet.put_byte(0) == 1 &&
            select_dungeon_packet.put_byte(1) == 1 &&
            select_dungeon_packet.put_byte(0) == 1 &&
            select_dungeon_packet.finalize(true) != 0 &&
            select_dungeon_packet.is_finallized() &&
            select_dungeon_packet.getLastError() == 0) {
            send_to_party(select_dungeon_packet);
        }
        return 17;
    }

    if (reinterpret_cast<const CDungeon*>(dungeon)->get_dimension_possible() > 0) {
        failed_member = 0;
        const int dimension_result =
            CheckEnterDimensionDungeon(dungeon, failed_member, true);
        if (dimension_result == 172 || dimension_result == 173) {
            (void)send_command_failure(
                dimension_result, true, failed_member);
            return dimension_result;
        }
        if (dimension_result == 171 || setStandardDimensionLevel(dungeon) != 1) {
            (void)send_command_failure(171, false, 0u);
            return 171;
        }
    }

    int start_failed_member = 0;
    int start_result = 0;
    if (mode != static_cast<ENUM_DUNGEON_MODE>(1)) {
        start_result = check_dungeon_start(dungeon, start_failed_member);
    }
    if (mode == static_cast<ENUM_DUNGEON_MODE>(1) || start_result == 0) {
        const int dungeon_index = reinterpret_cast<const CDungeon*>(dungeon)->get_index();
        const bool is_tournament_dungeon =
            dungeon_index == 120 || dungeon_index == 121;
        if (is_tournament_dungeon &&
            (get_member_count() > 1 ||
             mode == static_cast<ENUM_DUNGEON_MODE>(1))) {
            for (int seat = 0; seat <= 3; ++seat) {
                if (_checkValidUser(seat) == 1) {
                    CUser* const user = get_user(seat);
                    if (user) {
                        LogManager::logFormat(
                            1, "party.cpp",
                            "ENUM_ERROR CParty::checkInoutConditionDungeon(const CDungeon*, ENUM_DUNGEON_MODE, ENUM_CMDPACKET)",
                            0x25EB,
                            "TOURNAMENT_DUNGEON_ERROR_LOG : CHARAC_NO (%d) MODE (%d)",
                            user->getCurCharacNo(), static_cast<int>(mode));
                    }
                }
            }
            (void)send_command_failure(243, false, 0u);
            return 1;
        }
        return 0;
    }

    const bool include_failed_member =
        start_result == 10 || start_result == 95 || start_result == 243 ||
        start_result == 244 || start_result == 245 || start_result == 248;
    (void)send_command_failure(
        start_result, include_failed_member,
        static_cast<unsigned char>(start_failed_member));
    return start_result;
}
