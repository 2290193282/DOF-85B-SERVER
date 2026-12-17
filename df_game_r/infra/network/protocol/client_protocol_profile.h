#ifndef OLDSRV_INFRA_NETWORK_PROTOCOL_CLIENT_PROTOCOL_PROFILE_H_
#define OLDSRV_INFRA_NETWORK_PROTOCOL_CLIENT_PROTOCOL_PROFILE_H_

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/PacketHeader.h"

namespace oldsrv {
namespace protocol {

// This build has one current-CN wire policy. Business dispatchers use semantic
// packet names; neither payload lengths nor parse failures select an older
// client profile. Legitimate CN subcommands and scene variants are decoded by
// their own packet-specific contracts, not by cross-version fallback.
class ClientProtocolProfile {
public:
    enum {
        kWireCommandCount = ENUM_CMDPACKET_END,
        kWrappedCommandPacketClass = 2,
    };

    int wireCommandCount() const {
        return kWireCommandCount;
    }

    bool acceptsInboundCommandClass(ENUM_PACKETCLASS packet_class) const {
        return packet_class == ENUM_PACKETCLASS_CMDPACKET ||
               static_cast<unsigned int>(packet_class) ==
                   kWrappedCommandPacketClass;
    }

};

inline const ClientProtocolProfile& ActiveClientProtocolProfile() {
    static const ClientProtocolProfile profile;
    return profile;
}

}  // namespace protocol
}  // namespace oldsrv

#endif  // OLDSRV_INFRA_NETWORK_PROTOCOL_CLIENT_PROTOCOL_PROFILE_H_
