#include "old_game/social/party/special_team_notification_protocol.h"

#include <string.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace special_team_protocol {
namespace {
enum { kMaximumMemberNameBytes = 259 };
bool Finish(PacketGuard& out, PacketGuard& p) {
    if (!out.get() || p.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        p.finalize(true) == 0 || !p.is_finallized()) return false;
    out.get()->copy(*p.get());
    return out.is_finallized() &&
           out.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}
bool ValidMember(const Member& m) {
    return m.name_length <= kMaximumMemberNameBytes &&
           (m.name_length == 0u ||
            (m.name && !memchr(m.name, '\0', m.name_length)));
}
}
bool BuildMovingChannelSelectingSceneNotification(PacketGuard& out) {
    PacketBuf s; PacketGuard p(&s);
    if (!out.get() ||
        p.put_header(ENUM_PACKETCLASS_NOTIPACKET,
          ENUM_NOTIPACKET_REQUEST_MOVING_CHANNEL_SELECTING_SCENE) != 1)
        return false;
    return Finish(out, p);
}
bool BuildSpTeamInfoNotification(PacketGuard& out, const Team* teams,
                                 size_t count) {
    if (!out.get() || count > 0xffu || (count && !teams)) return false;
    for (size_t i = 0; i < count; ++i)
        for (size_t j = 0; j < 3u; ++j)
            if (!ValidMember(teams[i].members[j])) return false;
    PacketBuf s; PacketGuard p(&s);
    if (p.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                     ENUM_NOTIPACKET_SP_TEAM_INFO) != 1 ||
        p.put_byte(static_cast<int>(count)) != 1) return false;
    for (size_t i = 0; i < count; ++i) {
        if (p.put_int(teams[i].team_id) != 1 ||
            p.put_short(static_cast<int>(teams[i].team_value)) != 1)
            return false;
        for (size_t j = 0; j < 3u; ++j) {
            const Member& m = teams[i].members[j];
            if (p.put_byte(static_cast<int>(m.state)) != 1 ||
                p.put_int(m.value) != 1 ||
                p.put_int(static_cast<int>(m.name_length)) != 1 ||
                (m.name_length &&
                 p.put_binary(m.name, static_cast<int>(m.name_length)) != 1))
                return false;
        }
    }
    return Finish(out, p);
}
bool BuildUpdateSpTeamInfoNotification(PacketGuard& out, int32_t team_id,
                                       uint16_t value, uint8_t flag) {
    PacketBuf s; PacketGuard p(&s);
    if (!out.get() ||
        p.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                     ENUM_NOTIPACKET_UPDATE_SP_TEAM_INFO) != 1 ||
        p.put_int(team_id) != 1 || p.put_short(static_cast<int>(value)) != 1 ||
        p.put_byte(static_cast<int>(flag)) != 1) return false;
    return Finish(out, p);
}
bool BuildUserChoiceInfoNotification(PacketGuard& out,
                                     const UserChoice& c) {
    PacketBuf s; PacketGuard p(&s);
    if (!out.get() ||
        p.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                     ENUM_NOTIPACKET_USER_CHOICE_INFO) != 1 ||
        p.put_byte(c.choice_kind) != 1 || p.put_byte(c.opaque_01) != 1 ||
        p.put_byte(c.choice_value) != 1 || p.put_byte(c.reserved_03) != 1 ||
        p.put_int(c.metric_a) != 1 || p.put_int(c.metric_b) != 1) return false;
    return Finish(out, p);
}
}  // namespace special_team_protocol
