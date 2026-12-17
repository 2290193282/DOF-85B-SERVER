#include "old_game/world/broadcast/megaphone_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/packet_buf.h"
#include "old_data/channel/packet_dispatch/channel_packets.h"

#include <cstring>

namespace megaphone_notification_protocol {
namespace {

enum {
    kMonitorPacketType = 0x0546,
    kMonitorFixedSize = 46,
};

static_assert(ENUM_NOTIPACKET_MEGAPHONE_MSG == 118,
              "megaphone notification id changed");
static_assert(sizeof(Packet_Monitor_MegaPhone) == 0x12Eu,
              "Monitor megaphone ABI changed");

bool IsEncodedStringValid(const char* text,
                          size_t encoded_length,
                          size_t capacity) {
    return encoded_length < capacity &&
           (encoded_length == 0u ||
            (text && std::memchr(text, 0, encoded_length) == 0));
}

uint16_t ReadLittleEndianU16(const char* source) {
    uint16_t value = 0u;
    std::memcpy(&value, source, sizeof(value));
    return value;
}

bool CommitFinalizedPacket(InterfacePacketBuf& packet, PacketBuf& staged) {
    PacketBuf* const destination = packet.get();
    if (!destination || staged.finalize(true) == 0 ||
        !staged.is_finallized() ||
        staged.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination->clear();
    destination->copy(staged);
    return destination->is_finallized() &&
           destination->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           destination->get_len() == staged.get_len();
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiMegaphoneMessage at 0x00B4A040 reads u8
// chat_type, u8 channel_no, u16 unique_id, then two u32-length-prefixed CP936
// strings into 30- and 512-element destinations respectively.
bool BuildMegaphoneMessageNotification(
    InterfacePacketBuf& packet,
    uint8_t chat_type,
    uint8_t channel_no,
    uint16_t unique_id,
    const char* encoded_speaker_name,
    size_t encoded_speaker_name_length,
    const char* encoded_message,
    size_t encoded_message_length) {
    if (!IsEncodedStringValid(encoded_speaker_name,
                              encoded_speaker_name_length,
                              kSpeakerNameCapacity) ||
        !IsEncodedStringValid(encoded_message,
                              encoded_message_length,
                              kMessageCapacity)) {
        return false;
    }

    PacketBuf staged;
    if (staged.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_MEGAPHONE_MSG) != 1 ||
        staged.put_byte(static_cast<int>(chat_type)) != 1 ||
        staged.put_byte(static_cast<int>(channel_no)) != 1 ||
        staged.put_short(static_cast<int>(unique_id)) != 1 ||
        staged.put_int(static_cast<int>(encoded_speaker_name_length)) != 1 ||
        (encoded_speaker_name_length != 0u &&
         staged.put_str(encoded_speaker_name,
                        static_cast<int>(encoded_speaker_name_length)) != 1) ||
        staged.put_int(static_cast<int>(encoded_message_length)) != 1 ||
        (encoded_message_length != 0u &&
         staged.put_str(encoded_message,
                        static_cast<int>(encoded_message_length)) != 1)) {
        return false;
    }
    return CommitFinalizedPacket(packet, staged);
}

bool BuildMonitorMegaphonePacket(
    Packet_Monitor_MegaPhone& destination,
    uint8_t channel_no,
    uint16_t unique_id,
    uint8_t chat_type,
    const char* encoded_speaker_name,
    size_t encoded_speaker_name_length,
    const char* encoded_message,
    size_t encoded_message_length) {
    if (!IsEncodedStringValid(encoded_speaker_name,
                              encoded_speaker_name_length,
                              kSpeakerNameCapacity) ||
        !IsEncodedStringValid(encoded_message,
                              encoded_message_length,
                              kMonitorMessageCapacity)) {
        return false;
    }

    Packet_Monitor_MegaPhone staged;
    staged.channel_no = channel_no;
    staged.unique_id = unique_id;
    staged.chat_type = chat_type;
    std::memset(staged.charac_name, 0, sizeof(staged.charac_name));
    std::memset(staged.message, 0, sizeof(staged.message));
    if (encoded_speaker_name_length != 0u) {
        std::memcpy(staged.charac_name, encoded_speaker_name,
                    encoded_speaker_name_length);
    }
    if (encoded_message_length != 0u) {
        std::memcpy(staged.message, encoded_message, encoded_message_length);
    }
    staged.message_length =
        static_cast<unsigned char>(encoded_message_length);
    staged.header.size = static_cast<uint16_t>(
        kMonitorFixedSize + encoded_message_length);
    destination = staged;
    return true;
}

bool ParseMonitorMegaphonePacket(const char* payload,
                                 size_t payload_size,
                                 MonitorMegaphoneView& view) {
    if (!payload || payload_size < kMonitorFixedSize ||
        payload_size > kMonitorFixedSize + kMonitorMessageCapacity - 1u ||
        ReadLittleEndianU16(payload) != kMonitorPacketType ||
        ReadLittleEndianU16(payload + 2) != payload_size) {
        return false;
    }

    const void* const name_terminator =
        std::memchr(payload + 15, 0, kSpeakerNameCapacity);
    if (!name_terminator) {
        return false;
    }
    const size_t name_length =
        static_cast<const char*>(name_terminator) - (payload + 15);
    const size_t message_length =
        static_cast<unsigned char>(payload[45]);
    if (payload_size != kMonitorFixedSize + message_length ||
        !IsEncodedStringValid(payload + 15, name_length,
                              kSpeakerNameCapacity) ||
        !IsEncodedStringValid(payload + 46, message_length,
                              kMonitorMessageCapacity)) {
        return false;
    }

    MonitorMegaphoneView parsed = {};
    parsed.server_group = static_cast<uint8_t>(payload[10]);
    parsed.channel_no = static_cast<uint8_t>(payload[11]);
    parsed.unique_id = ReadLittleEndianU16(payload + 12);
    parsed.chat_type = static_cast<uint8_t>(payload[14]);
    parsed.encoded_speaker_name = payload + 15;
    parsed.encoded_speaker_name_length = name_length;
    parsed.encoded_message = payload + 46;
    parsed.encoded_message_length = message_length;
    view = parsed;
    return true;
}

}  // namespace megaphone_notification_protocol
