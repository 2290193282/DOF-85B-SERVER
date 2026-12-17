#include "old_game/player/session/client_basic_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <cstring>
#include <new>

namespace client_basic_notification_protocol {
namespace {

enum {
    kIntegrityReserveBytes = 4,
    kDungeonPermissionFixedBodySize = 2,
    kDungeonPermissionEntryBodySize = 3,
    kMessageFixedBodySize = 8,
    kMaximumOrdinaryDungeonPermissionCount = 0xfffe,
    kMaximumMessageType = 56,
    kMaximumServerGroup = 249,
    kMaximumEncodedTextLength = 255,
    kMonitorGmRequestMidReplyBytes = 0x34,
    kMonitorGmRequestMidDatabaseIdOffset = 0x0e,
    kMonitorGmRequestMidCharacterNameOffset = 0x16,
    kMonitorGmRequestMidCharacterNameBytes = 30,
    kMaximumGmRequestMidCharacterNameLength = 29,
};

static_assert(ENUM_NOTIPACKET_CHECK_CONNECTION == 0,
              "check-connection notification id changed");
static_assert(ENUM_NOTIPACKET_STAMINA == 4,
              "stamina notification id changed");
static_assert(ENUM_NOTIPACKET_DUNGEON_PERMISSION == 5,
              "dungeon-permission notification id changed");
static_assert(ENUM_NOTIPACKET_MESSAGE == 12,
              "message notification id changed");
static_assert(ENUM_NOTIPACKET_ENTER_GAMEWORLD_COMPLETE == 124,
              "world-entry-complete notification id changed");
static_assert(ENUM_NOTIPACKET_REVIVAL_CHARAC_TIMEOUT == 228,
              "revival-character-timeout notification id changed");
static_assert(ENUM_NOTIPACKET_GM_REQUEST_MID == 126,
              "GM-request-MID notification id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kIntegrityReserveBytes);
}

bool FinalizeAndCommit(PacketBuf& destination,
                       PacketBuf* candidate,
                       size_t body_size) {
    // PacketBuf::copy intentionally does not clear last_error_.  Reject a
    // poisoned destination before touching its bytes so a failed build is
    // observable and fully atomic to the caller.
    if (destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        !candidate ||
        candidate->get_index() !=
            PacketBuf::PACKET_HEADER_SIZE + static_cast<int>(body_size) ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate->finalize(true) == 0 || !candidate->is_finallized() ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.copy(*candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

PacketBuf* AllocateCandidate() {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (candidate && candidate->clear() == 0) {
        delete candidate;
        return 0;
    }
    return candidate;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered NOTI0 handler VA 0x00B44220 consumes no
// body bytes, then constructs CMD0 with two zero i32 response fields.
bool BuildCheckConnectionNotification(PacketBuf& destination) {
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    bool built = candidate->put_header(
                     ENUM_PACKETCLASS_NOTIPACKET,
                     ENUM_NOTIPACKET_CHECK_CONNECTION) == 1;
    if (built) {
        built = FinalizeAndCommit(destination, candidate, 0u);
    }
    delete candidate;
    return built;
}

// CLIENT_IDA_EVIDENCE: HandleNotiEnterGameWorldComplete @0x00B6E9C0 spans
// 0x781 bytes / 551 instructions.  Its 144 calls contain no reference to any
// Packet_Read* helper, proving an exact empty packet-specific body.  The
// handler performs the client-side town/world readiness transition.
bool BuildEnterGameWorldCompleteNotification(PacketBuf& destination) {
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    bool built = candidate->put_header(
                     ENUM_PACKETCLASS_NOTIPACKET,
                     ENUM_NOTIPACKET_ENTER_GAMEWORLD_COMPLETE) == 1;
    if (built) {
        built = FinalizeAndCommit(destination, candidate, 0u);
    }
    delete candidate;
    return built;
}

// CLIENT_IDA_EVIDENCE: HandleRevivalCharacterTimeoutNotification
// @0x00B451B0 spans 36 bytes and calls no Packet_Read* helper.
bool BuildRevivalCharacterTimeoutNotification(PacketBuf& destination) {
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    bool built = candidate->put_header(
                     ENUM_PACKETCLASS_NOTIPACKET,
                     ENUM_NOTIPACKET_REVIVAL_CHARAC_TIMEOUT) == 1;
    if (built) {
        built = FinalizeAndCommit(destination, candidate, 0u);
    }
    delete candidate;
    return built;
}

// CLIENT_IDA_EVIDENCE: registered NOTI4 handler VA 0x00B65400 consumes one
// u8 stamina value and has no conditional or trailing reads.
bool BuildStaminaNotification(PacketBuf& destination,
                              uint8_t stamina_value) {
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_STAMINA) == 1 &&
        candidate->put_byte(static_cast<int>(stamina_value)) == 1;
    if (built) {
        built = FinalizeAndCommit(destination, candidate, 1u);
    }
    delete candidate;
    return built;
}

// CLIENT_IDA_EVIDENCE: registered NOTI5 handler VA 0x00B2D780 consumes u16
// entry_count, branches when it equals 0xffff, otherwise repeats
// {u16 dungeon_index, u8 permission_level} entry_count times and stops.
bool BuildDungeonPermissionNotification(
    PacketBuf& destination,
    const DungeonPermissionEntry* entries,
    size_t entry_count) {
    if (entry_count > kMaximumOrdinaryDungeonPermissionCount ||
        (entry_count != 0u && !entries) ||
        entry_count >
            (MaximumBodySize() - kDungeonPermissionFixedBodySize) /
                kDungeonPermissionEntryBodySize) {
        return false;
    }
    const size_t body_size =
        kDungeonPermissionFixedBodySize +
        entry_count * kDungeonPermissionEntryBodySize;
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_DUNGEON_PERMISSION) == 1 &&
        candidate->put_short(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0u; built && index < entry_count; ++index) {
        built = candidate->put_short(
                    static_cast<int>(entries[index].dungeon_index)) == 1 &&
                candidate->put_byte(
                    static_cast<int>(entries[index].permission_level)) == 1;
    }
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

bool BuildDungeonPermissionSentinelNotification(PacketBuf& destination) {
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_DUNGEON_PERMISSION) == 1 &&
        candidate->put_short(0xffff) == 1;
    if (built) {
        built = FinalizeAndCommit(
            destination, candidate, kDungeonPermissionFixedBodySize);
    }
    delete candidate;
    return built;
}

// CLIENT_IDA_EVIDENCE: registered NOTI12 handler VA 0x00B65600 consumes u8
// message_type; only when it is below 57 it consumes u16 sender_unique_id and
// u8 server_group; only when server_group is below 250 it consumes a u32
// encoded length and payload.  The byte helper accepts payload only below its
// 0x100-byte capacity and the handler has no trailing reads.
bool BuildMessageNotification(PacketBuf& destination,
                              uint8_t message_type,
                              uint16_t sender_unique_id,
                              uint8_t server_group,
                              const char* encoded_text,
                              size_t encoded_text_length) {
    if (message_type > kMaximumMessageType ||
        server_group > kMaximumServerGroup ||
        encoded_text_length > kMaximumEncodedTextLength ||
        (encoded_text_length != 0u && !encoded_text) ||
        encoded_text_length > MaximumBodySize() - kMessageFixedBodySize) {
        return false;
    }
    const size_t body_size = kMessageFixedBodySize + encoded_text_length;
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_MESSAGE) == 1 &&
        candidate->put_byte(static_cast<int>(message_type)) == 1 &&
        candidate->put_short(static_cast<int>(sender_unique_id)) == 1 &&
        candidate->put_byte(static_cast<int>(server_group)) == 1 &&
        candidate->put_int(static_cast<int>(encoded_text_length)) == 1;
    if (built && encoded_text_length != 0u) {
        built = candidate->put_str(
                    encoded_text,
                    static_cast<int>(encoded_text_length)) == 1;
    }
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

bool ParseMonitorGmRequestMidReply(
    const char* source,
    size_t source_size,
    MonitorGmRequestMidReplyView& reply) {
    if (!source || source_size != kMonitorGmRequestMidReplyBytes) {
        return false;
    }

    MonitorGmRequestMidReplyView candidate = {};
    std::memcpy(&candidate.member_database_id,
                source + kMonitorGmRequestMidDatabaseIdOffset,
                sizeof(candidate.member_database_id));
    const char* const encoded_name =
        source + kMonitorGmRequestMidCharacterNameOffset;
    const char* const terminator = static_cast<const char*>(
        std::memchr(encoded_name, 0, kMonitorGmRequestMidCharacterNameBytes));
    if (!terminator) {
        return false;
    }

    const size_t name_length = static_cast<size_t>(terminator - encoded_name);
    if (candidate.member_database_id == -1) {
        candidate.encoded_character_name = 0;
        candidate.encoded_character_name_length = 0u;
    } else {
        if (candidate.member_database_id < 0 || name_length == 0u ||
            name_length > kMaximumGmRequestMidCharacterNameLength) {
            return false;
        }
        candidate.encoded_character_name = encoded_name;
        candidate.encoded_character_name_length = name_length;
    }

    reply = candidate;
    return true;
}

// CLIENT_IDA_EVIDENCE: HandleNotiGmRequestMid @0x00B69D90 reads one signed
// i32 DBID.  It stops when DBID is -1; otherwise it reads exactly one
// length-prefixed encoded character name into a 32-wide-character buffer.
bool BuildGmRequestMidNotification(PacketBuf& destination,
                                   int32_t member_database_id,
                                   const char* encoded_character_name,
                                   size_t encoded_character_name_length) {
    const bool failed_lookup = member_database_id == -1;
    if (member_database_id < -1 ||
        (failed_lookup &&
         (encoded_character_name || encoded_character_name_length != 0u)) ||
        (!failed_lookup &&
         (!encoded_character_name || encoded_character_name_length == 0u ||
          encoded_character_name_length >
              kMaximumGmRequestMidCharacterNameLength))) {
        return false;
    }

    const size_t body_size =
        sizeof(member_database_id) +
        (failed_lookup ? 0u
                       : sizeof(uint32_t) + encoded_character_name_length);
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    bool built =
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_GM_REQUEST_MID) == 1 &&
        candidate->put_int(static_cast<int>(member_database_id)) == 1;
    if (built && !failed_lookup) {
        built = candidate->put_int(
                    static_cast<int>(encoded_character_name_length)) == 1 &&
                candidate->put_str(
                    encoded_character_name,
                    static_cast<int>(encoded_character_name_length)) == 1;
    }
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

}  // namespace client_basic_notification_protocol
