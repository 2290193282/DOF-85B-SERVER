#include "old_game/social/guild/guild_attendance_protocol.h"

#include <stddef.h>
#include <string.h>

#include "common/config.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace {

static_assert(oldsrv::config::kCharacterJobCount == 13,
              "NOTI307 target contract requires exactly 13 job values");
static_assert(oldsrv::config::kCharacterLevelMinimum == 1,
              "NOTI307 target contract requires level minimum 1");
static_assert(oldsrv::config::kCharacterLevelMaximum == 85,
              "NOTI307 target contract requires level maximum 85");

enum GuildAttendanceServiceFrame {
    kServiceHeaderTypeOffset = 0x00,
    kServiceHeaderSizeOffset = 0x02,

    // Inter541/542 guild-service replies use requester first, then the game
    // routing UID.  Inter533 below uses the opposite identity order.
    kGuildReplyRequesterCharacNoOffset = 0x0A,
    kGuildReplyRoutingUidOffset = 0x0E,

    kGuildAttendanceInfoReplyOpcode = 0x1BC7,
    kGuildAttendanceInfoReplySize = 0x2F,
    kGuildAttendanceServiceResultOffset = 0x12,

    kAchieveGuildAttendanceOpcode = 0x1BC8,
    kAchieveGuildAttendanceSize = 0x1A,
    kAchieveValue0Offset = 0x12,
    kAchieveValue1Offset = 0x16,

    kTodayGuildMemberReplySize = 0x3D,
    kTodayRoutingUidOffset = 0x0A,
    kTodayRequesterCharacNoOffset = 0x0E,
    kTodayGuildKeyOffset = 0x12,
    kTodayMemberCharacNoOffset = 0x16,
    kTodayMemberNameOffset = 0x1A,
    kTodayMemberNameStorageBytes = 30,
    kTodayMemberJobOffset = 0x38,
    kTodayMemberGrowTypeOffset = 0x39,
    kTodayMemberLevelOffset = 0x3A,
    kTodayMemberGradeOffset = 0x3B,
    kTodayMemberSexOffset = 0x3C,
};

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), entry_index_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) {
            packet_.set_index(entry_index_);
        }
    }

    void commit() { committed_ = true; }

private:
    PacketBuf& packet_;
    int entry_index_;
    bool committed_;

    PacketCursorRollback(const PacketCursorRollback&);
    PacketCursorRollback& operator=(const PacketCursorRollback&);
};

uint16_t ReadU16(const char* payload, size_t offset) {
    uint16_t value = 0u;
    memcpy(&value, payload + offset, sizeof(value));
    return value;
}

uint32_t ReadU32(const char* payload, size_t offset) {
    uint32_t value = 0u;
    memcpy(&value, payload + offset, sizeof(value));
    return value;
}

bool PutU32(PacketGuard& packet, uint32_t value) {
    static_assert(sizeof(int) == sizeof(uint32_t),
                  "PacketGuard::put_int must remain a 32-bit wire write");
    int wire_value = 0;
    memcpy(&wire_value, &value, sizeof(wire_value));
    return packet.put_int(wire_value) == 1;
}

bool FinalizeAndCommit(PacketGuard& destination,
                       PacketGuard& scratch,
                       int expected_frame_size) {
    if (!destination.get() || !scratch.get() || expected_frame_size <= 0 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.get()->get_index() != expected_frame_size ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.get()->get_len() != expected_frame_size) {
        return false;
    }

    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           destination.get()->get_len() == expected_frame_size;
}

bool ValidateServiceFrame(const char* payload,
                          int payload_size,
                          uint16_t expected_opcode,
                          uint16_t expected_size,
                          uint32_t expected_routing_uid,
                          uint32_t expected_requester_charac_no) {
    return payload && payload_size == static_cast<int>(expected_size) &&
           expected_routing_uid != 0u &&
           expected_requester_charac_no != 0u &&
           ReadU16(payload, kServiceHeaderTypeOffset) == expected_opcode &&
           ReadU16(payload, kServiceHeaderSizeOffset) == expected_size &&
           ReadU32(payload, kGuildReplyRoutingUidOffset) ==
               expected_routing_uid &&
           ReadU32(payload, kGuildReplyRequesterCharacNoOffset) ==
               expected_requester_charac_no;
}

}  // namespace

bool ReadGuildAttendanceRequest(PacketBuf& packet, uint8_t* selector) {
    if (!selector) {
        return false;
    }

    PacketCursorRollback cursor(packet);
    unsigned char local_selector = 0u;
    // DNF12 target IDA: the writers at 0x00B70678 and 0x01C4CBAA each
    // finalize CMD355 immediately after one byte (0 and 1 respectively).
    // These values stay opaque; neither is named as a query or a claim.
    if (packet.get_byte(local_selector) != 1 || local_selector > 1u ||
        !packet.is_business_read_complete()) {
        return false;
    }

    *selector = static_cast<uint8_t>(local_selector);
    cursor.commit();
    return true;
}

