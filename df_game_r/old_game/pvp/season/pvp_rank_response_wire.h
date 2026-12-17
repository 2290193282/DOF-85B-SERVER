#ifndef OLDSRV_OLD_GAME_PVP_SEASON_PVP_RANK_RESPONSE_WIRE_H_
#define OLDSRV_OLD_GAME_PVP_SEASON_PVP_RANK_RESPONSE_WIRE_H_

namespace pvp_rank_protocol {

// Exact target CMD58 wire snapshot.  Opaque fields remain local to the
// parser until their gameplay ownership is proven from the target client.
struct ResponseWireFields {
    short prefix_values[11];
    int rank_values[10];
    int opaque_rank_extension;
    unsigned short opaque_client_state[2];
};

template <typename PacketType>
int ReadResponseBody(PacketType& packet, ResponseWireFields& fields) {
    for (int index = 0; index < 11; ++index) {
        if (packet.get_short(fields.prefix_values[index]) != 1) {
            return 0;
        }
    }
    for (int index = 0; index < 10; ++index) {
        if (packet.get_int(fields.rank_values[index]) != 1) {
            return 0;
        }
    }
    if (packet.get_int(fields.opaque_rank_extension) != 1 ||
        packet.get_short(fields.opaque_client_state[0]) != 1 ||
        packet.get_short(fields.opaque_client_state[1]) != 1) {
        return 0;
    }
    // PacketBuf mode 0 rejects overflow and mode 1 requires exact end.
    if (!packet.is_business_read_complete()) {
        return 0;
    }
    return 1;
}

}  // namespace pvp_rank_protocol

#endif  // OLDSRV_OLD_GAME_PVP_SEASON_PVP_RANK_RESPONSE_WIRE_H_
