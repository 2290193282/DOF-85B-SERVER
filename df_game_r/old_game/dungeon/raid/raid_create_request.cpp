#include "old_game/dungeon/raid/raid_create_request.h"

#include "infra/network/packet/packet_buf.h"

#include <algorithm>
#include <string>

namespace raid {

// CLIENT_IDA_EVIDENCE: WriteCmdCreateRaid @0x009BC81E writes int32 config
// index followed by uint32 byte length and CP936 bytes without a NUL. The
// shared finalizer follows immediately at 0x009BC85C.
bool ReadRaidCreateRequest(PacketBuf& packet, RaidCreateRequest* request) {
    if (!request) {
        return false;
    }

    int raid_config_index = -1;
    unsigned int raid_name_length = 0u;
    if (packet.get_int(raid_config_index) != 1 || raid_config_index < 0 ||
        packet.get_int(raid_name_length) != 1 || raid_name_length == 0u) {
        return false;
    }

    if (raid_name_length >
        static_cast<unsigned int>(PacketBuf::PACKET_BUFFER_LIMIT)) {
        return false;
    }

    std::string raid_name(raid_name_length, '\0');
    if (packet.get_binary(&raid_name[0], static_cast<int>(raid_name_length)) != 1 ||
        !packet.is_business_read_complete() ||
        std::find(raid_name.begin(), raid_name.end(), '\0') != raid_name.end()) {
        return false;
    }

    RaidCreateRequest decoded;
    decoded.raid_config_index = static_cast<int32_t>(raid_config_index);
    decoded.raid_name_cp936.swap(raid_name);
    *request = decoded;
    return true;
}

}  // namespace raid
