#include "old_game/progression/career/monster_card_upgrade_command_protocol.h"

#include <new>

#include "common/config.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

namespace monster_card_upgrade_protocol {
namespace {

static_assert(ENUM_CMDPACKET_UPGRADE_CARD == 604,
              "monster-card upgrade command id changed");

bool FinalizeUnavailableCandidate(PacketBuf& packet) {
    const int expected_index = PacketBuf::PACKET_HEADER_SIZE + 2;
    return packet.get_index() == expected_index &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           packet.finalize(true) != 0 && packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

bool ReadUpgradeCardRequest(PacketBuf& packet,
                            UpgradeCardRequest* request) {
    if (!request) {
        return false;
    }

    UpgradeCardRequest candidate = {};
    unsigned char target_space = 0xFFu;
    short target_slot = -1;
    unsigned char material_count = 0u;
    if (packet.get_byte(target_space) != 1 || target_space != 0u ||
        packet.get_short(target_slot) != 1 ||
        packet.get_byte(material_count) != 1 ||
        material_count > kMaximumMaterialCount) {
        return false;
    }
    candidate.target_space = static_cast<uint8_t>(target_space);
    candidate.target_inventory_slot = static_cast<int16_t>(target_slot);
    candidate.material_count = static_cast<uint8_t>(material_count);

    for (unsigned int index = 0u; index < material_count; ++index) {
        unsigned char material_space = 0xFFu;
        short material_slot = -1;
        if (packet.get_byte(material_space) != 1 || material_space != 0u ||
            packet.get_short(material_slot) != 1) {
            return false;
        }
        candidate.materials[index].item_space =
            static_cast<uint8_t>(material_space);
        candidate.materials[index].inventory_slot =
            static_cast<int16_t>(material_slot);
    }
    if (!packet.is_business_read_complete()) {
        return false;
    }

    *request = candidate;
    return true;
}

bool BuildUpgradeCardUnavailableResponse(PacketBuf& destination) {
    return BuildUpgradeCardFailureResponse(destination, kUnavailableError);
}

bool BuildUpgradeCardFailureResponse(PacketBuf& destination,
                                     uint8_t error_code) {
    if (error_code == 0u) return false;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_CMDPACKET,
                              ENUM_CMDPACKET_UPGRADE_CARD) == 1 &&
        candidate->put_byte(0) == 1 &&
        candidate->put_byte(error_code) == 1 &&
        FinalizeUnavailableCandidate(*candidate);
    if (built &&
        destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE) {
        destination.copy(*candidate);
    }
    const bool committed =
        built && destination.is_finallized() &&
        destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
    delete candidate;
    return committed;
}

bool BuildUpgradeCardResultResponse(PacketBuf& destination,
                                    bool attempt_succeeded,
                                    int32_t card_item_id,
                                    uint8_t resulting_grade) {
    if (card_item_id <= 0 || resulting_grade > 4u) return false;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) return false;
    const bool built = candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_CMDPACKET,
                              ENUM_CMDPACKET_UPGRADE_CARD) == 1 &&
        candidate->put_byte(1) == 1 &&
        candidate->put_byte(attempt_succeeded ? 1 : 0) == 1 &&
        candidate->put_int(card_item_id) == 1 &&
        candidate->put_byte(resulting_grade) == 1 &&
        candidate->finalize(true) != 0 && candidate->is_finallized() &&
        candidate->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
    if (built && destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE)
        destination.copy(*candidate);
    const bool committed = built && destination.is_finallized() &&
        destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
    delete candidate;
    return committed;
}

int PublishedSingleCardSuccessPercent(int rarity) {
    // Neople Card Upgrade System (one material): Common100, Uncommon80,
    // Rare60, Unique40, Legendary40. Current CN PVF still owns fee/cap.
    switch (rarity) {
    case oldsrv::config::kEquipmentRarityCommon: return 100;
    case oldsrv::config::kEquipmentRarityUncommon: return 80;
    case oldsrv::config::kEquipmentRarityRare: return 60;
    case oldsrv::config::kEquipmentRarityUnique: return 40;
    case oldsrv::config::kEquipmentRarityLegendary: return 40;
    default: return -1;
    }
}

}  // namespace monster_card_upgrade_protocol
