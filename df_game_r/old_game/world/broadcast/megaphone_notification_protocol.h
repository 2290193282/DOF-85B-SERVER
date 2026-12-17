#ifndef OLDSRV_OLD_GAME_WORLD_BROADCAST_MEGAPHONE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_WORLD_BROADCAST_MEGAPHONE_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class InterfacePacketBuf;
struct Packet_Monitor_MegaPhone;

namespace megaphone_notification_protocol {

enum {
    kSpeakerNameCapacity = 30,
    kMessageCapacity = 512,
    kMonitorMessageCapacity = 256,
};

struct MonitorMegaphoneView {
    uint8_t server_group;
    uint8_t channel_no;
    uint16_t unique_id;
    uint8_t chat_type;
    const char* encoded_speaker_name;
    size_t encoded_speaker_name_length;
    const char* encoded_message;
    size_t encoded_message_length;
};

// Registered NOTI118 consumes two client-code-page strings.  The target
// reader uses 30- and 512-element destinations, so their encoded lengths must
// remain strictly below those capacities.
bool BuildMegaphoneMessageNotification(
    InterfacePacketBuf& packet,
    uint8_t chat_type,
    uint8_t channel_no,
    uint16_t unique_id,
    const char* encoded_speaker_name,
    size_t encoded_speaker_name_length,
    const char* encoded_message,
    size_t encoded_message_length);

// The Monitor relay retains its original fixed name and u8 message-length
// envelope.  These helpers keep that internal wire bounded before it is sent
// or projected into NOTI118.
bool BuildMonitorMegaphonePacket(
    Packet_Monitor_MegaPhone& destination,
    uint8_t channel_no,
    uint16_t unique_id,
    uint8_t chat_type,
    const char* encoded_speaker_name,
    size_t encoded_speaker_name_length,
    const char* encoded_message,
    size_t encoded_message_length);

bool ParseMonitorMegaphonePacket(const char* payload,
                                 size_t payload_size,
                                 MonitorMegaphoneView& view);

}  // namespace megaphone_notification_protocol

#endif  // OLDSRV_OLD_GAME_WORLD_BROADCAST_MEGAPHONE_NOTIFICATION_PROTOCOL_H_
