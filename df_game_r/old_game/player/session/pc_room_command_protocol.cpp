#include "old_game/player/session/pc_room_command_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace pc_room_command_protocol {
namespace {

bool FinalizeAndCommit(PacketBuf& destination,
                       PacketBuf* candidate,
                       size_t body_size) {
    if (!candidate ||
        candidate->get_index() !=
            PacketBuf::PACKET_HEADER_SIZE + static_cast<int>(body_size) ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate->finalize(true) == 0 || !candidate->is_finallized() ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.clear();
    destination.copy(*candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool BuildTwoByteFailure(PacketBuf& destination,
                         ENUM_CMDPACKET command,
                         uint8_t error_code) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = candidate->clear() != 0 &&
                 candidate->put_header(ENUM_PACKETCLASS_CMDPACKET,
                                       command) == 1 &&
                 candidate->put_byte(0) == 1 &&
                 candidate->put_byte(static_cast<int>(error_code)) == 1;
    if (built) {
        built = FinalizeAndCommit(destination, candidate, 2u);
    }
    delete candidate;
    return built;
}

}  // namespace

bool BuildPlayerListSuccessResponse(PacketBuf& destination,
                                    const PlayerListWireEntry* entries,
                                    size_t entry_count) {
    if (entry_count > kMaximumPlayerListEntries ||
        (entry_count != 0u && !entries)) {
        return false;
    }

    size_t body_size = 2u;
    for (size_t index = 0; index < entry_count; ++index) {
        const PlayerListWireEntry& entry = entries[index];
        if (entry.encoded_character_name_length >
                kMaximumEncodedCharacterNameLength ||
            (entry.encoded_character_name_length != 0u &&
             !entry.encoded_character_name)) {
            return false;
        }
        body_size += 4u + entry.encoded_character_name_length + 2u + 5u;
    }

    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }

    bool built =
        candidate->clear() != 0 &&
        candidate->put_header(
            ENUM_PACKETCLASS_CMDPACKET,
            ENUM_CMDPACKET_REQUEST_PC_ROOM_PLAYER_LIST) == 1 &&
        candidate->put_byte(1) == 1 &&
        candidate->put_byte(static_cast<int>(entry_count)) == 1;

    for (size_t index = 0; built && index < entry_count; ++index) {
        const PlayerListWireEntry& entry = entries[index];
        const int name_length =
            static_cast<int>(entry.encoded_character_name_length);
        built =
            candidate->put_int(name_length) == 1 &&
            (name_length != 0 &&
                 candidate->put_str(entry.encoded_character_name,
                                    name_length) == 1 ||
             name_length == 0) &&
            candidate->put_short(static_cast<int>(entry.player_value)) == 1 &&
            candidate->put_byte(static_cast<int>(entry.client_field_0)) == 1 &&
            candidate->put_byte(static_cast<int>(entry.client_field_1)) == 1 &&
            candidate->put_byte(static_cast<int>(entry.client_field_2)) == 1 &&
            candidate->put_byte(static_cast<int>(entry.client_field_3)) == 1 &&
            candidate->put_byte(static_cast<int>(entry.client_field_4)) == 1;
    }
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

bool BuildPlayerListFailureResponse(PacketBuf& destination,
                                    uint8_t error_code) {
    return BuildTwoByteFailure(destination,
                               ENUM_CMDPACKET_REQUEST_PC_ROOM_PLAYER_LIST,
                               error_code);
}

bool BuildPlayerCountSuccessResponse(PacketBuf& destination,
                                     uint8_t player_count) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->clear() != 0 &&
        candidate->put_header(
            ENUM_PACKETCLASS_CMDPACKET,
            ENUM_CMDPACKET_REQUEST_PC_ROOM_PLAYER_COUNT) == 1 &&
        candidate->put_byte(1) == 1 &&
        candidate->put_byte(static_cast<int>(player_count)) == 1;
    if (built) {
        built = FinalizeAndCommit(destination, candidate, 2u);
    }
    delete candidate;
    return built;
}

bool BuildPlayerCountFailureResponse(PacketBuf& destination,
                                     uint8_t error_code) {
    return BuildTwoByteFailure(destination,
                               ENUM_CMDPACKET_REQUEST_PC_ROOM_PLAYER_COUNT,
                               error_code);
}

bool BuildPlayTimeRewardResponse(PacketBuf& destination, int result_code) {
    if (result_code < 0 || result_code > 0xff) {
        return false;
    }

    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->clear() != 0 &&
        candidate->put_header(
            ENUM_PACKETCLASS_CMDPACKET,
            ENUM_CMDPACKET_PC_ROOM_PLAY_TIME_REWARD) == 1;
    if (result_code == 0) {
        built = built && candidate->put_byte(1) == 1;
        if (built) {
            built = FinalizeAndCommit(destination, candidate, 1u);
        }
    } else {
        built = built && candidate->put_byte(0) == 1 &&
                candidate->put_byte(result_code) == 1;
        if (built) {
            built = FinalizeAndCommit(destination, candidate, 2u);
        }
    }
    delete candidate;
    return built;
}

}  // namespace pc_room_command_protocol
