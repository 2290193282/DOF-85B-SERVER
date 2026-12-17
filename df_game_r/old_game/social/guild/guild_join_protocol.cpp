#include "old_game/social/guild/guild_join_protocol.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#include "common/config.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/db/character/character_return_payloads.h"
#include "old_data/db/legacy_dispatch/db_final_refill_exact27.h"

namespace oldsrv {
namespace guild_join_protocol {
namespace {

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

bool FinalizeAndCommit(PacketGuard& destination, PacketGuard& scratch) {
    if (!destination.get() || !scratch.get() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool ReadLengthPrefixedBytes(PacketBuf& packet,
                             char* destination,
                             size_t destination_capacity,
                             uint32_t minimum_length,
                             uint32_t maximum_length,
                             uint32_t* output_length) {
    if (!destination || !output_length || destination_capacity == 0u ||
        maximum_length >
            static_cast<uint32_t>(kClientLengthPrefixedStringMaximumBytes)) {
        return false;
    }

    unsigned int encoded_length = 0u;
    if (packet.get_int(encoded_length) != 1 ||
        encoded_length < minimum_length || encoded_length > maximum_length ||
        encoded_length >= destination_capacity || encoded_length > INT_MAX) {
        return false;
    }

    char local[kGuildNameMaximumBytes + kJoinMemoMaximumBytes + 2];
    if (encoded_length >= sizeof(local) ||
        (encoded_length != 0u &&
         packet.get_binary(local, static_cast<int>(encoded_length)) != 1) ||
        (encoded_length != 0u &&
         memchr(local, '\0', static_cast<size_t>(encoded_length)) != 0)) {
        return false;
    }

    if (encoded_length != 0u) {
        memcpy(destination, local, encoded_length);
    }
    destination[encoded_length] = '\0';
    *output_length = static_cast<uint32_t>(encoded_length);
    return true;
}

bool GetBoundedCStringLength(const char* text,
                             size_t storage_capacity,
                             size_t minimum_length,
                             size_t maximum_length,
                             size_t* output_length) {
    if (!text || !output_length || storage_capacity == 0u ||
        minimum_length > maximum_length ||
        maximum_length >
            static_cast<size_t>(kClientLengthPrefixedStringMaximumBytes)) {
        return false;
    }

    const void* const terminator = memchr(text, '\0', storage_capacity);
    if (!terminator) {
        return false;
    }
    const size_t length = static_cast<const char*>(terminator) - text;
    if (length < minimum_length || length > maximum_length ||
        length > static_cast<size_t>(INT_MAX)) {
        return false;
    }

    *output_length = length;
    return true;
}

bool PutLengthPrefixedBytes(PacketGuard& packet,
                            const char* text,
                            size_t length) {
    return text && length <= static_cast<size_t>(INT_MAX) &&
           length <=
               static_cast<size_t>(
                   kClientLengthPrefixedStringMaximumBytes) &&
           packet.put_int(static_cast<int>(length)) == 1 &&
           (length == 0u ||
            packet.put_binary(text, static_cast<int>(length)) == 1);
}

bool PutCommandFailure(PacketGuard& packet,
                       int command,
                       int error_code) {
    return error_code > 0 && error_code <= UCHAR_MAX &&
           packet.put_header(ENUM_PACKETCLASS_CMDPACKET, command) == 1 &&
           packet.put_byte(0) == 1 && packet.put_byte(error_code) == 1;
}

bool PutCommandSuccessHeader(PacketGuard& packet, int command) {
    return packet.put_header(ENUM_PACKETCLASS_CMDPACKET, command) == 1 &&
           packet.put_byte(1) == 1;
}

bool IsNonNegativeGuildSummary(int32_t guild_level, int32_t member_count) {
    return guild_level >= 0 && member_count >= 0;
}

bool AddPacketSize(size_t addition, size_t* packet_size) {
    if (!packet_size || addition > static_cast<size_t>(SIZE_MAX) - *packet_size) {
        return false;
    }
    *packet_size += addition;
    return *packet_size <=
           static_cast<size_t>(PacketBuf::PACKET_BUFFER_LIMIT);
}

}  // namespace

bool ReadCheckJoinGuildRequest(PacketBuf& packet,
                               char* guild_name,
                               size_t guild_name_capacity,
                               uint32_t* guild_name_length) {
    if (!guild_name || !guild_name_length ||
        guild_name_capacity <=
            static_cast<size_t>(kGuildNameMaximumBytes)) {
        return false;
    }

    PacketCursorRollback cursor(packet);
    char local_guild_name[kGuildNameMaximumBytes + 1] = {0};
    uint32_t local_length = 0u;
    if (!ReadLengthPrefixedBytes(
            packet,
            local_guild_name,
            sizeof(local_guild_name),
            kGuildNameMinimumBytes,
            kGuildNameMaximumBytes,
            &local_length) ||
        !packet.is_business_read_complete()) {
        return false;
    }

    memcpy(guild_name, local_guild_name, local_length + 1u);
    *guild_name_length = local_length;
    cursor.commit();
    return true;
}

bool ReadRequestJoinGuildRequest(PacketBuf& packet,
                                 char* guild_name,
                                 size_t guild_name_capacity,
                                 uint32_t* guild_name_length,
                                 char* memo,
                                 size_t memo_capacity,
                                 uint32_t* memo_length) {
    if (!guild_name || !guild_name_length || !memo || !memo_length ||
        guild_name_capacity <=
            static_cast<size_t>(kGuildNameMaximumBytes) ||
        memo_capacity <= static_cast<size_t>(kJoinMemoMaximumBytes)) {
        return false;
    }

    PacketCursorRollback cursor(packet);
    char local_guild_name[kGuildNameMaximumBytes + 1] = {0};
    char local_memo[kJoinMemoMaximumBytes + 1] = {0};
    uint32_t local_guild_length = 0u;
    uint32_t local_memo_length = 0u;
    if (!ReadLengthPrefixedBytes(
            packet,
            local_guild_name,
            sizeof(local_guild_name),
            kGuildNameMinimumBytes,
            kGuildNameMaximumBytes,
            &local_guild_length) ||
        !ReadLengthPrefixedBytes(packet,
                                 local_memo,
                                 sizeof(local_memo),
                                 0u,
                                 kJoinMemoMaximumBytes,
                                 &local_memo_length) ||
        !packet.is_business_read_complete()) {
        return false;
    }

    memcpy(guild_name, local_guild_name, local_guild_length + 1u);
    memcpy(memo, local_memo, local_memo_length + 1u);
    *guild_name_length = local_guild_length;
    *memo_length = local_memo_length;
    cursor.commit();
    return true;
}

bool ReadApproveJoinGuildRequest(PacketBuf& packet,
                                 uint32_t* applicant_charac_no) {
    if (!applicant_charac_no) {
        return false;
    }

    PacketCursorRollback cursor(packet);
    unsigned int local_applicant_charac_no = 0u;
    if (packet.get_int(local_applicant_charac_no) != 1 ||
        local_applicant_charac_no == 0u ||
        !packet.is_business_read_complete()) {
        return false;
    }

    *applicant_charac_no =
        static_cast<uint32_t>(local_applicant_charac_no);
    cursor.commit();
    return true;
}

bool ReadGuildJoinListRequest(PacketBuf& packet) {
    PacketCursorRollback cursor(packet);
    if (!packet.is_business_read_complete()) {
        return false;
    }
    cursor.commit();
    return true;
}

bool BuildCheckJoinGuildResponse(PacketGuard& destination,
                                 const char* payload,
                                 int payload_size) {
    if (!payload ||
        payload_size !=
            static_cast<int>(sizeof(SIG_CHECK_JOIN_GUILD_DB_REPLY))) {
        return false;
    }

    const SIG_CHECK_JOIN_GUILD_DB_REPLY& reply =
        *reinterpret_cast<const SIG_CHECK_JOIN_GUILD_DB_REPLY*>(payload);
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get()) {
        return false;
    }
    if (reply.result != 0) {
        if (!PutCommandFailure(
                scratch, ENUM_CMDPACKET_CHECK_JOIN_GUILD, reply.result)) {
            return false;
        }
        return FinalizeAndCommit(destination, scratch);
    }

    size_t guild_name_length = 0u;
    size_t master_name_length = 0u;
    if (!GetBoundedCStringLength(reply.guild_name,
                                 sizeof(reply.guild_name),
                                 kGuildNameMinimumBytes,
                                 kGuildNameMaximumBytes,
                                 &guild_name_length) ||
        !GetBoundedCStringLength(reply.master_name,
                                 sizeof(reply.master_name),
                                 1u,
                                 kCharacterNameMaximumBytes,
                                 &master_name_length) ||
        !IsNonNegativeGuildSummary(reply.guild_level, reply.member_count) ||
        !PutCommandSuccessHeader(scratch,
                                 ENUM_CMDPACKET_CHECK_JOIN_GUILD) ||
        !PutLengthPrefixedBytes(
            scratch, reply.guild_name, guild_name_length) ||
        !PutLengthPrefixedBytes(
            scratch, reply.master_name, master_name_length) ||
        scratch.put_int(reply.guild_level) != 1 ||
        scratch.put_int(reply.member_count) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

bool BuildRequestJoinGuildResponse(PacketGuard& destination,
                                   const char* payload,
                                   int payload_size) {
    if (!payload ||
        payload_size !=
            static_cast<int>(sizeof(SIG_REQUEST_JOIN_GUILD_DB_REPLY))) {
        return false;
    }

    const SIG_REQUEST_JOIN_GUILD_DB_REPLY& reply =
        *reinterpret_cast<const SIG_REQUEST_JOIN_GUILD_DB_REPLY*>(payload);
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get()) {
        return false;
    }
    if (reply.result != 0) {
        if (!PutCommandFailure(
                scratch, ENUM_CMDPACKET_REQUEST_JOIN_GUILD, reply.result)) {
            return false;
        }
        return FinalizeAndCommit(destination, scratch);
    }

    size_t guild_name_length = 0u;
    size_t master_name_length = 0u;
    if (!GetBoundedCStringLength(reply.guild_name,
                                 sizeof(reply.guild_name),
                                 kGuildNameMinimumBytes,
                                 kGuildNameMaximumBytes,
                                 &guild_name_length) ||
        !GetBoundedCStringLength(reply.master_name,
                                 sizeof(reply.master_name),
                                 1u,
                                 kCharacterNameMaximumBytes,
                                 &master_name_length) ||
        !IsNonNegativeGuildSummary(reply.guild_level, reply.member_count) ||
        !PutCommandSuccessHeader(scratch,
                                 ENUM_CMDPACKET_REQUEST_JOIN_GUILD) ||
        scratch.put_int(static_cast<int>(reply.guild_id)) != 1 ||
        !PutLengthPrefixedBytes(
            scratch, reply.guild_name, guild_name_length) ||
        !PutLengthPrefixedBytes(
            scratch, reply.master_name, master_name_length) ||
        scratch.put_int(reply.guild_level) != 1 ||
        scratch.put_int(reply.member_count) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

bool BuildApproveJoinGuildResponse(PacketGuard& destination,
                                   const char* payload,
                                   int payload_size,
                                   uint32_t expected_approver_charac_no) {
    if (!payload || expected_approver_charac_no == 0u ||
        payload_size !=
            static_cast<int>(sizeof(Packet_Approve_Join_Guild_Reply))) {
        return false;
    }

    const Packet_Approve_Join_Guild_Reply& reply =
        *reinterpret_cast<const Packet_Approve_Join_Guild_Reply*>(payload);
    if (reply.approver_charac_no != expected_approver_charac_no ||
        reply.applicant_charac_no == 0u || reply.result_code > UCHAR_MAX) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get()) {
        return false;
    }
    if (reply.result_code == 0u) {
        if (!PutCommandSuccessHeader(scratch,
                                     ENUM_CMDPACKET_APPROVE_JOIN_GUILD)) {
            return false;
        }
    } else if (!PutCommandFailure(
                   scratch,
                   ENUM_CMDPACKET_APPROVE_JOIN_GUILD,
                   static_cast<int>(reply.result_code))) {
        return false;
    }
    if (scratch.put_int(static_cast<int>(reply.applicant_charac_no)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

bool BuildGuildJoinListResponse(PacketGuard& destination,
                                const char* payload,
                                int payload_size) {
    if (!payload ||
        payload_size != static_cast<int>(sizeof(SIG_GUILD_JOIN_LIST))) {
        return false;
    }

    const SIG_GUILD_JOIN_LIST& reply =
        *reinterpret_cast<const SIG_GUILD_JOIN_LIST*>(payload);
    if (reply.count > static_cast<uint32_t>(kJoinRequestMaximumCount)) {
        return false;
    }

    size_t character_name_lengths[kJoinRequestMaximumCount] = {0u};
    size_t memo_lengths[kJoinRequestMaximumCount] = {0u};
    size_t packet_size = sizeof(SC_Header) + 1u + sizeof(uint32_t);
    for (uint32_t index = 0u; index < reply.count; ++index) {
        const SIG_GUILD_JOIN_LIST_ENTRY& entry = reply.entries[index];
        const unsigned char job = static_cast<unsigned char>(entry.job);
        const unsigned char level = static_cast<unsigned char>(entry.level);
        const unsigned char sex = static_cast<unsigned char>(entry.sex);
        if (entry.charac_no == 0u ||
            job >= static_cast<unsigned char>(config::kCharacterJobCount) ||
            level < static_cast<unsigned char>(config::kCharacterLevelMinimum) ||
            level > static_cast<unsigned char>(config::kCharacterLevelMaximum) ||
            sex > 1u || entry.elapsed_seconds < 0 ||
            !GetBoundedCStringLength(entry.charac_name,
                                     sizeof(entry.charac_name),
                                     1u,
                                     kCharacterNameMaximumBytes,
                                     &character_name_lengths[index]) ||
            !GetBoundedCStringLength(entry.memo,
                                     sizeof(entry.memo),
                                     0u,
                                     kJoinMemoMaximumBytes,
                                     &memo_lengths[index]) ||
            !AddPacketSize(20u + character_name_lengths[index] +
                               memo_lengths[index],
                           &packet_size)) {
            return false;
        }
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        !PutCommandSuccessHeader(scratch,
                                 ENUM_CMDPACKET_GUILD_JOIN_LIST) ||
        scratch.put_int(static_cast<int>(reply.count)) != 1) {
        return false;
    }
    for (uint32_t index = 0u; index < reply.count; ++index) {
        const SIG_GUILD_JOIN_LIST_ENTRY& entry = reply.entries[index];
        if (scratch.put_int(static_cast<int>(entry.charac_no)) != 1 ||
            !PutLengthPrefixedBytes(
                scratch, entry.charac_name, character_name_lengths[index]) ||
            scratch.put_byte(
                static_cast<unsigned char>(entry.job)) != 1 ||
            scratch.put_byte(
                static_cast<unsigned char>(entry.grow_type)) != 1 ||
            scratch.put_byte(
                static_cast<unsigned char>(entry.level)) != 1 ||
            scratch.put_byte(static_cast<unsigned char>(entry.sex)) != 1 ||
            !PutLengthPrefixedBytes(
                scratch, entry.memo, memo_lengths[index]) ||
            scratch.put_int(entry.elapsed_seconds) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

bool BuildJoinGuildInfoNotification(PacketGuard& destination,
                                    const char* payload,
                                    int payload_size) {
    if (!payload ||
        payload_size != static_cast<int>(sizeof(SIG_JOIN_GUILD_INFO))) {
        return false;
    }

    const SIG_JOIN_GUILD_INFO& reply =
        *reinterpret_cast<const SIG_JOIN_GUILD_INFO*>(payload);
    if (reply.found > 1u) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_JOIN_GUILD_INFO) != 1 ||
        scratch.put_byte(static_cast<int>(reply.found)) != 1) {
        return false;
    }
    if (reply.found == 0u) {
        return FinalizeAndCommit(destination, scratch);
    }

    size_t guild_name_length = 0u;
    size_t master_name_length = 0u;
    if (!GetBoundedCStringLength(reply.guild_name,
                                 sizeof(reply.guild_name),
                                 kGuildNameMinimumBytes,
                                 kGuildNameMaximumBytes,
                                 &guild_name_length) ||
        !GetBoundedCStringLength(reply.master_name,
                                 sizeof(reply.master_name),
                                 1u,
                                 kCharacterNameMaximumBytes,
                                 &master_name_length) ||
        !IsNonNegativeGuildSummary(reply.guild_level, reply.member_count) ||
        scratch.put_int(static_cast<int>(reply.guild_id)) != 1 ||
        !PutLengthPrefixedBytes(
            scratch, reply.guild_name, guild_name_length) ||
        !PutLengthPrefixedBytes(
            scratch, reply.master_name, master_name_length) ||
        scratch.put_int(reply.guild_level) != 1 ||
        scratch.put_int(reply.member_count) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

bool BuildRequestGuildEnterFailureResponse(PacketGuard& destination,
                                           uint8_t error_code) {
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        !PutCommandFailure(scratch,
                           ENUM_CMDPACKET_REQUEST_GUILD_ENTER,
                           static_cast<int>(error_code))) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

bool BuildRequestGuildEnterSuccessResponse(PacketGuard& destination,
                                           uint16_t display_selector,
                                           int32_t context_value,
                                           const char* guild_name,
                                           size_t guild_name_length) {
    if (!guild_name ||
        guild_name_length <
            static_cast<size_t>(kGuildNameMinimumBytes) ||
        guild_name_length >
            static_cast<size_t>(kGuildNameMaximumBytes) ||
        memchr(guild_name, '\0', guild_name_length) != 0) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        !PutCommandSuccessHeader(scratch,
                                 ENUM_CMDPACKET_REQUEST_GUILD_ENTER) ||
        scratch.put_short(static_cast<int>(display_selector)) != 1 ||
        scratch.put_int(static_cast<int>(context_value)) != 1 ||
        !PutLengthPrefixedBytes(scratch, guild_name, guild_name_length)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

bool BuildGuildJoinToUserNotification(PacketGuard& destination,
                                      bool show_join_explanation) {
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_GUILD_JOIN_TO_USER) != 1 ||
        scratch.put_byte(show_join_explanation ? 1 : 0) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

bool BuildBeginnerGuildJoinRejectNotification(PacketGuard& destination) {
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_BEGINNER_GUILD_JOIN) != 1 ||
        scratch.put_int(4) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace guild_join_protocol
}  // namespace oldsrv
