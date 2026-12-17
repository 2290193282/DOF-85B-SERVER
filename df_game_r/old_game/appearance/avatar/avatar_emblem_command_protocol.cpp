#include "old_game/appearance/avatar/avatar_emblem_command_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <limits.h>
#include <new>

namespace avatar_emblem_command_protocol {
namespace {

static_assert(ENUM_CMDPACKET_USE_EMBLEM == 201,
              "use-emblem command id changed");
static_assert(ENUM_CMDPACKET_DISJOINT_AVATAR == 202,
              "disjoint-avatar command id changed");
static_assert(ENUM_CMDPACKET_ADD_AVATAR_SOCKET == 206,
              "add-avatar-socket command id changed");

bool BeginCommand(PacketBuf& packet, int command) {
    return packet.clear() != 0 &&
           packet.put_header(ENUM_PACKETCLASS_CMDPACKET, command) == 1;
}

bool FinalizeCandidate(PacketBuf& packet) {
    return packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           packet.finalize(true) != 0 && packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitCandidate(PacketBuf& destination, const PacketBuf& candidate) {
    // PacketBuf::copy is the no-fail content publication primitive and
    // deliberately preserves the destination error flag.  Gate that flag
    // before copying; do not clear the destination after the scratch frame is
    // complete, because a faulting clear would violate failure atomicity.
    if (destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.copy(candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

template <typename Writer>
bool BuildCandidate(PacketBuf& destination, const Writer& writer) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built = writer(*candidate) && FinalizeCandidate(*candidate);
    const bool committed = built && CommitCandidate(destination, *candidate);
    delete candidate;
    return committed;
}

struct UseEmblemSuccessWriter {
    const UseEmblemMaterialResult* materials;
    size_t material_count;

    bool operator()(PacketBuf& packet) const {
        bool wrote = BeginCommand(packet, ENUM_CMDPACKET_USE_EMBLEM) &&
                     packet.put_byte(1) == 1 &&
                     packet.put_byte(static_cast<int>(material_count)) == 1;
        for (size_t index = 0u; wrote && index < material_count; ++index) {
            wrote = packet.put_short(materials[index].material_slot) == 1 &&
                    packet.put_int(materials[index].remaining_count) == 1;
        }
        return wrote;
    }
};

struct DisjointAvatarSuccessWriter {
    uint16_t avatar_slot;
    const DisjointAvatarItemResult* items;
    size_t item_count;

    bool operator()(PacketBuf& packet) const {
        bool wrote = BeginCommand(packet, ENUM_CMDPACKET_DISJOINT_AVATAR) &&
                     packet.put_byte(1) == 1 &&
                     packet.put_short(avatar_slot) == 1 &&
                     packet.put_short(static_cast<int>(item_count)) == 1;
        for (size_t index = 0u; wrote && index < item_count; ++index) {
            wrote = packet.put_short(items[index].inventory_slot) == 1 &&
                    packet.put_int(items[index].item_id) == 1 &&
                    packet.put_int(items[index].count) == 1;
        }
        return wrote;
    }
};

struct AddAvatarSocketSuccessWriter {
    uint16_t avatar_slot;
    uint16_t material_slot;

    bool operator()(PacketBuf& packet) const {
        return BeginCommand(packet, ENUM_CMDPACKET_ADD_AVATAR_SOCKET) &&
               packet.put_byte(1) == 1 &&
               packet.put_short(avatar_slot) == 1 &&
               packet.put_short(material_slot) == 1;
    }
};

}  // namespace

bool ReadUseEmblemRequest(PacketBuf& packet, UseEmblemRequest& request) {
    UseEmblemRequest candidate = {};
    if (packet.get_short(candidate.avatar_slot) != 1 ||
        packet.get_int(candidate.avatar_item_id) != 1 ||
        packet.get_byte(candidate.material_count) != 1 ||
        candidate.material_count == 0u ||
        candidate.material_count > kMaximumUseEmblemCount) {
        return false;
    }
    for (unsigned int index = 0u;
         index < candidate.material_count;
         ++index) {
        UseEmblemMaterialRequest& material = candidate.materials[index];
        if (packet.get_short(material.material_slot) != 1 ||
            packet.get_int(material.emblem_item_id) != 1 ||
            packet.get_byte(material.target_socket) != 1) {
            return false;
        }
    }
    if (!packet.is_business_read_complete()) {
        return false;
    }
    request = candidate;
    return true;
}

bool ReadDisjointAvatarRequest(PacketBuf& packet,
                               DisjointAvatarRequest& request) {
    DisjointAvatarRequest candidate = {};
    if (packet.get_short(candidate.avatar_slot) != 1 ||
        packet.get_int(candidate.avatar_item_id) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    request = candidate;
    return true;
}

bool ReadAddAvatarSocketRequest(PacketBuf& packet,
                                AddAvatarSocketRequest& request) {
    AddAvatarSocketRequest candidate = {};
    if (packet.get_short(candidate.avatar_slot) != 1 ||
        packet.get_int(candidate.avatar_item_id) != 1 ||
        packet.get_short(candidate.material_slot) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    request = candidate;
    return true;
}

bool BuildUseEmblemSuccess(PacketBuf& destination,
                           const UseEmblemMaterialResult* materials,
                           size_t material_count) {
    if (!materials || material_count == 0u ||
        material_count > kMaximumUseEmblemCount ||
        material_count > UCHAR_MAX) {
        return false;
    }
    const UseEmblemSuccessWriter writer = {materials, material_count};
    return BuildCandidate(destination, writer);
}

bool BuildDisjointAvatarSuccess(PacketBuf& destination,
                                uint16_t avatar_slot,
                                const DisjointAvatarItemResult* items,
                                size_t item_count) {
    if ((item_count != 0u && !items) || item_count > USHRT_MAX) {
        return false;
    }
    const DisjointAvatarSuccessWriter writer = {
        avatar_slot, items, item_count};
    return BuildCandidate(destination, writer);
}

bool BuildAddAvatarSocketSuccess(PacketBuf& destination,
                                 uint16_t avatar_slot,
                                 uint16_t material_slot) {
    const AddAvatarSocketSuccessWriter writer = {
        avatar_slot, material_slot};
    return BuildCandidate(destination, writer);
}

}  // namespace avatar_emblem_command_protocol
