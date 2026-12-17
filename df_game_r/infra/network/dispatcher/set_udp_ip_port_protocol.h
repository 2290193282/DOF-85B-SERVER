#ifndef OLDSRV_INFRA_NETWORK_DISPATCHER_SET_UDP_IP_PORT_PROTOCOL_H_
#define OLDSRV_INFRA_NETWORK_DISPATCHER_SET_UDP_IP_PORT_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace set_udp_ip_port_protocol {

enum { kOpaqueIdentityBytes = 17 };

struct Request {
    uint8_t nat_type;
    uint32_t inner_ip;
    uint32_t nat_ip;
    uint16_t nat_port;
    uint32_t mtu;
    uint8_t opaque_identity[kOpaqueIdentityBytes];
    uint32_t opaque_identity_length;
};

// Exact 15-byte endpoint prefix plus 17 opaque identity bytes. The reader is
// failure-atomic and rejects trailing bytes.
bool ReadRequest(PacketBuf& packet, Request& request);

// Target handler VA 0x00AFFB40 consumes only the common command envelope.
bool BuildSuccess(PacketBuf& destination);
bool BuildFailure(PacketBuf& destination, uint8_t error_code);

}  // namespace set_udp_ip_port_protocol

#endif  // OLDSRV_INFRA_NETWORK_DISPATCHER_SET_UDP_IP_PORT_PROTOCOL_H_
