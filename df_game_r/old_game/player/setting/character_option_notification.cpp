#include "old_game/player/setting/character_option_notification.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/packet_buf.h"
#include "common/manager/common_time_game_option_abi.h"
#include "old_game/player/setting/character_option.h"

#include <cstring>

namespace {

enum {
    kHotkeySlotCount = 96,
    kHotkeySlotBytes = kHotkeySlotCount * 2,
};

static_assert(kHotkeySlotCount == character_option::kHotkeyWireSlotCount,
              "hotkey slot count owner mismatch");
static_assert(kHotkeySlotBytes == character_option::kHotkeyWireSlotBytes,
              "hotkey slot width owner mismatch");

// Generated from the target PVF clientonly/hotkeysystem*.co files by indexing
// each [key] record with its declared slot id. 0x0086 is the client's
// unassigned-key sentinel.
const uint8_t kNormalHotkeySlots[kHotkeySlotBytes] = {
    0x26,0x00,0x25,0x00,0x28,0x00,0x27,0x00,0x58,0x00,0x43,0x00,0x5A,0x00,0x20,0x00,
    0x56,0x00,0x4D,0x00,0x4B,0x00,0x49,0x00,0x4F,0x00,0x71,0x00,0x55,0x00,0x74,0x00,
    0x4E,0x00,0x75,0x00,0x73,0x00,0x70,0x00,0x41,0x00,0x53,0x00,0x44,0x00,0x46,0x00,
    0x47,0x00,0x48,0x00,0x51,0x00,0x57,0x00,0x45,0x00,0x52,0x00,0x54,0x00,0x59,0x00,
    0x31,0x00,0x32,0x00,0x33,0x00,0x34,0x00,0x35,0x00,0x36,0x00,0x86,0x00,0xBE,0x00,
    0x72,0x00,0x76,0x00,0x86,0x00,0x91,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,
    0x1B,0x00,0x50,0x00,0xDB,0x00,0xDD,0x00,0x4C,0x00,0xBA,0x00,0xDE,0x00,0x86,0x00,
    0x86,0x00,0x86,0x00,0x42,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,
    0x86,0x00,0x86,0x00,0x10,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,
    0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x77,0x00,
    0x78,0x00,0x79,0x00,0x7A,0x00,0x7B,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,
    0x09,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0xBF,0x00,0x24,0x00,
};

const uint8_t kCreatorHotkeySlots[kHotkeySlotBytes] = {
    0x57,0x00,0x41,0x00,0x53,0x00,0x44,0x00,0x58,0x00,0x20,0x00,0x5A,0x00,0x86,0x00,
    0x56,0x00,0x4D,0x00,0x4B,0x00,0x49,0x00,0x4F,0x00,0x70,0x00,0x55,0x00,0x74,0x00,
    0x4E,0x00,0x75,0x00,0x73,0x00,0x71,0x00,0x51,0x00,0x45,0x00,0x52,0x00,0x46,0x00,
    0x47,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,
    0x31,0x00,0x32,0x00,0x33,0x00,0x34,0x00,0x35,0x00,0x36,0x00,0x86,0x00,0xBE,0x00,
    0x72,0x00,0x76,0x00,0x86,0x00,0x91,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,
    0x1B,0x00,0x50,0x00,0xDB,0x00,0xDD,0x00,0x4C,0x00,0xBA,0x00,0xDE,0x00,0x86,0x00,
    0x86,0x00,0x86,0x00,0x42,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,
    0x86,0x00,0x86,0x00,0x10,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,
    0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x77,0x00,
    0x78,0x00,0x79,0x00,0x7A,0x00,0x7B,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,
    0x09,0x00,0x12,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x86,0x00,0x24,0x00,
};

bool ProjectLegacyTextHotkeys(const CHotkeyOption& option,
                              unsigned int option_length,
                              uint8_t* destination) {
    if (!destination || !option.isValidText(option_length)) {
        return false;
    }
    unsigned int cursor = 0;
    unsigned int slot = 2;
    while (cursor < option_length && slot < kHotkeySlotCount) {
        while (cursor < option_length && option.bytes_[cursor] != '\t') {
            ++cursor;
        }
        if (cursor == option_length) {
            return false;
        }
        ++cursor;
        bool negative = false;
        if (cursor < option_length && option.bytes_[cursor] == '-') {
            negative = true;
            ++cursor;
        }
        unsigned int value = 0;
        while (cursor < option_length && option.bytes_[cursor] != '\n') {
            value = value * 10u +
                    static_cast<unsigned int>(option.bytes_[cursor] - '0');
            ++cursor;
        }
        if (cursor == option_length) {
            return false;
        }
        ++cursor;
        const uint16_t key = negative ? 0x0086u
                                      : static_cast<uint16_t>(value);
        destination[slot * 2u] = static_cast<uint8_t>(key & 0xffu);
        destination[slot * 2u + 1u] = static_cast<uint8_t>(key >> 8);
        ++slot;
    }
    return true;
}

void ProjectHotkeySlots(uint8_t key_type,
                        const CHotkeyOption& option,
                        unsigned int option_length,
                        uint8_t* destination) {
    const uint8_t* const defaults = key_type == 1u
                                        ? kCreatorHotkeySlots
                                        : kNormalHotkeySlots;
    std::memcpy(destination, defaults, kHotkeySlotBytes);
    if (character_option::IsHotkeyWireSlotPayload(
            option, kHotkeySlotBytes)) {
        std::memcpy(destination, option.bytes_, kHotkeySlotBytes);
        return;
    }
    (void)ProjectLegacyTextHotkeys(option, option_length, destination);
}

}  // namespace

