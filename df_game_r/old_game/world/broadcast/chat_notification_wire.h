#ifndef OLDSRV_OLD_GAME_WORLD_BROADCAST_CHAT_NOTIFICATION_WIRE_H_
#define OLDSRV_OLD_GAME_WORLD_BROADCAST_CHAT_NOTIFICATION_WIRE_H_

namespace chat_notification_wire {

// NOTI114 and NOTI119 share the same client reader.  Keep the body in one
// checked owner so production and the focused protocol harness cannot drift.
template <typename Packet>
int PutBody(Packet& packet,
            int chat_type,
            int owner_unique_id,
            int server_group,
            const char* message,
            int message_length) {
    if (!message || message_length < 0) {
        return 0;
    }
    return packet.put_byte(chat_type) == 1 &&
           packet.put_short(owner_unique_id) == 1 &&
           packet.put_byte(server_group) == 1 &&
           packet.put_int(message_length) == 1 &&
           packet.put_str(message, message_length) == 1;
}

template <typename Packet>
int Finalize(Packet& packet) {
    return packet.finalize(true) != 0 && packet.is_finallized() ? 1 : 0;
}

}  // namespace chat_notification_wire

#endif  // OLDSRV_OLD_GAME_WORLD_BROADCAST_CHAT_NOTIFICATION_WIRE_H_
