#include "old_game/dungeon/notification/occupy_dungeon_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace occupy_dungeon_protocol {
namespace {
bool Finish(PacketGuard& out, PacketGuard& p) {
    if (!out.get() || p.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        p.finalize(true) == 0 || !p.is_finallized()) return false;
    out.get()->copy(*p.get());
    return out.is_finallized() &&
           out.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}
bool PutFixed(PacketGuard& out, int id, const uint8_t* bytes, int size) {
    PacketBuf s; PacketGuard p(&s);
    if (!out.get() || !bytes ||
        p.put_header(ENUM_PACKETCLASS_NOTIPACKET, id) != 1 ||
        p.put_binary(reinterpret_cast<const char*>(bytes), size) != 1)
        return false;
    return Finish(out, p);
}
}
bool BuildInfoNotification(PacketGuard& out, const Info& info) {
    return PutFixed(out, ENUM_NOTIPACKET_OCCUPY_DUNGEON_INFO,
                    info.bytes, 20);
}
bool BuildInfoAndMyRecordNotification(PacketGuard& out,
                                      const InfoAndMyRecord& info) {
    return PutFixed(out, ENUM_NOTIPACKET_OCCUPY_DUNGEON_INFO_AND_MYRECORD,
                    info.bytes, 28);
}
bool BuildCompleteInfoNotification(PacketGuard& out, uint8_t state) {
    PacketBuf s; PacketGuard p(&s);
    if (!out.get() ||
        p.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                     ENUM_NOTIPACKET_OCCUPY_DUNGEON_COMPLETE_INFO) != 1 ||
        p.put_byte(static_cast<int>(state)) != 1) return false;
    return Finish(out, p);
}
}  // namespace occupy_dungeon_protocol
