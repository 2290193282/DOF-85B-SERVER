#include "old_game/world/region/village_object_scale_protocol.h"

#include <new>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

namespace village_object_scale {
namespace {

enum {
    kCommandSuccessBodyBytes = 1,
};

static_assert(ENUM_CMDPACKET_USE_OBJECT_SCALE_EFFECT_IN_VILLAGE == 606,
              "village-scale use command id changed");
static_assert(ENUM_CMDPACKET_CANCLE_OBJECT_SCALE_EFFECT_IN_VILLAGE == 607,
              "village-scale cancel command id changed");

bool IsCommand(int command) {
    return command == ENUM_CMDPACKET_USE_OBJECT_SCALE_EFFECT_IN_VILLAGE ||
           command == ENUM_CMDPACKET_CANCLE_OBJECT_SCALE_EFFECT_IN_VILLAGE;
}

bool FinalizeCandidate(PacketBuf& candidate) {
    return candidate.get_index() ==
               PacketBuf::PACKET_HEADER_SIZE + kCommandSuccessBodyBytes &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           candidate.finalize(true) != 0 && candidate.is_finallized() &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

bool ReadUseRequest(PacketBuf& packet, UseRequest* request) {
    int raw_scale_percent = 0;
    if (!request || packet.get_int(raw_scale_percent) != 1 ||
        !packet.is_business_read_complete() || raw_scale_percent <= 0) {
        return false;
    }
    request->scale_percent = static_cast<int32_t>(raw_scale_percent);
    return true;
}

bool ReadCancelRequest(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

bool BuildCommandSuccess(PacketBuf& destination, int command) {
    if (!IsCommand(command)) {
        return false;
    }

    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_CMDPACKET, command) == 1 &&
        candidate->put_byte(1) == 1 && FinalizeCandidate(*candidate);
    if (built) {
        destination.clear();
        destination.copy(*candidate);
    }
    delete candidate;
    return built && destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace village_object_scale
