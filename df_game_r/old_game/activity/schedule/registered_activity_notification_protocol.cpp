#include "old_game/activity/schedule/registered_activity_notification_protocol.h"

#include <string.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace registered_activity_protocol {
namespace {
bool Finish(PacketGuard& out, PacketGuard& p) {
    if (!out.get() || p.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        p.finalize(true) == 0 || !p.is_finallized()) return false;
    out.get()->copy(*p.get());
    return out.is_finallized() &&
           out.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}
bool PutLp(PacketGuard& p, const char* text, size_t length, size_t maximum) {
    return length <= maximum &&
           (length == 0u || (text && !memchr(text, '\0', length))) &&
           p.put_int(static_cast<int>(length)) == 1 &&
           (length == 0u || p.put_binary(text, static_cast<int>(length)) == 1);
}
bool BuildI32(PacketGuard& out, int id, int32_t value) {
    PacketBuf s; PacketGuard p(&s);
    if (!out.get() || p.put_header(0, id) != 1 || p.put_int(value) != 1)
        return false;
    return Finish(out, p);
}
bool BuildU8(PacketGuard& out, int id, uint8_t value) {
    PacketBuf s; PacketGuard p(&s);
    if (!out.get() || p.put_header(0, id) != 1 ||
        p.put_byte(static_cast<int>(value)) != 1) return false;
    return Finish(out, p);
}
bool BuildEmpty(PacketGuard& out, int id) {
    PacketBuf s; PacketGuard p(&s);
    if (!out.get() || p.put_header(0, id) != 1) return false;
    return Finish(out, p);
}
}

bool BuildServerBroadcastTimeMessageNotification(
    PacketGuard& out, int32_t value, const char* first, size_t first_len,
    const char* second, size_t second_len) {
    PacketBuf s; PacketGuard p(&s);
    if (!out.get() || p.put_header(0,
          ENUM_NOTIPACKET_SERVER_BROADCAST_TIME_MESSAGE) != 1 ||
        p.put_int(value) != 1 || !PutLp(p, first, first_len, 511u) ||
        !PutLp(p, second, second_len, 511u)) return false;
    return Finish(out, p);
}
bool BuildEventLoginAndGiftNotification(PacketGuard& out, int32_t value) {
    return BuildI32(out, ENUM_NOTIPACKET_EVENT_LOGIN_AND_GIFT, value);
}
bool BuildEventPlantTreeNotification(PacketGuard& out, int32_t value) {
    return BuildI32(out, ENUM_NOTIPACKET_EVENT_PLANT_TREE, value);
}
bool BuildChristmasPackagesPurchaseCountNotification(PacketGuard& out,
                                                     uint16_t count) {
    PacketBuf s; PacketGuard p(&s);
    if (!out.get() || p.put_header(0,
          ENUM_NOTIPACKET_CHRISTMAS_PACKAGES_PURCHASE_COUNT) != 1 ||
        p.put_short(static_cast<int>(count)) != 1) return false;
    return Finish(out, p);
}
bool BuildAcceptDevilQuestNotification(PacketGuard& out, int32_t state) {
    return BuildI32(out, ENUM_NOTIPACKET_ACCEPT_DEVIL_QUEST, state);
}
bool BuildFirstTimeLoginNotification(PacketGuard& out) {
    return BuildEmpty(out, ENUM_NOTIPACKET_FIRST_TIME_LOGIN);
}
bool BuildDailyRewardLoginNotification(PacketGuard& out, uint8_t index) {
    return BuildU8(out, ENUM_NOTIPACKET_DAILY_REWARD_LOGIN, index);
}
bool BuildHitBallSeedNotification(PacketGuard& out, int32_t seed) {
    return BuildI32(out, ENUM_NOTIPACKET_HIT_BALL_SEED, seed);
}
bool BuildPunishShowTipsNotification(PacketGuard& out,
    const uint8_t* title, size_t title_len,
    const char* detail, size_t detail_len) {
    if (!title || title_len < 2u || title_len > 1024u ||
        (title_len & 1u) || title[title_len-2] || title[title_len-1] ||
        !detail || detail_len == 0u || detail_len > 1024u ||
        memchr(detail, '\0', detail_len)) return false;
    PacketBuf s; PacketGuard p(&s);
    if (!out.get() || p.put_header(0, ENUM_NOTIPACKET_PUNISH_SHOW_TIPS) != 1 ||
        p.put_int(static_cast<int>(title_len)) != 1 ||
        p.put_binary(reinterpret_cast<const char*>(title),
                     static_cast<int>(title_len)) != 1 ||
        p.put_int(static_cast<int>(detail_len)) != 1 ||
        p.put_binary(detail, static_cast<int>(detail_len)) != 1) return false;
    return Finish(out, p);
}
bool BuildPuzzleStateInfoNotification(PacketGuard& out,
                                      const PuzzleState& state) {
    PacketBuf s; PacketGuard p(&s);
    if (!out.get() || p.put_header(0, ENUM_NOTIPACKET_PUZZLE_STATE_INFO) != 1 ||
        p.put_binary(reinterpret_cast<const char*>(state.bytes), 8) != 1)
        return false;
    return Finish(out, p);
}
bool BuildFirstLoginInfoNotification(PacketGuard& out,
                                     uint8_t kind, uint8_t value) {
    PacketBuf s; PacketGuard p(&s);
    if (!out.get() || p.put_header(0, ENUM_NOTIPACKET_FIRST_LOGIN_INFO) != 1 ||
        p.put_byte(kind) != 1 || p.put_byte(value) != 1) return false;
    return Finish(out, p);
}
bool BuildEventReturnUserInfoNotification(PacketGuard& out,
                                          uint8_t enabled, int32_t value) {
    PacketBuf s; PacketGuard p(&s);
    if (!out.get() || p.put_header(0,
          ENUM_NOTIPACKET_EVENT_RETURN_USER_INFO) != 1 ||
        p.put_byte(enabled) != 1 || p.put_int(value) != 1) return false;
    return Finish(out, p);
}
}  // namespace registered_activity_protocol
