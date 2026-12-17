#include "old_game/economy/mall/cn_devil_contract_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/packet_buf.h"

#include <cstring>
#include <memory>
#include <new>

namespace cn_devil_contract_protocol {
namespace {

enum {
    kCommonSuccessSize = 1,
    kSubtypeSize = 2,
    kResponseBodySize = kCommonSuccessSize + kSubtypeSize + kSnapshotSize,
};

bool FinalizeAndPublish(InterfacePacketBuf& destination,
                        PacketBuf& candidate) {
    PacketBuf* const output = destination.get();
    if (!output ||
        candidate.get_index() !=
            PacketBuf::PACKET_HEADER_SIZE + kResponseBodySize ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        !candidate.finalize(true) || !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    (void)output->clear();
    output->copy(candidate);
    return output->is_finallized() &&
           output->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           output->get_len() == candidate.get_len();
}

}  // namespace

Snapshot::Snapshot() : selected_service(0u) {}

ClientRequest::ClientRequest()
    : subtype(0u), selected_service(0u) {
    std::memset(opaque, 0, sizeof(opaque));
}

bool ReadClientRequest(PacketBuf& source, ClientRequest* request) {
    if (!request) return false;
    ClientRequest decoded;
    uint8_t snapshot[kSnapshotSize] = {};
    unsigned short subtype = 0u;
    if (source.get_short(subtype) != 1 ||
        source.get_binary(reinterpret_cast<char*>(snapshot), kSnapshotSize) !=
            1 ||
        !source.is_business_read_complete() ||
        source.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    decoded.subtype = static_cast<uint16_t>(subtype);
    if (!cn_devil_contract_wire::DecodeUsageReport(
            decoded.subtype, snapshot, sizeof(snapshot),
            &decoded.selected_service)) return false;
    *request = decoded;
    return true;
}

bool EncodeServiceSnapshotBody(const ServiceSnapshot& snapshot,
                                uint8_t output[kSnapshotSize]) {
    return cn_devil_contract_wire::EncodeServiceSnapshot(snapshot, output);
}

bool EncodeDailyQuestSnapshotBody(uint32_t service_start,
                                  uint32_t service_end,
                                  uint8_t state,
                                  uint8_t output[kSnapshotSize]) {
    return cn_devil_contract_wire::EncodeDailyQuestSnapshot(
        service_start, service_end, state, output);
}

bool BuildDailyQuestSnapshot(InterfacePacketBuf& destination,
                             uint32_t service_start,
                             uint32_t service_end,
                             uint8_t state) {
    if (!cn_devil_contract_wire::IsValidDailyQuestState(
            service_start, service_end, state)) {
        return false;
    }
    ServiceSnapshot snapshot;
    if (service_start != 0u) snapshot.selected_service = kDailyQuestService;
    cn_devil_contract_wire::UpdateServiceRecord(
        &snapshot, kDailyQuestService, service_start, service_end, state);
    return BuildServiceSnapshot(destination, snapshot);
}

bool BuildServiceSnapshot(InterfacePacketBuf& destination,
                          const ServiceSnapshot& snapshot) {
    uint8_t body[kSnapshotSize] = {};
    if (!EncodeServiceSnapshotBody(snapshot, body)) return false;

    std::unique_ptr<PacketBuf> storage(new (std::nothrow) PacketBuf);
    if (!storage.get()) return false;
    PacketBuf& candidate = *storage;
    if (candidate.put_header(ENUM_PACKETCLASS_CMDPACKET,
                             ENUM_CMDPACKET_PREMIUM_SERVICE) != 1 ||
        candidate.put_byte(1) != 1 || candidate.put_short(1) != 1 ||
        candidate.put_binary(reinterpret_cast<const char*>(body),
                             kSnapshotSize) != 1) {
        return false;
    }
    return FinalizeAndPublish(destination, candidate);
}

}  // namespace cn_devil_contract_protocol
