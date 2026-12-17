#include "old_game/pvp/colosseum/pvp_colosseum_noti_contracts.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <limits.h>
#include <stddef.h>

namespace pvp {
namespace colosseum {
namespace {

bool IsExactPacketEnd(PacketBuf& packet) {
    return !packet.is_len_end(0) && packet.is_len_end(1);
}

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), entry_index_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) {
            packet_.set_index(entry_index_);
        }
    }

    void commit() { committed_ = true; }

private:
    PacketBuf& packet_;
    int entry_index_;
    bool committed_;

    PacketCursorRollback(const PacketCursorRollback&);
    PacketCursorRollback& operator=(const PacketCursorRollback&);
};

enum MissionOptionalFieldMode {
    kPerRecordPresence,
    kGateOnly,
};

bool HasWriteCapacity(PacketBuf& packet, size_t byte_count) {
    const int index = packet.get_index();
    return index >= 0 && index <= PacketBuf::PACKET_BUFFER_LIMIT &&
           byte_count <= static_cast<size_t>(
                             PacketBuf::PACKET_BUFFER_LIMIT - index);
}

bool BeginNotification(PacketBuf& packet, int packet_id) {
    packet.clear();
    return packet.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) == 1;
}

bool FinalizeNotification(PacketBuf& destination, PacketBuf& scratch) {
    if (scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    // Build into a private packet first.  The caller-visible packet changes
    // only after every field and the complete frame have succeeded.
    destination.clear();
    destination.copy(scratch);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool IsMissionNotificationShapeValid(
    const PvpMissionListNotification& notification) {
    return notification.missions.size() <= UCHAR_MAX &&
           static_cast<size_t>(notification.count) ==
               notification.missions.size();
}

bool AppendMissionListBody(
    PacketBuf& packet,
    const PvpMissionListNotification& notification,
    bool feature_gate_417,
    const std::vector<uint8_t>* gated_field_presence,
    MissionOptionalFieldMode mode) {
    if (!IsMissionNotificationShapeValid(notification) ||
        (mode == kPerRecordPresence && gated_field_presence == 0) ||
        (mode == kGateOnly && gated_field_presence != 0)) {
        return false;
    }

    const size_t count = notification.missions.size();
    if (gated_field_presence != 0 &&
        gated_field_presence->size() != count) {
        return false;
    }

    size_t optional_count = 0u;
    for (size_t index = 0; index < count; ++index) {
        const PvpMissionRecordNotification& record =
            notification.missions[index];
        bool has_gated_value = feature_gate_417 && mode == kGateOnly;
        if (mode == kPerRecordPresence) {
            const uint8_t presence = (*gated_field_presence)[index];
            if (presence > 1u || (!feature_gate_417 && presence != 0u)) {
                return false;
            }
            has_gated_value = feature_gate_417 && presence != 0u;
        }
        if (record.has_opaque_gated_value != has_gated_value) {
            return false;
        }
        if (has_gated_value) {
            ++optional_count;
        }
    }

    const size_t required_bytes = 1u + count * 10u + optional_count * 4u;
    if (!HasWriteCapacity(packet, required_bytes) ||
        packet.put_byte(static_cast<int>(notification.count)) != 1) {
        return false;
    }

    for (size_t index = 0; index < count; ++index) {
        const PvpMissionRecordNotification& record =
            notification.missions[index];
        if (packet.put_short(static_cast<int>(record.mission_index)) != 1 ||
            packet.put_int(static_cast<int>(record.opaque_progress_0)) != 1 ||
            packet.put_int(static_cast<int>(record.opaque_progress_1)) != 1 ||
            (record.has_opaque_gated_value &&
             packet.put_int(
                 static_cast<int>(record.opaque_gated_value)) != 1)) {
            return false;
        }
    }
    return true;
}

bool AppendPvpSeasonScalarBody(
    PacketBuf& packet,
    const PvpSeasonScalarNotification& notification) {
    if (!HasWriteCapacity(packet, 5u)) {
        return false;
    }
    return packet.put_byte(static_cast<int>(notification.opaque_0)) == 1 &&
           packet.put_int(static_cast<int>(notification.opaque_1)) == 1;
}

bool ReadMissionListBody(
    PacketBuf& packet,
    bool feature_gate_417,
    const std::vector<uint8_t>* gated_field_presence,
    MissionOptionalFieldMode mode,
    PvpMissionListNotification* notification) {
    if (!notification ||
        (mode == kPerRecordPresence && gated_field_presence == 0) ||
        (mode == kGateOnly && gated_field_presence != 0)) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    unsigned char count = 0u;
    if (packet.get_byte(count) != 1) {
        return false;
    }

    if (gated_field_presence != 0 &&
        gated_field_presence->size() != static_cast<size_t>(count)) {
        return false;
    }
    if (gated_field_presence != 0) {
        for (size_t index = 0; index < gated_field_presence->size(); ++index) {
            const uint8_t presence = (*gated_field_presence)[index];
            if (presence > 1u || (!feature_gate_417 && presence != 0u)) {
                return false;
            }
        }
    }

    std::vector<PvpMissionRecordNotification> missions;
    missions.reserve(static_cast<size_t>(count));
    for (size_t index = 0; index < static_cast<size_t>(count); ++index) {
        unsigned short mission_index = 0u;
        if (packet.get_short(mission_index) != 1) {
            return false;
        }

        int progress_0 = 0;
        if (packet.get_int(progress_0) != 1) {
            return false;
        }

        int progress_1 = 0;
        if (packet.get_int(progress_1) != 1) {
            return false;
        }

        const bool has_gated_value =
            feature_gate_417 &&
            (mode == kGateOnly || (*gated_field_presence)[index] != 0u);
        int gated_value = 0;
        if (has_gated_value && packet.get_int(gated_value) != 1) {
            return false;
        }

        PvpMissionRecordNotification decoded;
        decoded.mission_index = static_cast<uint16_t>(mission_index);
        decoded.opaque_progress_0 = static_cast<int32_t>(progress_0);
        decoded.opaque_progress_1 = static_cast<int32_t>(progress_1);
        decoded.has_opaque_gated_value = has_gated_value;
        decoded.opaque_gated_value = static_cast<int32_t>(gated_value);
        missions.push_back(decoded);
    }

    if (!IsExactPacketEnd(packet)) {
        return false;
    }

    PvpMissionListNotification decoded;
    decoded.count = static_cast<uint8_t>(count);
    decoded.missions.swap(missions);
    cursor.commit();
    *notification = decoded;
    return true;
}

bool ReadPvpSeasonScalarBody(PacketBuf& packet,
                             PvpSeasonScalarNotification* notification) {
    if (!notification) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    unsigned char opaque_0 = 0u;
    if (packet.get_byte(opaque_0) != 1) {
        return false;
    }
    int opaque_1 = 0;
    if (packet.get_int(opaque_1) != 1 || !IsExactPacketEnd(packet)) {
        return false;
    }

    PvpSeasonScalarNotification decoded;
    decoded.opaque_0 = static_cast<uint8_t>(opaque_0);
    decoded.opaque_1 = static_cast<int32_t>(opaque_1);
    cursor.commit();
    *notification = decoded;
    return true;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: NOTI323 reads u8 count, then mission index/u32-sized
// progress fields and a gated i32 selected by the per-record client state.
bool ReadPvpMissionListNotification(
    PacketBuf& packet,
    bool feature_gate_417,
    const std::vector<uint8_t>& gated_field_presence,
    PvpMissionListNotification* notification) {
    return ReadMissionListBody(packet, feature_gate_417,
                               &gated_field_presence, kPerRecordPresence,
                               notification);
}

// CLIENT_IDA_EVIDENCE: NOTI577 has the same wire reader and branch as NOTI323.
bool ReadUpdatePvpMissionNotification(
    PacketBuf& packet,
    bool feature_gate_417,
    const std::vector<uint8_t>& gated_field_presence,
    PvpMissionListNotification* notification) {
    return ReadMissionListBody(packet, feature_gate_417,
                               &gated_field_presence, kPerRecordPresence,
                               notification);
}

// CLIENT_IDA_EVIDENCE: NOTI578 consumes the optional i32 for every record when
// feature gate 417 is active; mission lookup is a storage-side concern only.
bool ReadUpdateNewDailyPvpMissionNotification(
    PacketBuf& packet,
    bool feature_gate_417,
    PvpMissionListNotification* notification) {
    return ReadMissionListBody(packet, feature_gate_417, 0, kGateOnly,
                               notification);
}

bool AppendUpdatePvpMissionNotificationBody(
    PacketBuf& packet,
    const PvpMissionListNotification& notification,
    bool feature_gate_417,
    const std::vector<uint8_t>& gated_field_presence) {
    return AppendMissionListBody(packet, notification, feature_gate_417,
                                 &gated_field_presence, kPerRecordPresence);
}

bool BuildUpdatePvpMissionNotification(
    PacketBuf& packet,
    const PvpMissionListNotification& notification,
    bool feature_gate_417,
    const std::vector<uint8_t>& gated_field_presence) {
    PacketBuf scratch;
    if (!BeginNotification(scratch, ENUM_NOTIPACKET_UPDATE_PVP_MISSION) ||
        !AppendUpdatePvpMissionNotificationBody(
            scratch, notification, feature_gate_417,
            gated_field_presence)) {
        return false;
    }
    return FinalizeNotification(packet, scratch);
}

bool AppendUpdateNewDailyPvpMissionNotificationBody(
    PacketBuf& packet,
    const PvpMissionListNotification& notification,
    bool feature_gate_417) {
    return AppendMissionListBody(packet, notification, feature_gate_417, 0,
                                 kGateOnly);
}

bool BuildUpdateNewDailyPvpMissionNotification(
    PacketBuf& packet,
    const PvpMissionListNotification& notification,
    bool feature_gate_417) {
    PacketBuf scratch;
    if (!BeginNotification(
            scratch, ENUM_NOTIPACKET_UPDATE_NEW_DAILY_PVP_MISSION) ||
        !AppendUpdateNewDailyPvpMissionNotificationBody(
            scratch, notification, feature_gate_417)) {
        return false;
    }
    return FinalizeNotification(packet, scratch);
}

// CLIENT_IDA_EVIDENCE: NOTI460 is u16, u8, u16, u16, i32 with no tail.
bool ReadPvpMatchInfoNotification(PacketBuf& packet,
                                  PvpMatchInfoNotification* notification) {
    if (!notification) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    unsigned short opaque_0 = 0u;
    unsigned char opaque_1 = 0u;
    unsigned short opaque_2 = 0u;
    unsigned short opaque_3 = 0u;
    int opaque_4 = 0;
    if (packet.get_short(opaque_0) != 1 ||
        packet.get_byte(opaque_1) != 1 ||
        packet.get_short(opaque_2) != 1 ||
        packet.get_short(opaque_3) != 1 ||
        packet.get_int(opaque_4) != 1 || !IsExactPacketEnd(packet)) {
        return false;
    }

    PvpMatchInfoNotification decoded;
    decoded.opaque_0 = static_cast<uint16_t>(opaque_0);
    decoded.opaque_1 = static_cast<uint8_t>(opaque_1);
    decoded.opaque_2 = static_cast<uint16_t>(opaque_2);
    decoded.opaque_3 = static_cast<uint16_t>(opaque_3);
    decoded.opaque_4 = static_cast<int32_t>(opaque_4);
    cursor.commit();
    *notification = decoded;
    return true;
}

bool AppendPvpMatchInfoNotificationBody(
    PacketBuf& packet,
    const PvpMatchInfoNotification& notification) {
    if (!HasWriteCapacity(packet, 11u)) {
        return false;
    }
    return packet.put_short(static_cast<int>(notification.opaque_0)) == 1 &&
           packet.put_byte(static_cast<int>(notification.opaque_1)) == 1 &&
           packet.put_short(static_cast<int>(notification.opaque_2)) == 1 &&
           packet.put_short(static_cast<int>(notification.opaque_3)) == 1 &&
           packet.put_int(static_cast<int>(notification.opaque_4)) == 1;
}

bool BuildPvpMatchInfoNotification(
    PacketBuf& packet,
    const PvpMatchInfoNotification& notification) {
    PacketBuf scratch;
    if (!BeginNotification(scratch, ENUM_NOTIPACKET_PVP_MATCH_INFO) ||
        !AppendPvpMatchInfoNotificationBody(scratch, notification)) {
        return false;
    }
    return FinalizeNotification(packet, scratch);
}

// CLIENT_IDA_EVIDENCE: NOTI545 has u16, a bounded CP936 byte string, then u8.
bool ReadStrongestPvpMemberChannelInfoNotification(
    PacketBuf& packet,
    StrongestPvpMemberChannelInfoNotification* notification) {
    if (!notification) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    unsigned short opaque_0 = 0u;
    if (packet.get_short(opaque_0) != 1) {
        return false;
    }

    unsigned int encoded_name_length = 0u;
    if (packet.get_int(encoded_name_length) != 1 ||
        encoded_name_length == 0u || encoded_name_length >= 260u) {
        return false;
    }

    std::vector<uint8_t> encoded_name_cp936(
        static_cast<size_t>(encoded_name_length));
    if (packet.get_binary(
            reinterpret_cast<char*>(&encoded_name_cp936[0]),
            static_cast<int>(encoded_name_length)) != 1) {
        return false;
    }

    unsigned char opaque_2 = 0u;
    if (packet.get_byte(opaque_2) != 1 || !IsExactPacketEnd(packet)) {
        return false;
    }

    StrongestPvpMemberChannelInfoNotification decoded;
    decoded.opaque_0 = static_cast<uint16_t>(opaque_0);
    decoded.encoded_name_length = static_cast<uint32_t>(encoded_name_length);
    decoded.encoded_name_cp936.swap(encoded_name_cp936);
    decoded.opaque_2 = static_cast<uint8_t>(opaque_2);
    cursor.commit();
    *notification = decoded;
    return true;
}

bool AppendStrongestPvpMemberChannelInfoNotificationBody(
    PacketBuf& packet,
    const StrongestPvpMemberChannelInfoNotification& notification) {
    const size_t length = notification.encoded_name_cp936.size();
    if (length == 0u || length >= 260u ||
        static_cast<size_t>(notification.encoded_name_length) != length ||
        !HasWriteCapacity(packet, 7u + length)) {
        return false;
    }

    // CLIENT_IDA_EVIDENCE: NOTI545 calls the packet string helper whose byte
    // length prefix is Packet_ReadInt32.  Preserve the CP936 bytes verbatim,
    // then append the trailing u8 even though invalid-length client paths use
    // a fallback display string.
    return packet.put_short(static_cast<int>(notification.opaque_0)) == 1 &&
           packet.put_int(static_cast<int>(
               notification.encoded_name_length)) == 1 &&
           packet.put_binary(
               reinterpret_cast<const char*>(
                   &notification.encoded_name_cp936[0]),
               static_cast<int>(length)) == 1 &&
           packet.put_byte(static_cast<int>(notification.opaque_2)) == 1;
}

bool BuildStrongestPvpMemberChannelInfoNotification(
    PacketBuf& packet,
    const StrongestPvpMemberChannelInfoNotification& notification) {
    PacketBuf scratch;
    if (!BeginNotification(
            scratch,
            ENUM_NOTIPACKET_STRONGEST_PVP_MEMBER_CHANNELINFO) ||
        !AppendStrongestPvpMemberChannelInfoNotificationBody(
            scratch, notification)) {
        return false;
    }
    return FinalizeNotification(packet, scratch);
}

// CLIENT_IDA_EVIDENCE: NOTI606 carries u8 followed by i32.
bool ReadPvpSeasonRewardNotification(PacketBuf& packet,
                                     PvpSeasonScalarNotification* notification) {
    return ReadPvpSeasonScalarBody(packet, notification);
}

// CLIENT_IDA_EVIDENCE: NOTI607 carries the same fixed u8+i32 body as NOTI606.
bool ReadPvpSeasonWarmUpFinishNotification(
    PacketBuf& packet,
    PvpSeasonScalarNotification* notification) {
    return ReadPvpSeasonScalarBody(packet, notification);
}

bool AppendPvpSeasonRewardNotificationBody(
    PacketBuf& packet,
    const PvpSeasonScalarNotification& notification) {
    return AppendPvpSeasonScalarBody(packet, notification);
}

bool BuildPvpSeasonRewardNotification(
    PacketBuf& packet,
    const PvpSeasonScalarNotification& notification) {
    PacketBuf scratch;
    if (!BeginNotification(scratch, ENUM_NOTIPACKET_PVP_SEASON_REWARD) ||
        !AppendPvpSeasonRewardNotificationBody(scratch, notification)) {
        return false;
    }
    return FinalizeNotification(packet, scratch);
}

bool AppendPvpSeasonWarmUpFinishNotificationBody(
    PacketBuf& packet,
    const PvpSeasonScalarNotification& notification) {
    return AppendPvpSeasonScalarBody(packet, notification);
}

bool BuildPvpSeasonWarmUpFinishNotification(
    PacketBuf& packet,
    const PvpSeasonScalarNotification& notification) {
    PacketBuf scratch;
    if (!BeginNotification(
            scratch, ENUM_NOTIPACKET_PVP_SEASON_WARM_UP_FINISH) ||
        !AppendPvpSeasonWarmUpFinishNotificationBody(
            scratch, notification)) {
        return false;
    }
    return FinalizeNotification(packet, scratch);
}

// CLIENT_IDA_EVIDENCE: NOTI608 is u16, four u8 values, then i32.
bool ReadPvpColosseumContextNotification(
    PacketBuf& packet,
    PvpColosseumContextNotification* notification) {
    if (!notification) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    unsigned short opaque_0 = 0u;
    unsigned char opaque_1 = 0u;
    unsigned char opaque_2 = 0u;
    unsigned char opaque_3 = 0u;
    unsigned char opaque_4 = 0u;
    int opaque_5 = 0;
    if (packet.get_short(opaque_0) != 1 ||
        packet.get_byte(opaque_1) != 1 ||
        packet.get_byte(opaque_2) != 1 ||
        packet.get_byte(opaque_3) != 1 ||
        packet.get_byte(opaque_4) != 1 ||
        packet.get_int(opaque_5) != 1 || !IsExactPacketEnd(packet)) {
        return false;
    }

    PvpColosseumContextNotification decoded;
    decoded.opaque_0 = static_cast<uint16_t>(opaque_0);
    decoded.opaque_1 = static_cast<uint8_t>(opaque_1);
    decoded.opaque_2 = static_cast<uint8_t>(opaque_2);
    decoded.opaque_3 = static_cast<uint8_t>(opaque_3);
    decoded.opaque_4 = static_cast<uint8_t>(opaque_4);
    decoded.opaque_5 = static_cast<int32_t>(opaque_5);
    cursor.commit();
    *notification = decoded;
    return true;
}

bool AppendPvpColosseumContextNotificationBody(
    PacketBuf& packet,
    const PvpColosseumContextNotification& notification) {
    if (!HasWriteCapacity(packet, 10u)) {
        return false;
    }
    return packet.put_short(static_cast<int>(notification.opaque_0)) == 1 &&
           packet.put_byte(static_cast<int>(notification.opaque_1)) == 1 &&
           packet.put_byte(static_cast<int>(notification.opaque_2)) == 1 &&
           packet.put_byte(static_cast<int>(notification.opaque_3)) == 1 &&
           packet.put_byte(static_cast<int>(notification.opaque_4)) == 1 &&
           packet.put_int(static_cast<int>(notification.opaque_5)) == 1;
}

bool BuildPvpColosseumContextNotification(
    PacketBuf& packet,
    const PvpColosseumContextNotification& notification) {
    PacketBuf scratch;
    if (!BeginNotification(scratch, ENUM_NOTIPACKET_PVP_COLOSSEUM_CONTEXT) ||
        !AppendPvpColosseumContextNotificationBody(scratch, notification)) {
        return false;
    }
    return FinalizeNotification(packet, scratch);
}

// CLIENT_IDA_EVIDENCE: NOTI609 rejects negative/overlarge counts and consumes
// exactly three i32 fields per element before accepting the packet boundary.
bool ReadPvpColosseumRewardNotification(
    PacketBuf& packet,
    PvpColosseumRewardNotification* notification) {
    if (!notification) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    int count = 0;
    if (packet.get_int(count) != 1 || count < 0) {
        return false;
    }

    // Incoming PacketBuf instances are not finalized, so get_len() is not a
    // usable remaining-length query here.  Bound the multiplication first,
    // then use the cursor-aware check before reserving or reading records.
    const int max_records =
        (PacketBuf::PACKET_MAX_SIZE - PacketBuf::PACKET_INDEX_BEGIN) / 12;
    if (count > max_records ||
        count > (INT_MAX / 12) ||
        packet.is_len_end(count * 12)) {
        return false;
    }

    std::vector<PvpColosseumRewardRecordNotification> rewards;
    rewards.reserve(static_cast<size_t>(count));
    for (int index = 0; index < count; ++index) {
        int opaque_0 = 0;
        int opaque_1 = 0;
        int opaque_2 = 0;
        if (packet.get_int(opaque_0) != 1 ||
            packet.get_int(opaque_1) != 1 ||
            packet.get_int(opaque_2) != 1) {
            return false;
        }

        PvpColosseumRewardRecordNotification decoded;
        decoded.opaque_0 = static_cast<int32_t>(opaque_0);
        decoded.opaque_1 = static_cast<int32_t>(opaque_1);
        decoded.opaque_2 = static_cast<int32_t>(opaque_2);
        rewards.push_back(decoded);
    }

    if (!IsExactPacketEnd(packet)) {
        return false;
    }

    PvpColosseumRewardNotification decoded;
    decoded.count = static_cast<int32_t>(count);
    decoded.rewards.swap(rewards);
    cursor.commit();
    *notification = decoded;
    return true;
}

bool AppendPvpColosseumRewardNotificationBody(
    PacketBuf& packet,
    const PvpColosseumRewardNotification& notification) {
    if (notification.count < 0 ||
        notification.rewards.size() > static_cast<size_t>(INT_MAX) ||
        static_cast<size_t>(notification.count) !=
            notification.rewards.size()) {
        return false;
    }

    const size_t count = notification.rewards.size();
    if (count > (static_cast<size_t>(INT_MAX) - 4u) / 12u ||
        !HasWriteCapacity(packet, 4u + count * 12u) ||
        packet.put_int(static_cast<int>(notification.count)) != 1) {
        return false;
    }

    for (size_t index = 0; index < count; ++index) {
        const PvpColosseumRewardRecordNotification& reward =
            notification.rewards[index];
        if (packet.put_int(static_cast<int>(reward.opaque_0)) != 1 ||
            packet.put_int(static_cast<int>(reward.opaque_1)) != 1 ||
            packet.put_int(static_cast<int>(reward.opaque_2)) != 1) {
            return false;
        }
    }
    return true;
}

bool BuildPvpColosseumRewardNotification(
    PacketBuf& packet,
    const PvpColosseumRewardNotification& notification) {
    PacketBuf scratch;
    if (!BeginNotification(scratch, ENUM_NOTIPACKET_PVP_COLOSSEUM_REWARD) ||
        !AppendPvpColosseumRewardNotificationBody(scratch, notification)) {
        return false;
    }
    return FinalizeNotification(packet, scratch);
}

// CLIENT_IDA_EVIDENCE: NOTI611 has a fixed zero-byte packet-specific body.
bool ReadPvpDisconnectNotification(PacketBuf& packet) {
    return IsExactPacketEnd(packet);
}

bool AppendPvpDisconnectNotificationBody(PacketBuf& packet) {
    // The zero-byte body is intentional.  Keep a callable body codec so the
    // complete-frame builder cannot be replaced by a guessed placeholder.
    return HasWriteCapacity(packet, 0u);
}

bool BuildPvpDisconnectNotification(PacketBuf& packet) {
    PacketBuf scratch;
    if (!BeginNotification(scratch, ENUM_NOTIPACKET_PVP_DISCONNECT_NOTI) ||
        !AppendPvpDisconnectNotificationBody(scratch)) {
        return false;
    }
    return FinalizeNotification(packet, scratch);
}

// CLIENT_IDA_EVIDENCE: NOTI754 carries one signed i32 and no tail.
bool ReadUseGoldCountForPvpSkillNotification(
    PacketBuf& packet,
    UseGoldCountForPvpSkillNotification* notification) {
    if (!notification) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    int gold_count = 0;
    if (packet.get_int(gold_count) != 1 || !IsExactPacketEnd(packet)) {
        return false;
    }

    UseGoldCountForPvpSkillNotification decoded;
    decoded.gold_count = static_cast<int32_t>(gold_count);
    cursor.commit();
    *notification = decoded;
    return true;
}

bool AppendUseGoldCountForPvpSkillNotificationBody(
    PacketBuf& packet,
    const UseGoldCountForPvpSkillNotification& notification) {
    return HasWriteCapacity(packet, 4u) &&
           packet.put_int(static_cast<int>(notification.gold_count)) == 1;
}

bool BuildUseGoldCountForPvpSkillNotification(
    PacketBuf& packet,
    const UseGoldCountForPvpSkillNotification& notification) {
    PacketBuf scratch;
    if (!BeginNotification(
            scratch, ENUM_NOTIPACKET_USE_GOLD_COUNT_FOR_PVP_SKILL) ||
        !AppendUseGoldCountForPvpSkillNotificationBody(
            scratch, notification)) {
        return false;
    }
    return FinalizeNotification(packet, scratch);
}

// CLIENT_IDA_EVIDENCE: NOTI885 is four opaque bytes; signedness is unresolved.
bool ReadUpdatePvpSeason2Notification(
    PacketBuf& packet,
    UpdatePvpSeason2Notification* notification) {
    if (!notification) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    uint8_t opaque_bytes[4] = {0u, 0u, 0u, 0u};
    if (packet.get_binary(reinterpret_cast<char*>(opaque_bytes), 4) != 1 ||
        !IsExactPacketEnd(packet)) {
        return false;
    }

    UpdatePvpSeason2Notification decoded;
    for (size_t index = 0; index < 4u; ++index) {
        decoded.opaque_bytes[index] = opaque_bytes[index];
    }
    cursor.commit();
    *notification = decoded;
    return true;
}

bool AppendUpdatePvpSeason2NotificationBody(
    PacketBuf& packet,
    const UpdatePvpSeason2Notification& notification) {
    return HasWriteCapacity(packet, 4u) &&
           packet.put_binary(
               reinterpret_cast<const char*>(notification.opaque_bytes),
               4) == 1;
}

bool BuildUpdatePvpSeason2Notification(
    PacketBuf& packet,
    const UpdatePvpSeason2Notification& notification) {
    PacketBuf scratch;
    if (!BeginNotification(scratch, ENUM_NOTIPACKET_UPDATE_PVP_SEASON2) ||
        !AppendUpdatePvpSeason2NotificationBody(scratch, notification)) {
        return false;
    }
    return FinalizeNotification(packet, scratch);
}

}  // namespace colosseum
}  // namespace pvp
