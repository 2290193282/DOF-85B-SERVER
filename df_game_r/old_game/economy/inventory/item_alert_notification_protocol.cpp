#include "old_game/economy/inventory/item_alert_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace item_alert {
namespace {

static_assert(ENUM_NOTIPACKET_CHECK_PICK_UP_RANDOM_OPTION_ITEM == 370,
              "CHECK_PICK_UP_RANDOM_OPTION_ITEM notification id changed");
static_assert(ENUM_NOTIPACKET_EVENT_ITEM_MAIL_ALRAM_TOOLTIP_ == 430,
              "EVENT_ITEM_MAIL_ALRAM_TOOLTIP notification id changed");
static_assert(ENUM_NOTIPACKET_MULTIBOX_FAIL_CNT_OVER == 455,
              "MULTIBOX_FAIL_CNT_OVER notification id changed");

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

bool BuildEmptyItemAlertNotification(PacketGuard& destination,
                                     ENUM_NOTIPACKET packet_id) {
    if (!destination.get()) return false;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered NOTI370 handler at VA 0x00B461C0
// reads exactly one byte and performs no later packet read.
bool BuildCheckPickUpRandomOptionItemNotification(PacketGuard& destination,
                                                   uint8_t opaque_status) {
    if (!destination.get()) return false;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_CHECK_PICK_UP_RANDOM_OPTION_ITEM) != 1 ||
        scratch.put_byte(opaque_status) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: registered NOTI430 handler at VA 0x00DA56F0
// consumes no packet-specific body bytes.
bool BuildEventItemMailAlarmTooltipNotification(PacketGuard& destination) {
    return BuildEmptyItemAlertNotification(
        destination, ENUM_NOTIPACKET_EVENT_ITEM_MAIL_ALRAM_TOOLTIP_);
}

// CLIENT_IDA_EVIDENCE: registered NOTI455 handler at VA 0x00B45CB0
// consumes no packet-specific body bytes.
bool BuildMultiboxFailCountOverNotification(PacketGuard& destination) {
    return BuildEmptyItemAlertNotification(
        destination, ENUM_NOTIPACKET_MULTIBOX_FAIL_CNT_OVER);
}

}  // namespace item_alert
