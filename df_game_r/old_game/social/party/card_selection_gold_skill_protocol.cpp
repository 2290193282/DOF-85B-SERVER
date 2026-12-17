#include "old_game/social/party/card_selection_gold_skill_protocol.h"

#include <new>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

namespace card_selection_gold_skill_protocol {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kGoldSkillSuccessBodyBytes = 1 + kGoldSkillResultByteCount,
    kGoldSkillFailureBodyBytes = 2,
};

static_assert(ENUM_CMDPACKET_SELECT_CARD == 71,
              "card-selection command id changed");
static_assert(ENUM_CMDPACKET_USED_GOLDSKILL == 743,
              "gold-skill command id changed");

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), entry_index_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) {
            packet_.set_index(entry_index_);
        }
    }

    void Commit() { committed_ = true; }

private:
    PacketBuf& packet_;
    int entry_index_;
    bool committed_;

    PacketCursorRollback(const PacketCursorRollback&);
    PacketCursorRollback& operator=(const PacketCursorRollback&);
};

bool FinalizeCandidate(PacketBuf& packet, int expected_body_size) {
    return packet.get_index() ==
               PacketBuf::PACKET_HEADER_SIZE + expected_body_size &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           packet.finalize(true) != 0 && packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

CardSelectionRequest::CardSelectionRequest() : card_type(0), card_index(0) {}

GoldSkillRequest::GoldSkillRequest() : selected_slot(0) {}

bool IsCardSelectionSessionState(int user_state, int move_space) {
    return user_state == 5 && move_space != 1;
}

bool ReadCardSelectionRequest(PacketBuf& packet,
                              CardSelectionRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback rollback(packet);
    unsigned char card_type = 0;
    unsigned char card_index = 0;
    if (packet.get_byte(card_type) != 1 ||
        packet.get_byte(card_index) != 1 ||
        !packet.is_business_read_complete() ||
        card_type >= kOrdinaryCardTypeCount) {
        return false;
    }

    CardSelectionRequest decoded;
    decoded.card_type = static_cast<uint8_t>(card_type);
    decoded.card_index = static_cast<uint8_t>(card_index);
    rollback.Commit();
    *request = decoded;
    return true;
}

bool ReadGoldSkillRequest(PacketBuf& packet, GoldSkillRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback rollback(packet);
    for (int index = 0; index < kGoldSkillReservedByteCount; ++index) {
        unsigned char reserved = 0;
        if (packet.get_byte(reserved) != 1 || reserved != 0u) {
            return false;
        }
    }

    unsigned char selected_slot = 0;
    if (packet.get_byte(selected_slot) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }

    GoldSkillRequest decoded;
    decoded.selected_slot = static_cast<uint8_t>(selected_slot);
    rollback.Commit();
    *request = decoded;
    return true;
}

bool BuildGoldSkillSuccessResponse(
    PacketBuf& destination,
    const uint8_t result[kGoldSkillResultByteCount]) {
    if (!result ||
        kGoldSkillSuccessBodyBytes >
            PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
                kPacketIntegrityReserveBytes) {
        return false;
    }

    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_CMDPACKET,
                              ENUM_CMDPACKET_USED_GOLDSKILL) == 1 &&
        candidate->put_byte(1) == 1 &&
        candidate->put_binary(
            reinterpret_cast<const char*>(result),
            kGoldSkillResultByteCount) == 1 &&
        FinalizeCandidate(*candidate, kGoldSkillSuccessBodyBytes);
    if (built) {
        destination.clear();
        destination.copy(*candidate);
    }
    delete candidate;
    return built && destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool BuildGoldSkillFailureResponse(PacketBuf& destination,
                                   uint8_t error_code) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_CMDPACKET,
                              ENUM_CMDPACKET_USED_GOLDSKILL) == 1 &&
        candidate->put_byte(0) == 1 &&
        candidate->put_byte(static_cast<int>(error_code)) == 1 &&
        FinalizeCandidate(*candidate, kGoldSkillFailureBodyBytes);
    if (built) {
        destination.clear();
        destination.copy(*candidate);
    }
    delete candidate;
    return built && destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool IsGoldSkillTransactionAvailable() { return false; }

}  // namespace card_selection_gold_skill_protocol
