#ifndef OLDSRV_OLD_GAME_ECONOMY_MALL_CN_DEVIL_CONTRACT_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_MALL_CN_DEVIL_CONTRACT_PROTOCOL_H_

#include "old_game/economy/mall/cn_devil_contract_wire_codec.h"

#include <stdint.h>

class InterfacePacketBuf;
class PacketBuf;

namespace cn_devil_contract_protocol {

enum {
    kServiceCount = cn_devil_contract_wire::kServiceCount,
    kDailyQuestService = cn_devil_contract_wire::kDailyQuestService,
    kServiceRecordSize = cn_devil_contract_wire::kServiceRecordSize,
    kSnapshotSize = cn_devil_contract_wire::kSnapshotSize,
};

typedef cn_devil_contract_wire::ServiceRecord ServiceRecord;
typedef cn_devil_contract_wire::ServiceSnapshot ServiceSnapshot;

struct ServiceState {
    ServiceState() : start_time(0u), end_time(0u), state(0u) {}
    uint32_t start_time;
    uint32_t end_time;
    uint8_t state;
};

struct Snapshot {
    Snapshot();
    uint16_t selected_service;
    ServiceState services[kServiceCount];
};

struct ClientRequest {
    ClientRequest();
    uint16_t subtype;
    uint16_t selected_service;
    uint8_t opaque[kSnapshotSize - 2];
};

// Exact C2S709 subtype1 usage reports: selector3 (Buff) or selector4
// (HP/MP), followed by 81 zero bytes. No client-owned expiry/count state.
bool ReadClientRequest(PacketBuf& source, ClientRequest* request);

bool EncodeServiceSnapshotBody(const ServiceSnapshot& snapshot,
                                uint8_t output[kSnapshotSize]);
bool BuildServiceSnapshot(InterfacePacketBuf& destination,
                          const ServiceSnapshot& snapshot);

// Legacy service8-only wrappers. New multi-service owners must call
// BuildServiceSnapshot so an update cannot erase other purchased services.
bool BuildDailyQuestSnapshot(InterfacePacketBuf& destination,
                             uint32_t service_start,
                             uint32_t service_end,
                             uint8_t state);

bool EncodeDailyQuestSnapshotBody(uint32_t service_start,
                                  uint32_t service_end,
                                  uint8_t state,
                                  uint8_t output[kSnapshotSize]);

}  // namespace cn_devil_contract_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_MALL_CN_DEVIL_CONTRACT_PROTOCOL_H_
