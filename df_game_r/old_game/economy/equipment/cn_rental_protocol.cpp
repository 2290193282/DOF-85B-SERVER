#include "old_game/economy/equipment/cn_rental_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/cn_only_part3_wire.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/economy/equipment/equipment_rental_notification_protocol.h"

namespace cn_rental_protocol {
namespace {

static_assert(ENUM_CMDPACKET_RENT_EQUIPMENT_ITEM == 805, "CN rental command changed");
static_assert(ENUM_CMDPACKET_CHARGE_RENTPOINT == 806, "CN star command changed");
static_assert(ENUM_CMDPACKET_USE_STACKABLE_ACTION == 516, "CN action command changed");
static_assert(sizeof(int) == sizeof(int32_t), "CN packet dword width changed");
static_assert(sizeof(unsigned int) == sizeof(uint32_t), "CN packet dword width changed");

class CursorRollback {
public:
    explicit CursorRollback(PacketBuf& packet)
        : packet_(packet), index_(packet.get_index()), committed_(false) {}
    ~CursorRollback() { if (!committed_) packet_.set_index(index_); }
    void Commit() { committed_ = true; }
private:
    PacketBuf& packet_;
    int index_;
    bool committed_;
    CursorRollback(const CursorRollback&);
    CursorRollback& operator=(const CursorRollback&);
};

bool ReadableRequest(PacketBuf& packet) {
    const int index = packet.get_index();
    // Incoming bind_packet() buffers are deliberately not finalized. Their
    // get_len() is an outbound-only accessor and returns zero; use the real
    // read boundary, then require is_read_complete() after the 24-byte body.
    return packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           index >= 0 && index <= PacketBuf::PACKET_MAX_SIZE - kRequestBytes &&
           !packet.is_len_end(kRequestBytes) &&
           packet.is_len_end(kRequestBytes + 1);
}

bool ValidEnvelope(bool success, uint8_t error) {
    return success ? error == 0u : error != 0u;
}

bool Commit(PacketGuard& destination, PacketGuard& scratch, int body_bytes) {
    if (!destination.get() || !scratch.get() ||
        scratch.get()->get_index() != PacketBuf::PACKET_HEADER_SIZE + body_bytes ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool PutEnvelope(PacketGuard& packet, bool success, uint8_t error) {
    return packet.put_byte(success ? 1 : 0) == 1 &&
           (success || packet.put_byte(error) == 1);
}

}  // namespace

// Native writer 0x948610: opaque[16], item_id:i32, section/job key:u32.
bool ReadRentRequest(PacketBuf& packet, RentRequest* request) {
    if (!request || !ReadableRequest(packet)) return false;
    CursorRollback rollback(packet);
    char opaque[16];
    int item_id = 0;
    unsigned int key = 0u;
    if (packet.get_binary(opaque, sizeof(opaque)) != 1 ||
        packet.get_int(item_id) != 1 || packet.get_int(key) != 1 ||
        !packet.is_read_complete() || item_id <= 0 ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    RentRequest decoded = { static_cast<int32_t>(item_id), static_cast<uint32_t>(key) };
    *request = decoded;
    rollback.Commit();
    return true;
}

// Native writer 0x943680 only emits UI gold purchases: mode=1, count>0.
bool ReadChargeRequest(PacketBuf& packet, ChargeRequest* request) {
    if (!request || !ReadableRequest(packet)) return false;
    CursorRollback rollback(packet);
    char opaque[16];
    int mode = 0;
    int count = 0;
    if (packet.get_binary(opaque, sizeof(opaque)) != 1 ||
        packet.get_int(mode) != 1 || packet.get_int(count) != 1 ||
        !packet.is_read_complete() || mode != 1 || count <= 0 ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    ChargeRequest decoded = { static_cast<int32_t>(mode), static_cast<int32_t>(count) };
    *request = decoded;
    rollback.Commit();
    return true;
}

bool BuildRentReply(PacketGuard& destination, bool success, uint8_t error,
                    int32_t business_result) {
    if (!destination.get() || !ValidEnvelope(success, error) ||
        (success && (business_result < 0 || business_result > 2))) return false;
    PacketBuf storage;
    PacketGuard scratch(&storage);
    if (scratch.put_header(ENUM_PACKETCLASS_CMDPACKET, ENUM_CMDPACKET_RENT_EQUIPMENT_ITEM) != 1 ||
        !PutEnvelope(scratch, success, error) ||
        (success && (scratch.put_int(0) != 1 || scratch.put_int(business_result) != 1))) return false;
    return Commit(destination, scratch, success ? 9 : 2);
}

bool BuildChargeReply(PacketGuard& destination, bool success, uint8_t error,
                      int32_t mode, int32_t result, int32_t balance) {
    if (!destination.get() || !ValidEnvelope(success, error) ||
        (success && (mode < 0 || mode > 2 || result < 0 || result > 1 || balance < 0))) return false;
    PacketBuf storage;
    PacketGuard scratch(&storage);
    if (scratch.put_header(ENUM_PACKETCLASS_CMDPACKET, ENUM_CMDPACKET_CHARGE_RENTPOINT) != 1 ||
        !PutEnvelope(scratch, success, error) ||
        (success && (scratch.put_int(0) != 1 || scratch.put_int(mode) != 1 ||
                     scratch.put_int(result) != 1 || scratch.put_int(balance) != 1))) return false;
    return Commit(destination, scratch, success ? 17 : 2);
}

bool BuildStarUseReply(PacketGuard& destination, bool success, uint8_t error,
                      int16_t slot, uint8_t item_space) {
    if (!destination.get() || !ValidEnvelope(success, error) || slot < 0) return false;
    PacketBuf storage;
    PacketGuard scratch(&storage);
    if (scratch.put_header(ENUM_PACKETCLASS_CMDPACKET, ENUM_CMDPACKET_USE_STACKABLE_ACTION) != 1 ||
        !cn_only_part3_wire::PutStackableActionResult(
            scratch, success, error, slot, item_space, kStarActionType)) return false;
    return Commit(destination, scratch, success ? 5 : 6);
}

bool BuildSnapshot(PacketGuard& destination, int32_t balance,
                   const RentalRecord* records, size_t count) {
    if (!destination.get() || balance < 0 || count > kMaximumRentalRows ||
        (count != 0u && !records)) return false;
    equipment_rental_protocol::RentalRecord wire[kMaximumRentalRows];
    for (size_t index = 0u; index < count; ++index) {
        if (records[index].item_id <= 0 || records[index].expires_at == 0u) return false;
        for (size_t prior = 0u; prior < index; ++prior)
            if (records[prior].item_id == records[index].item_id) return false;
        wire[index].item_id = records[index].item_id;
        wire[index].rental_value = records[index].expires_at;
    }
    return equipment_rental_protocol::BuildRentalListNotification(
        destination, balance, count == 0u ? 0 : wire, count);
}

}  // namespace cn_rental_protocol
