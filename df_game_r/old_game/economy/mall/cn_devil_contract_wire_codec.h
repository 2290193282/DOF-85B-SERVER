#ifndef OLDSRV_OLD_GAME_ECONOMY_MALL_CN_DEVIL_CONTRACT_WIRE_CODEC_H_
#define OLDSRV_OLD_GAME_ECONOMY_MALL_CN_DEVIL_CONTRACT_WIRE_CODEC_H_

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace cn_devil_contract_wire {

enum {
    kServiceCount = 9,
    kGoldCardService = 0,
    kDoubleLotteryService = 1,
    kQuestHelperService = 2,
    kBuffService = 3,
    kHpMpRecoveryService = 4,
    kStaminaRecoveryService = 5,
    kAutoRepairService = 6,
    kFastLotteryService = 7,
    kDailyQuestService = 8,
    kServiceRecordSize = 9,
    kSnapshotSize = 83,
};

struct ServiceRecord {
    ServiceRecord() : start_time(0u), end_time(0u), used_count(0u) {}
    uint32_t start_time;
    uint32_t end_time;
    uint8_t used_count;
};

// This is an owner-side value object, not a packed C++ wire structure.
struct ServiceSnapshot {
    ServiceSnapshot() : selected_service(0u) {}
    uint16_t selected_service;
    ServiceRecord services[kServiceCount];
};

inline void PutLe16(uint8_t* destination, uint16_t value) {
    destination[0] = static_cast<uint8_t>(value);
    destination[1] = static_cast<uint8_t>(value >> 8);
}

inline void PutLe32(uint8_t* destination, uint32_t value) {
    destination[0] = static_cast<uint8_t>(value);
    destination[1] = static_cast<uint8_t>(value >> 8);
    destination[2] = static_cast<uint8_t>(value >> 16);
    destination[3] = static_cast<uint8_t>(value >> 24);
}

inline uint16_t ReadLe16(const uint8_t* source) {
    return static_cast<uint16_t>(source[0]) |
           static_cast<uint16_t>(source[1]) << 8;
}

inline uint32_t ReadLe32(const uint8_t* source) {
    return static_cast<uint32_t>(source[0]) |
           static_cast<uint32_t>(source[1]) << 8 |
           static_cast<uint32_t>(source[2]) << 16 |
           static_cast<uint32_t>(source[3]) << 24;
}

inline size_t ServiceRecordOffset(unsigned int service_type) {
    return 2u + service_type * kServiceRecordSize;
}

inline bool IsValidServiceInterval(uint32_t start, uint32_t end) {
    if (start == 0u && end == 0u) return true;
    return start != 0u && start < end && end <= 0x7fffffffu;
}

inline bool IsUsageReportService(unsigned int service_type) {
    return service_type == kBuffService ||
           service_type == kHpMpRecoveryService;
}

inline bool UpdateServiceRecord(ServiceSnapshot* snapshot,
                                unsigned int service_type,
                                uint32_t start,
                                uint32_t end,
                                uint8_t used_count) {
    if (!snapshot || service_type >= kServiceCount ||
        !IsValidServiceInterval(start, end)) return false;
    ServiceRecord& record = snapshot->services[service_type];
    record.start_time = start;
    record.end_time = end;
    record.used_count = used_count;
    return true;
}

inline bool EncodeServiceSnapshot(const ServiceSnapshot& snapshot,
                                   uint8_t output[kSnapshotSize]) {
    if (!output || snapshot.selected_service >= kServiceCount) return false;
    for (unsigned int service = 0u; service < kServiceCount; ++service) {
        const ServiceRecord& record = snapshot.services[service];
        if (!IsValidServiceInterval(record.start_time, record.end_time))
            return false;
    }
    // Validate the complete value before publishing any bytes. All nine
    // owner records are encoded; selecting service 8 never clears 0..7.
    uint8_t candidate[kSnapshotSize] = {};
    PutLe16(candidate, snapshot.selected_service);
    for (unsigned int service = 0u; service < kServiceCount; ++service) {
        const ServiceRecord& record = snapshot.services[service];
        const size_t offset = ServiceRecordOffset(service);
        PutLe32(candidate + offset, record.start_time);
        PutLe32(candidate + offset + 4u, record.end_time);
        candidate[offset + 8u] = record.used_count;
    }
    memcpy(output, candidate, sizeof(candidate));
    return true;
}

// C2S709 has only two proven DevilContract usage reports. The 81 bytes
// corresponding to server-owned time/count records must remain zero.
inline bool DecodeUsageReport(uint16_t subtype, const uint8_t* body,
                              size_t length, uint16_t* service_type) {
    if (!body || !service_type || subtype != 1u || length != kSnapshotSize)
        return false;
    const uint16_t selected = ReadLe16(body);
    if (!IsUsageReportService(selected)) return false;
    for (size_t index = 2u; index < length; ++index) {
        if (body[index] != 0u) return false;
    }
    *service_type = selected;
    return true;
}

inline bool IsValidDailyQuestState(uint32_t start,
                                   uint32_t end,
                                   uint8_t state) {
    if (state != 0u) return false;
    return IsValidServiceInterval(start, end);
}

inline bool EncodeDailyQuestSnapshot(uint32_t service_start,
                                     uint32_t service_end,
                                     uint8_t state,
                                     uint8_t output[kSnapshotSize]) {
    if (!output ||
        !IsValidDailyQuestState(service_start, service_end, state)) {
        return false;
    }
    // The E1 manager's inactive image is the canonical all-zero 83-byte
    // state, including selector 0.  Service 8 is selected only when the
    // snapshot carries a live interval.
    ServiceSnapshot snapshot;
    if (service_start != 0u) snapshot.selected_service = kDailyQuestService;
    UpdateServiceRecord(&snapshot, kDailyQuestService,
                        service_start, service_end, state);
    return EncodeServiceSnapshot(snapshot, output);
}

inline bool HasOnlyDailyQuestState(const uint8_t snapshot[kSnapshotSize]) {
    if (!snapshot) return false;
    const uint16_t selected_service = ReadLe16(snapshot);
    if (selected_service == 0u) {
        for (size_t index = 2u; index < kSnapshotSize; ++index) {
            if (snapshot[index] != 0u) return false;
        }
        return true;
    }
    if (selected_service != kDailyQuestService) return false;
    for (unsigned int service = 0u; service < kDailyQuestService; ++service) {
        const size_t record = ServiceRecordOffset(service);
        for (size_t byte_index = 0u;
             byte_index < static_cast<size_t>(kServiceRecordSize);
             ++byte_index) {
            if (snapshot[record + byte_index] != 0u) return false;
        }
    }
    const size_t daily = ServiceRecordOffset(kDailyQuestService);
    return IsValidDailyQuestState(ReadLe32(snapshot + daily),
                                  ReadLe32(snapshot + daily + 4u),
                                  snapshot[daily + 8u]);
}

}  // namespace cn_devil_contract_wire

#endif  // OLDSRV_OLD_GAME_ECONOMY_MALL_CN_DEVIL_CONTRACT_WIRE_CODEC_H_
