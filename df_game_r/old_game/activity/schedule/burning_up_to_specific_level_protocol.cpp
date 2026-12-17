#include "old_game/activity/schedule/burning_up_to_specific_level_protocol.h"

#include "infra/log/format/trace.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/security/policy/packet_dispatcher_guard.h"

#include <cstring>

namespace burning_up_to_specific_level {
namespace {

static_assert(ENUM_CMDPACKET_BURNING_UP_TO_SPECIFIC_LEVEL == 936,
              "Burning Up command id changed");
static_assert(ENUM_NOTIPACKET_BURNING_UP_TO_SPECIFIC_LEVEL == 919,
              "Burning Up notification id changed");
static_assert(sizeof(CommandRequest) == kCommandRequestBodySize,
              "CMD936 request body must remain 20 bytes");
static_assert(sizeof(CommandSuccessResponse) == kCommandSuccessBodySize,
              "CMD936 success body must remain 8 bytes");
static_assert(sizeof(Notification) == kNotificationBodySize,
              "NOTI919 body must remain 12 bytes");

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), entry_index_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) packet_.set_index(entry_index_);
    }

    void Commit() { committed_ = true; }

private:
    PacketBuf& packet_;
    int entry_index_;
    bool committed_;

    PacketCursorRollback(const PacketCursorRollback&);
    PacketCursorRollback& operator=(const PacketCursorRollback&);
};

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

}  // namespace

bool ReadCommandRequest(PacketBuf& packet, CommandRequest* request) {
    if (!request) return false;

    PacketCursorRollback rollback(packet);
    CommandRequest decoded;
    std::memset(&decoded, 0, sizeof(decoded));
    int trigger_marker = 0;
    if (packet.get_binary(
            reinterpret_cast<char*>(decoded.opaque_prefix),
            sizeof(decoded.opaque_prefix)) != 1 ||
        packet.get_int(trigger_marker) != 1 ||
        !packet.is_business_read_complete() || trigger_marker != 1) {
        return false;
    }

    decoded.trigger_marker = static_cast<uint32_t>(trigger_marker);
    rollback.Commit();
    *request = decoded;
    return true;
}

bool BuildCommandSuccessResponse(
    PacketGuard& destination,
    const CommandSuccessResponse& response) {
    PacketBuf candidate_storage;
    PacketGuard candidate(&candidate_storage);
    if (!candidate.get() ||
        candidate.put_header(
            ENUM_PACKETCLASS_CMDPACKET,
            ENUM_CMDPACKET_BURNING_UP_TO_SPECIFIC_LEVEL) != 1 ||
        // The common CMD success discriminator precedes the packet-specific
        // eight-byte body consumed by the target callback.
        candidate.put_byte(1) != 1 ||
        candidate.put_binary(
            reinterpret_cast<const char*>(response.opaque_body),
            kCommandSuccessBodySize) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination, candidate, 1 + kCommandSuccessBodySize);
}

bool BuildNotification(PacketGuard& destination,
                       const Notification& notification) {
    PacketBuf candidate_storage;
    PacketGuard candidate(&candidate_storage);
    if (!candidate.get() ||
        candidate.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_BURNING_UP_TO_SPECIFIC_LEVEL) != 1 ||
        candidate.put_binary(
            reinterpret_cast<const char*>(&notification),
            kNotificationBodySize) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination, candidate, kNotificationBodySize);
}

}  // namespace burning_up_to_specific_level

Dispatcher_BurningUpToSpecificLevel::
    Dispatcher_BurningUpToSpecificLevel() {}
Dispatcher_BurningUpToSpecificLevel::
    ~Dispatcher_BurningUpToSpecificLevel() {}

int Dispatcher_BurningUpToSpecificLevel::dispatch_sig(
    CUser* user,
    PacketBuf& packet) {
    (void)user;
    burning_up_to_specific_level::CommandRequest request;
    if (!burning_up_to_specific_level::ReadCommandRequest(packet, &request)) {
        return LineFunc(
            __LINE__,
            "virtual int Dispatcher_BurningUpToSpecificLevel::dispatch_sig(CUser*, PacketBuf&)",
            0, 0);
    }

    // The target PVF activity and item set expired before this client build,
    // and no durable claim/reward transaction exists in the restored server.
    // A valid request is therefore consumed and rejected without a fabricated
    // success response, notification, item delivery or level mutation.
    LogManager::logFormat(
        1, "burning_up_to_specific_level_protocol.cpp",
        "Dispatcher_BurningUpToSpecificLevel::dispatch_sig", __LINE__,
        "burning_up_to_specific_level opcode=%u request_bytes=%u "
        "outcome=retired_event_owner_unavailable response=none mutation=none",
        static_cast<unsigned int>(
            ENUM_CMDPACKET_BURNING_UP_TO_SPECIFIC_LEVEL),
        static_cast<unsigned int>(
            burning_up_to_specific_level::kCommandRequestBodySize));
    return 0;
}

int Dispatcher_BurningUpToSpecificLevel::read(
    PacketBuf& packet,
    MSG_BASE& message) {
    (void)message;
    burning_up_to_specific_level::CommandRequest request;
    return burning_up_to_specific_level::ReadCommandRequest(packet, &request)
               ? 0
               : 1;
}

int Dispatcher_BurningUpToSpecificLevel::process(
    CUser* user,
    MSG_BASE& message,
    ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return -1;
}
