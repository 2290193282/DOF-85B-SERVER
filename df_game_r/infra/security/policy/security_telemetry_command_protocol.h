#ifndef OLDSRV_SECURITY_TELEMETRY_COMMAND_PROTOCOL_H_
#define OLDSRV_SECURITY_TELEMETRY_COMMAND_PROTOCOL_H_

#include <stdint.h>

#include "infra/network/packet/PacketHeader.h"

namespace security_telemetry_command_protocol {

struct HackTypeCountRequest {
    uint16_t hack_type;
    uint8_t count;
};

struct AbnormalFunctionRequest {
    uint32_t code;
    uint32_t value;
};

struct ClientHackReportRequest {
    uint16_t kind;
    uint32_t value;
    uint32_t elapsed_seconds;
    bool has_elapsed_seconds;
};

struct PvpLagRequest {
    uint16_t target_uid;
    uint32_t average_lag;
};

struct SecurityStatusRequest {
    uint32_t action;
    uint32_t value;
    uint32_t detail;
    uint8_t value_count;
};

inline unsigned int SecurityStatusValueCount(uint32_t action) {
    switch (action) {
    case 0u:
    case 1u:
    case 2u:
    case 3u:
    case 4u:
    case 5u:
    case 6u:
    case 7u:
    case 8u:
    case 12u:
    case 13u:
    case 15u:
    case 17u:
    case 19u:
        return 2u;
    case 14u:
        return 3u;
    default:
        return 0u;
    }
}

template <typename Reader>
bool IsCompleteCurrentCommandFrame(Reader& packet,
                                   uint8_t packet_class,
                                   uint16_t packet_id,
                                   uint32_t declared_frame_bytes,
                                   uint16_t expected_packet_id) {
    const uint32_t header_bytes = static_cast<uint32_t>(sizeof(CS_Header));
    if ((packet_class != ENUM_PACKETCLASS_CMDPACKET && packet_class != 2u) ||
        packet_id != expected_packet_id ||
        declared_frame_bytes < header_bytes ||
        declared_frame_bytes > 95000u ||
        packet.get_index() != static_cast<int>(header_bytes) ||
        packet.getLastError() != 0) {
        return false;
    }
    const int remaining =
        static_cast<int>(declared_frame_bytes - header_bytes);
    return !packet.is_len_end(remaining) &&
           packet.is_len_end(remaining + 1);
}

// Reader is PacketBuf in production and a bounded in-memory cursor in the
// focused test. The current-CN header length includes cipher padding, so
// packet-specific readers select fields only from action/kind and then use the
// common bounded zero-tail rule. Byte-identical inputs have only this current
// interpretation; there is deliberately no version or legacy-length probe.
template <typename Reader>
bool ReadHackTypeCount(Reader& packet,
                       HackTypeCountRequest* request) {
    if (!request) {
        return false;
    }
    HackTypeCountRequest decoded = {};
    unsigned short hack_type = 0u;
    unsigned char count = 0u;
    if (packet.get_short(hack_type) != 1 ||
        packet.get_byte(count) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    decoded.hack_type = static_cast<uint16_t>(hack_type);
    decoded.count = static_cast<uint8_t>(count);
    *request = decoded;
    return true;
}

template <typename Reader>
bool ReadAbnormalFunction(Reader& packet,
                          AbnormalFunctionRequest* request) {
    if (!request) {
        return false;
    }
    AbnormalFunctionRequest decoded = {};
    unsigned int code = 0u;
    unsigned int value = 0u;
    if (packet.get_int(code) != 1 || packet.get_int(value) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    decoded.code = static_cast<uint32_t>(code);
    decoded.value = static_cast<uint32_t>(value);
    *request = decoded;
    return true;
}

template <typename Reader>
bool ReadClientHackReport(Reader& packet,
                          ClientHackReportRequest* request) {
    if (!request) {
        return false;
    }
    ClientHackReportRequest decoded = {};
    unsigned short kind = 0u;
    unsigned int value = 0u;
    if (packet.get_short(kind) != 1 || packet.get_int(value) != 1) {
        return false;
    }
    const bool has_elapsed = kind == 0x20u;
    unsigned int elapsed = 0u;
    if ((has_elapsed && packet.get_int(elapsed) != 1) ||
        !packet.is_business_read_complete()) {
        return false;
    }
    decoded.kind = static_cast<uint16_t>(kind);
    decoded.value = static_cast<uint32_t>(value);
    decoded.elapsed_seconds = static_cast<uint32_t>(elapsed);
    decoded.has_elapsed_seconds = has_elapsed;
    *request = decoded;
    return true;
}

template <typename Reader>
bool ReadPvpLag(Reader& packet,
                PvpLagRequest* request) {
    if (!request) {
        return false;
    }
    PvpLagRequest decoded = {};
    unsigned short target_uid = 0u;
    unsigned int average_lag = 0u;
    if (packet.get_short(target_uid) != 1 ||
        packet.get_int(average_lag) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    decoded.target_uid = static_cast<uint16_t>(target_uid);
    decoded.average_lag = static_cast<uint32_t>(average_lag);
    *request = decoded;
    return true;
}

template <typename Reader>
bool ReadEmptyPvpLagVerification(Reader& packet) {
    return packet.is_business_read_complete();
}

template <typename Reader>
bool ReadSecurityStatus(Reader& packet,
                        SecurityStatusRequest* request) {
    if (!request) {
        return false;
    }
    SecurityStatusRequest decoded = {};
    unsigned int action = 0u;
    unsigned int value = 0u;
    if (packet.get_int(action) != 1) {
        return false;
    }
    const unsigned int value_count = SecurityStatusValueCount(action);
    if (value_count == 0u || packet.get_int(value) != 1) {
        return false;
    }
    unsigned int detail = 0u;
    if ((value_count == 3u && packet.get_int(detail) != 1) ||
        !packet.is_business_read_complete()) {
        return false;
    }
    decoded.action = static_cast<uint32_t>(action);
    decoded.value = static_cast<uint32_t>(value);
    decoded.detail = static_cast<uint32_t>(detail);
    decoded.value_count = static_cast<uint8_t>(value_count);
    *request = decoded;
    return true;
}

}  // namespace security_telemetry_command_protocol

#endif  // OLDSRV_SECURITY_TELEMETRY_COMMAND_PROTOCOL_H_
