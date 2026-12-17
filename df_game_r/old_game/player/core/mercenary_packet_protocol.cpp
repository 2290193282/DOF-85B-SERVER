#include "old_game/player/core/mercenary_packet_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/PacketHeader.h"
#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/packet_buf.h"

namespace mercenary_packet_protocol {
namespace {

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), original_index_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) {
            packet_.set_index(original_index_);
        }
    }

    void Commit() { committed_ = true; }

private:
    PacketCursorRollback(const PacketCursorRollback&);
    PacketCursorRollback& operator=(const PacketCursorRollback&);

    PacketBuf& packet_;
    int original_index_;
    bool committed_;
};

void AppendByte(std::vector<uint8_t>* bytes, uint8_t value) {
    bytes->push_back(value);
}

void AppendInt(std::vector<uint8_t>* bytes, uint32_t value) {
    bytes->push_back(static_cast<uint8_t>(value & 0xffu));
    bytes->push_back(static_cast<uint8_t>((value >> 8) & 0xffu));
    bytes->push_back(static_cast<uint8_t>((value >> 16) & 0xffu));
    bytes->push_back(static_cast<uint8_t>((value >> 24) & 0xffu));
}

bool CanCommitBytes(InterfacePacketBuf& packet, size_t byte_count) {
    PacketBuf* const storage = packet.get();
    if (!storage || packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        byte_count > static_cast<size_t>(INT_MAX)) {
        return false;
    }
    const int index = packet.get_index();
    return index >= 0 && index <= PacketBuf::PACKET_BUFFER_LIMIT &&
           byte_count <= static_cast<size_t>(PacketBuf::PACKET_BUFFER_LIMIT - index);
}

bool CommitBytes(InterfacePacketBuf& packet,
                 const std::vector<uint8_t>& bytes) {
    if (!CanCommitBytes(packet, bytes.size())) {
        return false;
    }
    if (bytes.empty()) {
        return true;
    }

    int write_index = packet.get_index();
    PacketBuf* const storage = packet.get();
    if (storage->put_binary(
            write_index,
            reinterpret_cast<const char*>(&bytes[0]),
            static_cast<int>(bytes.size())) != 1) {
        return false;
    }
    packet.set_index(write_index);
    return true;
}

bool SerializeReturnSuccessBody(const ReturnSuccessBody& body,
                                std::vector<uint8_t>* bytes) {
    if (!bytes) {
        return false;
    }
    std::vector<uint8_t> value;
    value.reserve(14u);
    AppendByte(&value, body.reason);
    AppendInt(&value, body.charac_no);
    AppendInt(&value, static_cast<uint32_t>(body.reward_value0));
    AppendInt(&value, static_cast<uint32_t>(body.reward_value1));
    AppendByte(&value, body.reward_success);
    bytes->swap(value);
    return true;
}

bool SerializeInfoSuccessBody(const MercenaryInfoSuccessBody& body,
                              std::vector<uint8_t>* bytes) {
    if (!bytes || body.entries.size() > kMaximumMercenaryCount) {
        return false;
    }

    size_t body_size = 6u;
    std::vector<MercenaryInfoEntry>::const_iterator entry = body.entries.begin();
    while (entry != body.entries.end()) {
        if (entry->name_cp936.size() > kMaximumMercenaryNameBytes ||
            body_size > static_cast<size_t>(PacketBuf::PACKET_BUFFER_LIMIT) -
                            16u - entry->name_cp936.size()) {
            return false;
        }
        body_size += 16u + entry->name_cp936.size();
        ++entry;
    }

    std::vector<uint8_t> value;
    value.reserve(body_size);
    AppendByte(&value, body.manage_level);
    AppendInt(&value, static_cast<uint32_t>(body.manage_point));
    AppendByte(&value, static_cast<uint8_t>(body.entries.size()));
    entry = body.entries.begin();
    while (entry != body.entries.end()) {
        AppendInt(&value, entry->charac_no);
        AppendInt(&value, static_cast<uint32_t>(entry->name_cp936.size()));
        value.insert(value.end(),
                     entry->name_cp936.begin(),
                     entry->name_cp936.end());
        AppendByte(&value, entry->state);
        AppendInt(&value, static_cast<uint32_t>(entry->remaining_seconds));
        AppendByte(&value, entry->competition_area);
        AppendByte(&value, entry->competition_period);
        AppendByte(&value, entry->avatar_bonus_index);
        ++entry;
    }
    bytes->swap(value);
    return true;
}

bool BuildReturnResponse(InterfacePacketBuf& packet,
                         bool success,
                         uint8_t error_code,
                         const ReturnSuccessBody* success_body) {
    std::vector<uint8_t> payload;
    payload.reserve(success ? 15u : 2u);
    AppendByte(&payload, success ? 1u : 0u);
    if (success) {
        std::vector<uint8_t> body;
        if (!success_body || !SerializeReturnSuccessBody(*success_body, &body)) {
            return false;
        }
        payload.insert(payload.end(), body.begin(), body.end());
    } else {
        AppendByte(&payload, error_code);
    }

    if (!packet.get() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        payload.size() > static_cast<size_t>(
                             PacketBuf::PACKET_BUFFER_LIMIT -
                             PacketBuf::PACKET_HEADER_SIZE)) {
        return false;
    }

    // All variable input and capacity checks occur before clear().  The fixed
    // header and one bounded payload write therefore cannot overflow.
    if (packet.clear() == 0 ||
        packet.put_header(ENUM_PACKETCLASS_CMDPACKET,
                          ENUM_CMDPACKET_MERCENARY_RETURN) != 1 ||
        packet.put_binary(reinterpret_cast<const char*>(&payload[0]),
                          static_cast<int>(payload.size())) != 1 ||
        packet.finalize(true) == 0) {
        return false;
    }
    return packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

bool ReadReturnRequest(PacketBuf& packet, ReturnRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback rollback(packet);
    unsigned char reason = 0u;
    unsigned int charac_no = 0u;
    if (packet.get_byte(reason) != 1 ||
        packet.get_int(charac_no) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }

    request->reason = static_cast<uint8_t>(reason);
    request->charac_no = static_cast<uint32_t>(charac_no);
    rollback.Commit();
    return true;
}

bool IsExactEmptyInfoRequest(PacketBuf& packet) {
    if (packet.get_index() != static_cast<int>(sizeof(CS_Header))) {
        return false;
    }
    const CS_Header* const header =
        reinterpret_cast<const CS_Header*>(packet.get_packet(0));
    return header && header->cmd == ENUM_PACKETCLASS_CMDPACKET &&
           header->type == ENUM_CMDPACKET_MERCENARY_INFO &&
           header->length == sizeof(CS_Header);
}

bool AppendReturnSuccessBody(InterfacePacketBuf& packet,
                             const ReturnSuccessBody& body) {
    std::vector<uint8_t> bytes;
    return SerializeReturnSuccessBody(body, &bytes) &&
           CommitBytes(packet, bytes);
}

bool AppendInfoSuccessBody(InterfacePacketBuf& packet,
                           const MercenaryInfoSuccessBody& body) {
    std::vector<uint8_t> bytes;
    return SerializeInfoSuccessBody(body, &bytes) &&
           CommitBytes(packet, bytes);
}

bool BuildReturnSuccessResponse(InterfacePacketBuf& packet,
                                const ReturnSuccessBody& body) {
    return BuildReturnResponse(packet, true, 0u, &body);
}

bool BuildReturnFailureResponse(InterfacePacketBuf& packet,
                                uint8_t error_code) {
    return BuildReturnResponse(packet, false, error_code, 0);
}

}  // namespace mercenary_packet_protocol