bool BuildGuildAttendanceInfoResponse(PacketGuard& destination,
                                      const char* payload,
                                      int payload_size,
                                      uint32_t expected_routing_uid,
                                      uint32_t expected_requester_charac_no) {
    if (!ValidateServiceFrame(payload,
                              payload_size,
                              kGuildAttendanceInfoReplyOpcode,
                              kGuildAttendanceInfoReplySize,
                              expected_routing_uid,
                              expected_requester_charac_no)) {
        return false;
    }

    // The 0828 owner and target CMD355 handler require this exact service
    // projection order; do not reorder these offsets or assign semantics.
    const size_t output_value_offsets[7] = {
        0x13u, 0x17u, 0x2Bu, 0x23u, 0x27u, 0x1Bu, 0x1Fu,
    };

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_GUILD_ATTENDANCE_INFO) != 1 ||
        scratch.put_byte(1) != 1 ||
        scratch.put_byte(static_cast<unsigned char>(
            payload[kGuildAttendanceServiceResultOffset])) != 1) {
        return false;
    }
    for (size_t index = 0u; index < 7u; ++index) {
        if (!PutU32(scratch, ReadU32(payload, output_value_offsets[index]))) {
            return false;
        }
    }

    const int expected_client_frame_size =
        PacketBuf::PACKET_HEADER_SIZE + 1 + 1 + 7 * 4;
    return FinalizeAndCommit(
        destination, scratch, expected_client_frame_size);
}

bool BuildAchieveGuildAttendanceNotification(
    PacketGuard& destination,
    const char* payload,
    int payload_size,
    uint32_t expected_routing_uid,
    uint32_t expected_requester_charac_no) {
    if (!ValidateServiceFrame(payload,
                              payload_size,
                              kAchieveGuildAttendanceOpcode,
                              kAchieveGuildAttendanceSize,
                              expected_routing_uid,
                              expected_requester_charac_no)) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ACHIEVE_GUILD_ATTENDANCE) != 1 ||
        !PutU32(scratch, ReadU32(payload, kAchieveValue0Offset)) ||
        !PutU32(scratch, ReadU32(payload, kAchieveValue1Offset))) {
        return false;
    }

    const int expected_client_frame_size = PacketBuf::PACKET_HEADER_SIZE + 8;
    return FinalizeAndCommit(
        destination, scratch, expected_client_frame_size);
}

bool BuildTodayGuildMemberNotification(
    PacketGuard& destination,
    const char* payload,
    int payload_size,
    uint32_t expected_routing_uid,
    uint32_t expected_requester_charac_no,
    uint32_t expected_guild_key,
    bool* authoritative_self_member) {
    if (!payload || !authoritative_self_member ||
        payload_size != kTodayGuildMemberReplySize ||
        expected_routing_uid == 0u || expected_requester_charac_no == 0u ||
        expected_guild_key == 0u ||
        ReadU16(payload, kServiceHeaderSizeOffset) !=
            kTodayGuildMemberReplySize ||
        ReadU32(payload, kTodayRoutingUidOffset) != expected_routing_uid ||
        ReadU32(payload, kTodayRequesterCharacNoOffset) !=
            expected_requester_charac_no ||
        ReadU32(payload, kTodayGuildKeyOffset) != expected_guild_key) {
        return false;
    }

    // Inter533's producer/router and therefore its authoritative opcode are
    // unresolved.  Validate the proven fixed header size and identities, but
    // do not invent an opcode check.
    const uint32_t member_charac_no =
        ReadU32(payload, kTodayMemberCharacNoOffset);
    const bool local_authoritative_self_member =
        member_charac_no != 0u &&
        member_charac_no == expected_requester_charac_no;

    size_t member_name_length = 0u;
    if (member_charac_no != 0u) {
        const char* const member_name = payload + kTodayMemberNameOffset;
        const void* const terminator =
            memchr(member_name, '\0', kTodayMemberNameStorageBytes);
        if (!terminator) {
            return false;
        }
        member_name_length =
            static_cast<const char*>(terminator) - member_name;
        const unsigned char job = static_cast<unsigned char>(
            payload[kTodayMemberJobOffset]);
        const unsigned char level = static_cast<unsigned char>(
            payload[kTodayMemberLevelOffset]);
        const unsigned char sex = static_cast<unsigned char>(
            payload[kTodayMemberSexOffset]);
        if (member_name_length < 1u || member_name_length > 29u ||
            job >=
                static_cast<unsigned char>(oldsrv::config::kCharacterJobCount) ||
            level <
                static_cast<unsigned char>(
                    oldsrv::config::kCharacterLevelMinimum) ||
            level >
                static_cast<unsigned char>(
                    oldsrv::config::kCharacterLevelMaximum) ||
            sex > 1u) {
            return false;
        }
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_TODAY_GUILD_MEMBER) != 1 ||
        scratch.put_byte(member_charac_no != 0u ? 1 : 0) != 1) {
        return false;
    }

    if (member_charac_no != 0u) {
        if (!PutU32(scratch, static_cast<uint32_t>(member_name_length)) ||
            scratch.put_binary(payload + kTodayMemberNameOffset,
                               static_cast<int>(member_name_length)) != 1 ||
            scratch.put_byte(static_cast<unsigned char>(
                payload[kTodayMemberJobOffset])) != 1 ||
            scratch.put_byte(static_cast<unsigned char>(
                payload[kTodayMemberGrowTypeOffset])) != 1 ||
            scratch.put_byte(static_cast<unsigned char>(
                payload[kTodayMemberLevelOffset])) != 1 ||
            scratch.put_byte(static_cast<unsigned char>(
                payload[kTodayMemberSexOffset])) != 1 ||
            scratch.put_byte(static_cast<unsigned char>(
                payload[kTodayMemberGradeOffset])) != 1) {
            return false;
        }
    }

    const int expected_client_frame_size =
        PacketBuf::PACKET_HEADER_SIZE + 1 +
        (member_charac_no != 0u
             ? static_cast<int>(sizeof(uint32_t) + member_name_length + 5u)
             : 0);
    if (!FinalizeAndCommit(
            destination, scratch, expected_client_frame_size)) {
        return false;
    }

    *authoritative_self_member = local_authoritative_self_member;
    return true;
}
