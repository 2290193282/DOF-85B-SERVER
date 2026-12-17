#include "old_game/economy/mall/auction_alarm_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

namespace auction_alarm {

static_assert(ENUM_NOTIPACKET_AUCTION_ALARM == 169,
              "auction-alarm notification id changed");

// CLIENT_IDA_EVIDENCE: registered NOTI169 handler VA 0x00B65F00
// consumes u8,u8,i32,i16 followed by the canonical raw RandomOption block.
bool BuildAuctionAlarmNotification(PacketBuf& destination,
                                   uint8_t notification_type,
                                   uint8_t mail_item_type,
                                   int32_t mail_item_id,
                                   int16_t not_loaded_mail_count,
                                   const RandomOption& random_option) {
    PacketBuf scratch;
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_AUCTION_ALARM) != 1 ||
        scratch.put_byte(notification_type) != 1 ||
        scratch.put_byte(mail_item_type) != 1 ||
        scratch.put_int(mail_item_id) != 1 ||
        scratch.put_short(not_loaded_mail_count) != 1) {
        return false;
    }
    random_option.put_packet_random_option(scratch);
    if (scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.copy(scratch);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace auction_alarm
