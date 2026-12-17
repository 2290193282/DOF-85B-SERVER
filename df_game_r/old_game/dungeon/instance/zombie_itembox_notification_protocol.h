#ifndef OLDSRV_OLD_GAME_DUNGEON_INSTANCE_ZOMBIE_ITEMBOX_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_INSTANCE_ZOMBIE_ITEMBOX_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

#include <new>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

namespace ZombieItemBox {
namespace notification_protocol_detail {

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), entry_index_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) packet_.set_index(entry_index_);
    }

    void Commit() { committed_ = true; }

private:
    PacketBuf& packet_;
    int entry_index_;
    bool committed_;

    PacketCursorRollback(const PacketCursorRollback&);
    PacketCursorRollback& operator=(const PacketCursorRollback&);
};

inline PacketBuf* BeginNotification(ENUM_NOTIPACKET packet_id) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate || candidate->clear() == 0 ||
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) != 1) {
        delete candidate;
        return 0;
    }
    return candidate;
}

inline bool FinishNotification(PacketGuard& destination,
                               PacketBuf* candidate,
                               int expected_body_size,
                               bool fields_written) {
    bool built = candidate && fields_written &&
                 candidate->get_index() ==
                     PacketBuf::PACKET_HEADER_SIZE + expected_body_size &&
                 candidate->getLastError() ==
                     PacketBuf::PACKETBUF_ERROR_NONE &&
                 candidate->finalize(true) != 0 &&
                 candidate->is_finallized() &&
                 candidate->getLastError() ==
                     PacketBuf::PACKETBUF_ERROR_NONE;
    PacketBuf* const destination_buffer = destination.get();
    if (built && destination_buffer) {
        destination.clear();
        destination_buffer->copy(*candidate);
        built = destination.is_finallized() &&
                destination.get_index() ==
                    PacketBuf::PACKET_HEADER_SIZE + expected_body_size &&
                destination.getLastError() ==
                    PacketBuf::PACKETBUF_ERROR_NONE;
    } else {
        built = false;
    }
    delete candidate;
    return built;
}

}  // namespace notification_protocol_detail

static_assert(sizeof(uint32_t) == 4u,
              "Zombie item-box u32 wire width changed");
static_assert(sizeof(uint16_t) == 2u,
              "Zombie item-box u16 wire width changed");
static_assert(ENUM_NOTIPACKET_GET_ITEMBOX == 474,
              "Zombie item-box claimed notification id changed");
static_assert(ENUM_NOTIPACKET_GENERATE_ITEMBOX == 475,
              "Zombie item-box generated notification id changed");

struct GetItemBoxNotification {
    GetItemBoxNotification() : runtime_itembox_uid(0) {}

    uint32_t runtime_itembox_uid;
};

struct GenerateItemBoxNotification {
    GenerateItemBoxNotification()
        : runtime_itembox_uid(0), passive_template_id(0), grid_x(0),
          grid_y(0), world_x(0), world_y(0) {}

    uint32_t runtime_itembox_uid;
    uint32_t passive_template_id;
    uint16_t grid_x;
    uint16_t grid_y;
    uint16_t world_x;
    uint16_t world_y;
};

// Target NOTI474 consumes exactly one u32 runtime identity.  Failure restores
// the PacketBuf cursor and leaves output unchanged.
inline bool ReadGetItemBoxNotification(
    PacketBuf& packet,
    GetItemBoxNotification* notification) {
    if (!notification) return false;

    notification_protocol_detail::PacketCursorRollback rollback(packet);
    unsigned int runtime_itembox_uid = 0;
    if (packet.get_int(runtime_itembox_uid) != 1 ||
        !packet.is_read_complete()) {
        return false;
    }

    GetItemBoxNotification decoded;
    decoded.runtime_itembox_uid = static_cast<uint32_t>(runtime_itembox_uid);
    rollback.Commit();
    *notification = decoded;
    return true;
}

// Target NOTI475 consumes two u32 identities, four u16 coordinates and one
// required reserved-zero u16.  The reserved field is validated but not
// exposed as mutable business state.
inline bool ReadGenerateItemBoxNotification(
    PacketBuf& packet,
    GenerateItemBoxNotification* notification) {
    if (!notification) return false;

    notification_protocol_detail::PacketCursorRollback rollback(packet);
    unsigned int runtime_itembox_uid = 0;
    unsigned int passive_template_id = 0;
    unsigned short grid_x = 0;
    unsigned short grid_y = 0;
    unsigned short world_x = 0;
    unsigned short world_y = 0;
    unsigned short reserved_zero = 0;
    if (packet.get_int(runtime_itembox_uid) != 1 ||
        packet.get_int(passive_template_id) != 1 ||
        packet.get_short(grid_x) != 1 || packet.get_short(grid_y) != 1 ||
        packet.get_short(world_x) != 1 || packet.get_short(world_y) != 1 ||
        packet.get_short(reserved_zero) != 1 || reserved_zero != 0u ||
        !packet.is_read_complete()) {
        return false;
    }

    GenerateItemBoxNotification decoded;
    decoded.runtime_itembox_uid =
        static_cast<uint32_t>(runtime_itembox_uid);
    decoded.passive_template_id =
        static_cast<uint32_t>(passive_template_id);
    decoded.grid_x = static_cast<uint16_t>(grid_x);
    decoded.grid_y = static_cast<uint16_t>(grid_y);
    decoded.world_x = static_cast<uint16_t>(world_x);
    decoded.world_y = static_cast<uint16_t>(world_y);
    rollback.Commit();
    *notification = decoded;
    return true;
}

// NOTI474: exact target12 body is one u32 runtime item-box identity.
inline bool BuildGetItemBoxNotification(PacketGuard& destination,
                                        uint32_t runtime_itembox_uid) {
    PacketBuf* const candidate =
        notification_protocol_detail::BeginNotification(
            ENUM_NOTIPACKET_GET_ITEMBOX);
    const bool written = candidate &&
                         candidate->put_int(
                             static_cast<int>(runtime_itembox_uid)) == 1;
    return notification_protocol_detail::FinishNotification(
        destination, candidate, 4, written);
}

// NOTI475: exact target12 body is two u32 fields, four u16 coordinates,
// then one fixed reserved-zero u16.  The reserved field is intentionally not
// caller-controlled, so a producer cannot publish an unproven extension.
inline bool BuildGenerateItemBoxNotification(PacketGuard& destination,
                                             uint32_t runtime_itembox_uid,
                                             uint32_t passive_template_id,
                                             uint16_t grid_x,
                                             uint16_t grid_y,
                                             uint16_t world_x,
                                             uint16_t world_y) {
    PacketBuf* const candidate =
        notification_protocol_detail::BeginNotification(
            ENUM_NOTIPACKET_GENERATE_ITEMBOX);
    const bool written = candidate &&
                         candidate->put_int(static_cast<int>(
                             runtime_itembox_uid)) == 1 &&
                         candidate->put_int(static_cast<int>(
                             passive_template_id)) == 1 &&
                         candidate->put_short(grid_x) == 1 &&
                         candidate->put_short(grid_y) == 1 &&
                         candidate->put_short(world_x) == 1 &&
                         candidate->put_short(world_y) == 1 &&
                         candidate->put_short(0) == 1;
    return notification_protocol_detail::FinishNotification(
        destination, candidate, 18, written);
}

}  // namespace ZombieItemBox

#endif  // OLDSRV_OLD_GAME_DUNGEON_INSTANCE_ZOMBIE_ITEMBOX_NOTIFICATION_PROTOCOL_H_
