#include "old_game/world/broadcast/server_notice_notification_protocol.h"

#include <limits.h>
#include <string.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace server_notice_notification_protocol {
namespace {

enum { kMaximumNoticeTextBytes = 2047 };

static_assert(ENUM_NOTIPACKET_SERVER_NOTICE_MESSAGE == 501,
              "SERVER_NOTICE_MESSAGE notification id changed");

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

// CLIENT_IDA_EVIDENCE: handler 0x00B60550 reads kind first.  Kinds 0..3
// consume exactly one length-prefixed encoded string and no other field.
bool BuildServerNoticeTextNotification(PacketGuard& destination,
                                       uint8_t kind,
                                       const char* text_cp936,
                                       size_t text_length) {
    if (!destination.get() || kind > 3u || !text_cp936 ||
        text_length == 0u || text_length > kMaximumNoticeTextBytes ||
        text_length > static_cast<size_t>(INT_MAX) ||
        memchr(text_cp936, '\0', text_length) != 0) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SERVER_NOTICE_MESSAGE) != 1 ||
        scratch.put_byte(static_cast<int>(kind)) != 1 ||
        scratch.put_int(static_cast<int>(text_length)) != 1 ||
        scratch.put_binary(text_cp936, static_cast<int>(text_length)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: kind 4 reads u8 record count and count pairs of i32
// item id and i32 add-info, then reaches the exact tail.
bool BuildServerNoticeRewardNotification(PacketGuard& destination,
                                         const NoticeRewardRecord* records,
                                         size_t record_count) {
    if (!destination.get() || record_count > 0xffu ||
        (record_count != 0u && !records)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SERVER_NOTICE_MESSAGE) != 1 ||
        scratch.put_byte(4) != 1 ||
        scratch.put_byte(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (scratch.put_int(records[index].item_id) != 1 ||
            scratch.put_int(records[index].add_info) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace server_notice_notification_protocol
