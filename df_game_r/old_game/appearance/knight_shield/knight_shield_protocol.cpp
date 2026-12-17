#include "old_game/appearance/knight_shield/knight_shield_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>


namespace knight_shield {
namespace {

static_assert(ENUM_CMDPACKET_CHANGE_DECK_INFO == 658,
              "Knight shield deck command id changed");
static_assert(ENUM_NOTIPACKET_SEND_DECK_INFO == 579,
              "Knight shield deck notification id changed");

bool FinalizeCandidate(PacketBuf& candidate) {
    return candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           candidate.finalize(true) != 0 && candidate.is_finallized() &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitCandidate(PacketBuf& destination, PacketBuf& candidate) {
    PacketBuf backup;
    backup.copy(destination);
    const int original_error = destination.getLastError();
    if (destination.clear() == 0) {
        destination.copy(backup);
        destination.setLastError(
            static_cast<PacketBuf::PACKETBUF_ERROR_TYPE>(original_error));
        return false;
    }
    destination.copy(candidate);
    destination.setLastError(PacketBuf::PACKETBUF_ERROR_NONE);
    if (destination.is_finallized() &&
        destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
        destination.get_len() == candidate.get_len()) {
        return true;
    }
    destination.copy(backup);
    destination.setLastError(
        static_cast<PacketBuf::PACKETBUF_ERROR_TYPE>(original_error));
    return false;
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

bool WriteDeck(PacketBuf& packet, const Deck& deck) {
    if (!IsWellFormedDeck(deck)) {
        return false;
    }
    for (int slot = 0; slot < kDeckSlotCount; ++slot) {
        if (packet.put_int(static_cast<int>(deck.item_ids[slot])) != 1) {
            return false;
        }
    }
    return true;
}

struct ChangeSuccessWriter {
    explicit ChangeSuccessWriter(const Deck& value) : deck(value) {}

    bool operator()(PacketBuf& packet) const {
        return packet.clear() != 0 &&
               packet.put_header(ENUM_PACKETCLASS_CMDPACKET,
                                 ENUM_CMDPACKET_CHANGE_DECK_INFO) == 1 &&
               packet.put_byte(1) == 1 && packet.put_byte(0) == 1 &&
               WriteDeck(packet, deck);
    }

    const Deck& deck;
};

struct ChangeFailureWriter {
    explicit ChangeFailureWriter(uint8_t value) : error_code(value) {}

    bool operator()(PacketBuf& packet) const {
        return packet.clear() != 0 &&
               packet.put_header(ENUM_PACKETCLASS_CMDPACKET,
                                 ENUM_CMDPACKET_CHANGE_DECK_INFO) == 1 &&
               packet.put_byte(0) == 1 &&
               packet.put_byte(static_cast<int>(error_code)) == 1;
    }

    uint8_t error_code;
};

struct NotificationWriter {
    explicit NotificationWriter(const Deck& value) : deck(value) {}

    bool operator()(PacketBuf& packet) const {
        return packet.clear() != 0 &&
               packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                                 ENUM_NOTIPACKET_SEND_DECK_INFO) == 1 &&
               WriteDeck(packet, deck);
    }

    const Deck& deck;
};

}  // namespace

DeckChangeReadResult ReadDeckChangeRequest(PacketBuf& packet, Deck& deck) {
    const int starting_index = packet.get_index();
    Deck candidate;
    for (int slot = 0; slot < kDeckSlotCount; ++slot) {
        int value = 0;
        if (packet.get_int(value) != 1) {
            packet.set_index(starting_index);
            return DECK_CHANGE_READ_MISSING_SLOT;
        }
        candidate.item_ids[slot] = static_cast<int32_t>(value);
    }
    if (!packet.is_business_read_complete()) {
        packet.set_index(starting_index);
        return DECK_CHANGE_READ_TRAILING_DATA;
    }
    deck = candidate;
    return DECK_CHANGE_READ_SUCCESS;
}

bool BuildDeckChangeSuccess(PacketBuf& destination, const Deck& deck) {
    return BuildCandidate(destination, ChangeSuccessWriter(deck));
}

bool BuildDeckChangeFailure(PacketBuf& destination, uint8_t error_code) {
    return error_code != 0u &&
           BuildCandidate(destination, ChangeFailureWriter(error_code));
}

bool BuildDeckInfoNotification(PacketBuf& destination, const Deck& deck) {
    return BuildCandidate(destination, NotificationWriter(deck));
}

}  // namespace knight_shield
