#include "old_game/economy/inventory/item_lock_command_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace item_lock_command {
namespace {

static_assert(ENUM_CMDPACKET_REQUEST_ITEM_LOCK == 267,
              "item-lock command id changed");
static_assert(ENUM_CMDPACKET_REQUEST_ITEM_UNLOCK == 268,
              "item-unlock command id changed");
static_assert(ENUM_CMDPACKET_REQUEST_ITEM_UNLOCK_CANCEL == 269,
              "item-unlock-cancel command id changed");

bool IsItemLockCommand(int command_id) {
    return command_id == ENUM_CMDPACKET_REQUEST_ITEM_LOCK ||
           command_id == ENUM_CMDPACKET_REQUEST_ITEM_UNLOCK ||
           command_id == ENUM_CMDPACKET_REQUEST_ITEM_UNLOCK_CANCEL;
}

bool HasRemainingSeconds(int command_id) {
    return command_id == ENUM_CMDPACKET_REQUEST_ITEM_UNLOCK;
}

bool BeginCommand(PacketBuf& packet, int command_id) {
    return packet.clear() != 0 &&
           packet.put_header(ENUM_PACKETCLASS_CMDPACKET, command_id) == 1;
}

bool FinalizeCandidate(PacketBuf& candidate) {
    return candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           candidate.finalize(true) != 0 && candidate.is_finallized() &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitCandidate(PacketBuf& destination, const PacketBuf& candidate) {
    if (destination.clear() == 0) {
        return false;
    }
    destination.copy(candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           destination.get_len() == candidate.get_len();
}

template <typename Writer>
bool BuildCandidate(PacketBuf& destination, const Writer& writer) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built = writer(*candidate) && FinalizeCandidate(*candidate);
    const bool committed = built && CommitCandidate(destination, *candidate);
    delete candidate;
    return committed;
}

struct SuccessWriter {
    SuccessWriter(int command,
                  uint8_t space,
                  uint16_t slot,
                  int32_t remaining)
        : command_id(command),
          item_space(space),
          item_slot(slot),
          remaining_seconds(remaining) {}

    bool operator()(PacketBuf& packet) const {
        if (!BeginCommand(packet, command_id) || packet.put_byte(1) != 1 ||
            packet.put_byte(static_cast<int>(item_space)) != 1 ||
            packet.put_short(static_cast<int>(item_slot)) != 1) {
            return false;
        }
        return !HasRemainingSeconds(command_id) ||
               packet.put_int(static_cast<int>(remaining_seconds)) == 1;
    }

    int command_id;
    uint8_t item_space;
    uint16_t item_slot;
    int32_t remaining_seconds;
};

struct FailureWriter {
    FailureWriter(int command, uint8_t error, int32_t remaining)
        : command_id(command),
          error_code(error),
          remaining_seconds(remaining) {}

    bool operator()(PacketBuf& packet) const {
        if (!BeginCommand(packet, command_id) || packet.put_byte(0) != 1 ||
            packet.put_byte(static_cast<int>(error_code)) != 1) {
            return false;
        }
        return !HasRemainingSeconds(command_id) ||
               packet.put_int(static_cast<int>(remaining_seconds)) == 1;
    }

    int command_id;
    uint8_t error_code;
    int32_t remaining_seconds;
};

}  // namespace

ItemLockRequestReadResult ReadItemLockRequest(PacketBuf& packet,
                                              ItemLockRequest& request) {
    const int starting_index = packet.get_index();
    ItemLockRequest candidate = {};
    if (packet.get_byte(candidate.item_space) != 1) {
        packet.set_index(starting_index);
        return ITEM_LOCK_REQUEST_READ_MISSING_ITEM_SPACE;
    }
    if (packet.get_short(candidate.item_slot) != 1) {
        packet.set_index(starting_index);
        return ITEM_LOCK_REQUEST_READ_MISSING_ITEM_SLOT;
    }
    if (!packet.is_business_read_complete()) {
        packet.set_index(starting_index);
        return ITEM_LOCK_REQUEST_READ_TRAILING_DATA;
    }
    request = candidate;
    return ITEM_LOCK_REQUEST_READ_SUCCESS;
}

bool BuildItemLockCommandSuccess(PacketBuf& destination,
                                 int command_id,
                                 uint8_t item_space,
                                 uint16_t item_slot,
                                 int32_t remaining_seconds) {
    return IsItemLockCommand(command_id) &&
           BuildCandidate(destination,
                          SuccessWriter(command_id,
                                        item_space,
                                        item_slot,
                                        remaining_seconds));
}

bool BuildItemLockCommandFailure(PacketBuf& destination,
                                 int command_id,
                                 uint8_t error_code,
                                 int32_t remaining_seconds) {
    return IsItemLockCommand(command_id) &&
           BuildCandidate(destination,
                          FailureWriter(command_id,
                                        error_code,
                                        remaining_seconds));
}

}  // namespace item_lock_command
