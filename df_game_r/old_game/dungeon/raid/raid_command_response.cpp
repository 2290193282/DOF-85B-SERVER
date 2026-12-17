#include "old_game/dungeon/raid/raid_command_response.h"

#include "infra/network/packet/interface_packet_buf.h"

#include <limits.h>
#include <stddef.h>

namespace raid {
namespace {

bool IsRaidCommand(ENUM_CMDPACKET command) {
    return command >= ENUM_CMDPACKET_CREATE_RAID &&
           command <= ENUM_CMDPACKET_RAID_MANAGER_WORK;
}

bool IsResultShapeValid(ENUM_CMDPACKET command,
                        const RaidCommandResult& result) {
    if (!IsRaidCommand(command)) {
        return false;
    }
    if (result.success) {
        if (result.error != 0u || !result.failure_detail_ids.empty()) {
            return false;
        }
        return command == ENUM_CMDPACKET_CREATE_RAID
                   ? result.raid_id > 0
                   : result.raid_id == 0;
    }

    if (result.error == 0u || result.raid_id != 0) {
        return false;
    }
    if (command != ENUM_CMDPACKET_START_RAID ||
        result.error !=
            static_cast<uint8_t>(RAID_COMMAND_ERROR_REQUIREMENT_LIST)) {
        return result.failure_detail_ids.empty();
    }

    const size_t maximum_details =
        static_cast<size_t>(PacketBuf::PACKET_BUFFER_LIMIT -
                            PacketBuf::PACKET_HEADER_SIZE - 6) /
        sizeof(int32_t);
    return result.failure_detail_ids.size() <= maximum_details &&
           result.failure_detail_ids.size() <=
               static_cast<size_t>(INT_MAX);
}

}  // namespace

bool BuildRaidCommandResponse(InterfacePacketBuf& packet,
                              ENUM_CMDPACKET command,
                              const RaidCommandResult& result) {
    if (!packet.get() || !IsResultShapeValid(command, result) ||
        packet.put_header(ENUM_PACKETCLASS_CMDPACKET, command) != 1 ||
        packet.put_byte(result.success ? 1 : 0) != 1) {
        return false;
    }

    if (result.success) {
        if (command == ENUM_CMDPACKET_CREATE_RAID &&
            packet.put_int(result.raid_id) != 1) {
            return false;
        }
    } else {
        if (packet.put_byte(result.error) != 1) {
            return false;
        }
        if (command == ENUM_CMDPACKET_START_RAID &&
            result.error ==
                static_cast<uint8_t>(
                    RAID_COMMAND_ERROR_REQUIREMENT_LIST)) {
            const int detail_count =
                static_cast<int>(result.failure_detail_ids.size());
            if (packet.put_int(detail_count) != 1) {
                return false;
            }
            for (size_t index = 0u;
                 index < result.failure_detail_ids.size(); ++index) {
                if (packet.put_int(result.failure_detail_ids[index]) != 1) {
                    return false;
                }
            }
        }
    }

    // PacketBuf::finalize preserves the original i386 return ABI.  Some
    // failure paths can return a non-null raw EAX value without setting the
    // finalized flag, so the return value alone is not a sufficient commit
    // barrier.
    return packet.finalize(true) != 0 && packet.is_finallized();
}

}  // namespace raid