namespace character_option {

bool IsHotkeyWireSlotPayload(const CHotkeyOption& option,
                             unsigned int payload_length) {
    if (payload_length != kHotkeyWireSlotBytes) {
        return false;
    }
    for (unsigned int index = kHotkeyWireSlotBytes;
         index < sizeof(option.bytes_);
         ++index) {
        if (option.bytes_[index] != 0) {
            return false;
        }
    }
    return true;
}

bool IsValidHotkeyOptionPayload(const CHotkeyOption& option,
                                unsigned int payload_length) {
    return IsHotkeyWireSlotPayload(option, payload_length) ||
           option.isValidText(payload_length);
}

bool BuildCharacterOptionNotification(InterfacePacketBuf& packet,
                                      const CharacterOption& option) {
    PacketBuf* const destination = packet.get();
    if (!destination) {
        return false;
    }

    PacketBuf staged;
    if (staged.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_CHARACTER_OPTION) != 1 ||
        staged.put_int(static_cast<int>(sizeof(option.raw_00))) != 1 ||
        staged.put_binary(
            reinterpret_cast<const char*>(option.raw_00),
            static_cast<int>(sizeof(option.raw_00))) != 1 ||
        !staged.finalize(true) ||
        !staged.is_finallized() ||
        staged.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    // Publish only the exact i32(0x200) + 0x200-byte option body.  Any staged
    // write/finalize failure leaves the caller's packet unchanged.
    (void)destination->clear();
    destination->copy(staged);
    return destination->is_finallized() &&
           destination->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           destination->get_len() == staged.get_len();
}

bool BuildCharacterQuestPieceNotification(InterfacePacketBuf& packet,
                                          uint8_t grow_avatar_visible) {
    PacketBuf* const destination = packet.get();
    if (!destination) {
        return false;
    }

    PacketBuf staged;
    if (staged.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_CHARAC_QUEST_PIECE) != 1 ||
        staged.put_byte(static_cast<int>(grow_avatar_visible)) != 1 ||
        !staged.finalize(true) || !staged.is_finallized() ||
        staged.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    (void)destination->clear();
    destination->copy(staged);
    return destination->is_finallized() &&
           destination->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           destination->get_len() == staged.get_len();
}

// CLIENT_IDA_EVIDENCE: HandleNotiHotkeyOption @0x00B44CB0 calls nested
// readers: u8 key_type at 0x00D2BF7D, then a length-prefixed binary at
// 0x00D2D517 whose length must equal 192. The minidump from the empty-body
// implementation faults in that nested Packet_ReadBinary call.
bool BuildHotkeyOptionNotification(InterfacePacketBuf& packet,
                                   uint8_t key_type,
                                   const CHotkeyOption& option,
                                   unsigned int option_length) {
    PacketBuf* const destination = packet.get();
    if (!destination || key_type > 1u) {
        return false;
    }

    uint8_t wire_slots[kHotkeySlotBytes];
    ProjectHotkeySlots(key_type, option, option_length, wire_slots);
    PacketBuf staged;
    if (staged.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_HOTKEY_OPTION) != 1 ||
        staged.put_byte(key_type) != 1 ||
        staged.put_int(kHotkeySlotBytes) != 1 ||
        staged.put_binary(reinterpret_cast<const char*>(wire_slots),
                          kHotkeySlotBytes) != 1 ||
        !staged.finalize(true) || !staged.is_finallized() ||
        staged.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    (void)destination->clear();
    destination->copy(staged);
    return destination->is_finallized() &&
           destination->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           destination->get_len() == staged.get_len();
}

}  // namespace character_option
