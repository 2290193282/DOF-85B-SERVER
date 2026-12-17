#include "old_game/progression/career/class_growth_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

#include <memory>
#include <new>

namespace class_growth_protocol {
namespace {

enum {
    kCommonCommandSuccessBodySize = 1,
    kCommonCommandFailureBodySize = 2,
    kHelpLevelUpPayloadBodySize = 16,
    kEventChangeClassNotificationBodySize = 8,
    kHelpGrowthNotificationBodySize = 8,
};

static_assert(ENUM_CMDPACKET_HELP_LEVEL_UP == 823,
              "help-level-up command id changed");
static_assert(ENUM_CMDPACKET_EVENT_CHANGE_CLASS == 864,
              "event-change-class command id changed");
static_assert(ENUM_NOTIPACKET_EVENT_CHANGE_CLASS == 848,
              "event-change-class notification id changed");
static_assert(ENUM_NOTIPACKET_HELP_GROWTH == 849,
              "help-growth notification id changed");

static_assert(sizeof(HelpLevelUpResponsePayload) ==
                  kHelpLevelUpPayloadBodySize,
              "CMD823 response payload must retain its clean-client size");
static_assert(sizeof(EventChangeClassNotificationPayload) ==
                  kEventChangeClassNotificationBodySize,
              "NOTI848 payload must retain its clean-client size");
static_assert(sizeof(HelpGrowthNotificationPayload) ==
                  kHelpGrowthNotificationBodySize,
              "NOTI849 payload must retain its clean-client size");

bool FinalizeAndCommit(PacketGuard& destination,
                       PacketGuard& candidate,
                       int expected_body_size) {
    if (!destination.get() || !candidate.get() || expected_body_size < 0 ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.get_index() !=
            PacketBuf::PACKET_HEADER_SIZE + expected_body_size ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.finalize(true) == 0 || !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*candidate.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool BuildCommonCommandResponse(PacketGuard& destination,
                                int command_id,
                                bool success,
                                uint8_t error_code) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(ENUM_PACKETCLASS_CMDPACKET, command_id) != 1 ||
        candidate.put_byte(success ? 1 : 0) != 1 ||
        (!success && candidate.put_byte(static_cast<int>(error_code)) != 1)) {
        return false;
    }
    return FinalizeAndCommit(
        destination,
        candidate,
        success ? kCommonCommandSuccessBodySize
                : kCommonCommandFailureBodySize);
}

bool PutOpaqueBytes(PacketGuard& candidate,
                    const uint8_t* bytes,
                    int byte_count) {
    return bytes != 0 && byte_count > 0 &&
           candidate.put_binary(
               reinterpret_cast<const char*>(bytes), byte_count) == 1;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: Client_SendHelpLevelUpCommand @0x00D35BF0 begins
// CMD823 and immediately finalizes the request without packet-specific bytes.
bool ReadHelpLevelUpRequest(PacketBuf& source) {
    return source.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           source.is_business_read_complete();
}

// CLIENT_IDA_EVIDENCE: Client_SendEventChangeClassCommand @0x00936F00
// begins CMD864 and immediately finalizes the request when its send gate opens.
bool ReadEventChangeClassRequest(PacketBuf& source) {
    return source.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           source.is_business_read_complete();
}

// CLIENT_IDA_EVIDENCE: Client_HandleHelpLevelUpCommandResponse @0x00954A10
// reads exactly sixteen bytes after the common success flag.  Reads at
// 0x0095436D and 0x00954376 prove the known byte and signed-dword members.
bool BuildHelpLevelUpSuccessResponse(
    PacketGuard& destination,
    const HelpLevelUpResponsePayload& response) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(
            ENUM_PACKETCLASS_CMDPACKET,
            ENUM_CMDPACKET_HELP_LEVEL_UP) != 1 ||
        candidate.put_byte(1) != 1 ||
        candidate.put_int(static_cast<int>(response.opaque_word_0)) != 1 ||
        candidate.put_int(static_cast<int>(response.opaque_word_1)) != 1 ||
        candidate.put_byte(static_cast<int>(response.help_available)) != 1 ||
        !PutOpaqueBytes(
            candidate,
            response.opaque_padding,
            kHelpLevelUpOpaquePaddingSize) ||
        candidate.put_int(response.help_value) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination,
        candidate,
        kCommonCommandSuccessBodySize + kHelpLevelUpPayloadBodySize);
}

bool BuildHelpLevelUpFailureResponse(
    PacketGuard& destination,
    uint8_t error_code) {
    return BuildCommonCommandResponse(
        destination, ENUM_CMDPACKET_HELP_LEVEL_UP, false, error_code);
}

// CLIENT_IDA_EVIDENCE: CMD864 registers IgnoreRegisteredPacketTombstone at
// 0x0198F4D0.  The callback is a single RET and consumes no packet-specific
// success tail.
bool BuildEventChangeClassSuccessResponse(PacketGuard& destination) {
    return BuildCommonCommandResponse(
        destination, ENUM_CMDPACKET_EVENT_CHANGE_CLASS, true, 0u);
}

bool BuildEventChangeClassFailureResponse(
    PacketGuard& destination,
    uint8_t error_code) {
    return BuildCommonCommandResponse(
        destination, ENUM_CMDPACKET_EVENT_CHANGE_CLASS, false, error_code);
}

// CLIENT_IDA_EVIDENCE: Client_HandleEventChangeClassNotification @0x00937880
// copies exactly eight bytes; its consumer reads u32 +0 and signed i32 +4.
bool BuildEventChangeClassNotification(
    PacketGuard& destination,
    const EventChangeClassNotificationPayload& notification) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_EVENT_CHANGE_CLASS) != 1 ||
        candidate.put_int(static_cast<int>(notification.state_code)) != 1 ||
        candidate.put_int(notification.display_value) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination, candidate, kEventChangeClassNotificationBodySize);
}

// CLIENT_IDA_EVIDENCE: Client_HandleHelpGrowthNotification @0x00953980
// copies exactly eight bytes.  The consumer at 0x00953740 reads u8 +0 and
// signed i32 +4; the intervening three bytes remain deliberately opaque.
bool BuildHelpGrowthNotification(
    PacketGuard& destination,
    const HelpGrowthNotificationPayload& notification) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_HELP_GROWTH) != 1 ||
        candidate.put_byte(static_cast<int>(notification.enabled)) != 1 ||
        !PutOpaqueBytes(
            candidate,
            notification.opaque_padding,
            kHelpGrowthOpaquePaddingSize) ||
        candidate.put_int(notification.growth_value) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination, candidate, kHelpGrowthNotificationBodySize);
}

}  // namespace class_growth_protocol
