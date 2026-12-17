#include "old_game/social/guild/guild_war_protocol.h"

#include <stddef.h>
#include <string.h>

#include <memory>
#include <new>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace guild_war_protocol {
namespace {

enum GuildWarServiceWire {
    kServicePacketType = 0x0414,
    kServicePacketSize = 0x015C,
    kServiceHeaderTypeOffset = 0x00,
    kServiceHeaderSizeOffset = 0x02,
    kServiceUidOffset = 0x0A,
    kServiceCharacNoOffset = 0x0E,
    kServiceRankRecordsOffset = 0x12,
    kServiceRankRecordSize = 33,
    kServiceRankValue0Offset = 0,
    kServiceRankValue4Offset = 4,
    kServiceRankValue8Offset = 8,
    kServiceRankNameOffset = 10,
    kGuildWarInfoFailureBodySize = 2,
    kGuildWarNotificationBodySize = 1,
    kGuildWarInfoSuccessPrefixSize = 2,
    kGuildWarRankFixedClientBytes = 14,
};

static_assert(ENUM_CMDPACKET_GUILD_WAR_INFO == 109,
              "guild-war-info command id changed");
static_assert(ENUM_NOTIPACKET_GUILD_WAR_END == 109,
              "guild-war-end notification id changed");
static_assert(ENUM_NOTIPACKET_GUILD_WAR_RESULT == 110,
              "guild-war-result notification id changed");
static_assert(kServiceRankRecordsOffset +
                      kGuildWarRankMaximum * kServiceRankRecordSize ==
                  kServicePacketSize,
              "guild-war service frame offsets changed");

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
                       PacketGuard& candidate,
                       int expected_body_size) {
    if (!destination.get() || !candidate.get() || expected_body_size < 0 ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.get_index() !=
            PacketBuf::PACKET_HEADER_SIZE + expected_body_size ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.finalize(true) == 0 || !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.get_len() !=
            PacketBuf::PACKET_HEADER_SIZE + expected_body_size) {
        return false;
    }

    destination.get()->copy(*candidate.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           destination.get_len() ==
               PacketBuf::PACKET_HEADER_SIZE + expected_body_size;
}

bool GetBoundedNameLength(const char* name,
                          size_t capacity,
                          uint8_t* length) {
    if (!name || !length || capacity == 0u) {
        return false;
    }
    const void* const terminator = memchr(name, 0, capacity);
    if (!terminator) {
        return false;
    }
    const size_t name_length =
        static_cast<const char*>(terminator) - name;
    if (name_length >= capacity || name_length > UINT8_MAX) {
        return false;
    }
    *length = static_cast<uint8_t>(name_length);
    return true;
}

bool ValidateServiceFrame(const char* payload,
                          int payload_size,
                          uint32_t expected_uid,
                          uint32_t expected_charac_no) {
    return payload && payload_size == kServicePacketSize &&
           expected_uid != 0u && expected_charac_no != 0u &&
           ReadU16(payload, kServiceHeaderTypeOffset) == kServicePacketType &&
           ReadU16(payload, kServiceHeaderSizeOffset) == kServicePacketSize &&
           ReadU32(payload, kServiceUidOffset) == expected_uid &&
           ReadU32(payload, kServiceCharacNoOffset) == expected_charac_no;
}

}  // namespace

bool ReadGuildWarInfoRequest(PacketBuf& packet) {
    // CLIENT_IDA_EVIDENCE: Client_SendGuildWarInfoCommand @0x012C99D0
    // begins CMD109 at 0x012C99FE and finalizes at 0x012C9A03 without a
    // packet-specific write.
    return packet.is_business_read_complete();
}

bool BuildGuildWarInfoFailure(PacketGuard& destination, uint8_t error_code) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(ENUM_PACKETCLASS_CMDPACKET,
                             ENUM_CMDPACKET_GUILD_WAR_INFO) != 1 ||
        candidate.put_byte(0) != 1 || candidate.put_byte(error_code) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination, candidate, kGuildWarInfoFailureBodySize);
}

bool BuildGuildWarInfoResponse(PacketGuard& destination,
                               const char* service_payload,
                               int service_payload_size,
                               uint32_t expected_uid,
                               uint32_t expected_charac_no) {
    if (!ValidateServiceFrame(service_payload,
                              service_payload_size,
                              expected_uid,
                              expected_charac_no)) {
        return false;
    }

    uint8_t record_count = 0u;
    for (size_t index = 0u; index < kGuildWarRankMaximum; ++index) {
        const size_t record_offset =
            kServiceRankRecordsOffset + index * kServiceRankRecordSize;
        if (ReadU32(service_payload,
                    record_offset + kServiceRankValue0Offset) != 0u) {
            ++record_count;
        }
    }

    // Preserve the official 0828 owner: it counts non-zero +0x00 values over
    // all ten service rows, then serializes the first record_count rows rather
    // than compacting sparse rows.
    uint8_t name_lengths[kGuildWarRankMaximum] = {};
    size_t body_size = kGuildWarInfoSuccessPrefixSize;
    for (size_t index = 0u; index < record_count; ++index) {
        const size_t record_offset =
            kServiceRankRecordsOffset + index * kServiceRankRecordSize;
        if (!GetBoundedNameLength(
                service_payload + record_offset + kServiceRankNameOffset,
                kGuildWarRankNameStorageBytes,
                &name_lengths[index])) {
            return false;
        }
        body_size += kGuildWarRankFixedClientBytes + name_lengths[index];
    }
    if (body_size > static_cast<size_t>(
                        PacketBuf::PACKET_BUFFER_LIMIT -
                        PacketBuf::PACKET_HEADER_SIZE)) {
        return false;
    }

    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }
    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(ENUM_PACKETCLASS_CMDPACKET,
                             ENUM_CMDPACKET_GUILD_WAR_INFO) != 1 ||
        candidate.put_byte(1) != 1 ||
        candidate.put_byte(record_count) != 1) {
        return false;
    }

    for (size_t index = 0u; index < record_count; ++index) {
        const size_t record_offset =
            kServiceRankRecordsOffset + index * kServiceRankRecordSize;
        const char* const name =
            service_payload + record_offset + kServiceRankNameOffset;
        if (!PutU32(candidate,
                    ReadU32(service_payload,
                            record_offset + kServiceRankValue0Offset)) ||
            !PutU32(candidate,
                    ReadU32(service_payload,
                            record_offset + kServiceRankValue4Offset)) ||
            candidate.put_short(static_cast<int>(ReadU16(
                service_payload,
                record_offset + kServiceRankValue8Offset))) != 1 ||
            candidate.put_int(static_cast<int>(name_lengths[index])) != 1 ||
            candidate.put_str(name, name_lengths[index]) != 1) {
            return false;
        }
    }

    return FinalizeAndCommit(
        destination, candidate, static_cast<int>(body_size));
}

bool BuildGuildWarEndNotification(PacketGuard& destination,
                                  uint8_t end_phase) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             ENUM_NOTIPACKET_GUILD_WAR_END) != 1 ||
        candidate.put_byte(end_phase) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination, candidate, kGuildWarNotificationBodySize);
}

bool BuildGuildWarResultNotification(PacketGuard& destination,
                                     int8_t point_change) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             ENUM_NOTIPACKET_GUILD_WAR_RESULT) != 1 ||
        candidate.put_byte(static_cast<uint8_t>(point_change)) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination, candidate, kGuildWarNotificationBodySize);
}

}  // namespace guild_war_protocol
