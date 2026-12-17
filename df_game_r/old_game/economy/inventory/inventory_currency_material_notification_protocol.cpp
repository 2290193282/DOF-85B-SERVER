#include "old_game/economy/inventory/inventory_currency_material_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace inventory_currency_material_notification_protocol {
namespace {

bool FinalizeAndCommit(PacketGuard& destination, PacketGuard& scratch) {
    if (!destination.get() || !scratch.get() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiUpdateGoldOnly @ 0x00B346C0 reads exactly
// one u16 value and applies it to the current dungeon/player presentation.
bool BuildUpdateGoldOnlyNotification(PacketGuard& destination,
                                     uint16_t gold_value) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_UPDATE_GOLD_ONLY) != 1 ||
        scratch.put_short(static_cast<int>(gold_value)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiAccountMaterialStorageInfo @ 0x008FF5D0
// reads u8 operation, u8 record_count and count repetitions of i32 item id
// plus u32 quantity.  Only operations zero and one have client behavior.
bool BuildAccountMaterialStorageInfoNotification(
    PacketGuard& destination,
    uint8_t operation,
    const AccountMaterialRecord* records,
    size_t record_count) {
    if (!destination.get() || operation > 1u ||
        record_count > kMaximumAccountMaterialRecords ||
        (record_count != 0u && !records)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_ACCOUNT_MATERIAL_STORAGE_INFO) != 1 ||
        scratch.put_byte(static_cast<int>(operation)) != 1 ||
        scratch.put_byte(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (scratch.put_int(records[index].item_template_id) != 1 ||
            scratch.put_int(static_cast<int>(records[index].quantity)) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace inventory_currency_material_notification_protocol
