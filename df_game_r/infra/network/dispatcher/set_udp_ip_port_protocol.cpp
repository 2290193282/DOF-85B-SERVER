#include "infra/network/dispatcher/set_udp_ip_port_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace set_udp_ip_port_protocol {
namespace {

enum { kCommandId = 2 };
enum {
    kEndpointPrefixBytes = 15,
};

static_assert(ENUM_CMDPACKET_SET_UDP_IP_PORT == kCommandId,
              "set-UDP-IP-port command id changed");

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), begin_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) {
            packet_.set_index(begin_);
        }
    }

    void commit() { committed_ = true; }

private:
    PacketBuf& packet_;
    int begin_;
    bool committed_;
};

bool FinalizeAndCommit(PacketBuf& destination,
                       PacketBuf* candidate,
                       int body_size) {
    if (!candidate ||
        candidate->get_index() != PacketBuf::PACKET_HEADER_SIZE + body_size ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate->finalize(true) == 0 || !candidate->is_finallized() ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.copy(*candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool BuildEnvelope(PacketBuf& destination,
                   bool success,
                   uint8_t error_code) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = candidate->clear() != 0 &&
                 candidate->put_header(ENUM_PACKETCLASS_CMDPACKET,
                                       kCommandId) == 1 &&
                 candidate->put_byte(success ? 1 : 0) == 1;
    int body_size = 1;
    if (built && !success) {
        built = candidate->put_byte(error_code) == 1;
        body_size = 2;
    }
    if (built) {
        built = FinalizeAndCommit(destination, candidate, body_size);
    }
    delete candidate;
    return built;
}

}  // namespace

bool ReadRequest(PacketBuf& packet, Request& request) {
    PacketCursorRollback cursor(packet);
    Request candidate = {};
    const int prefix_begin = packet.get_index();
    if (packet.get_byte(candidate.nat_type) != 1 ||
        packet.get_int(candidate.inner_ip) != 1 ||
        packet.get_int(candidate.nat_ip) != 1 ||
        packet.get_short(candidate.nat_port) != 1 ||
        packet.get_int(candidate.mtu) != 1 ||
        packet.get_index() != prefix_begin + kEndpointPrefixBytes) {
        return false;
    }

    if (packet.get_binary(reinterpret_cast<char*>(candidate.opaque_identity),
                          kOpaqueIdentityBytes) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    candidate.opaque_identity_length = kOpaqueIdentityBytes;
    cursor.commit();
    request = candidate;
    return true;
}

bool BuildSuccess(PacketBuf& destination) {
    return BuildEnvelope(destination, true, 0u);
}

bool BuildFailure(PacketBuf& destination, uint8_t error_code) {
    return BuildEnvelope(destination, false, error_code);
}

}  // namespace set_udp_ip_port_protocol
