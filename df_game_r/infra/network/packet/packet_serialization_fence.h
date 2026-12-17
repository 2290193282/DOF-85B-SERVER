#ifndef OLDSRV_PROTOCOL_PACKET_SERIALIZATION_FENCE_H_
#define OLDSRV_PROTOCOL_PACKET_SERIALIZATION_FENCE_H_

namespace packet_serialization_fence {

// PacketBuf::finalize historically does not inspect last_error_.  All
// InterfacePacketBuf/PacketGuard producers must fail closed after either a
// physical write error or a semantic serializer error.
inline bool CanFinalize(int last_error) {
    return last_error == 0;
}

// The legacy Chronicle writer has an unusual contract: an ordinary item with
// no Chronicle attributes writes the required zero count and returns 0, while
// an invalid attributed item can also return 0 without writing that count.
// The cursor advance is therefore the authoritative success observation for
// that prefix; the following standard tail retains its normal 1/0 contract.
template <typename PacketType,
          typename ChronicleWriter,
          typename StandardTailWriter>
bool WriteFullEquipmentItemTail(PacketType& packet,
                                ChronicleWriter write_chronicle,
                                StandardTailWriter write_standard_tail) {
    const int chronicle_begin = packet.get_index();
    (void)write_chronicle();
    if (!CanFinalize(packet.getLastError()) ||
        packet.get_index() <= chronicle_begin) {
        return false;
    }
    return write_standard_tail() == 1 &&
           CanFinalize(packet.getLastError());
}

}  // namespace packet_serialization_fence

#endif  // OLDSRV_PROTOCOL_PACKET_SERIALIZATION_FENCE_H_
