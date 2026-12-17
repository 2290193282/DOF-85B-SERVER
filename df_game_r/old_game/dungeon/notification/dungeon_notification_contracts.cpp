#include "old_game/dungeon/notification/dungeon_notification_contracts.h"
#include "old_game/dungeon/notification/ridable_object_spawn_wire.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace dungeon {
namespace notification {
namespace {

static_assert(ENUM_NOTIPACKET_SPAWN_RIDABLE_OBJECT == 296,
              "ridable-object spawn notification id changed");
static_assert(ENUM_NOTIPACKET_DUNGEON_INOUT_MESSAGE == 298,
              "dungeon in/out notification id changed");
static_assert(ENUM_NOTIPACKET_COMPLETE_CONDITION_PASS_GATE == 312,
              "condition-pass gate notification id changed");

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
};

PacketBuf* BeginNotification(ENUM_NOTIPACKET packet_id) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate || candidate->clear() == 0 ||
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) != 1) {
        delete candidate;
        return 0;
    }
    return candidate;
}

bool FinishNotification(PacketBuf& destination,
                        PacketBuf* candidate,
                        int expected_body_size,
                        bool fields_written) {
    const bool built =
        candidate && fields_written &&
        candidate->get_index() ==
            PacketBuf::PACKET_HEADER_SIZE + expected_body_size &&
        candidate->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
        candidate->finalize(true) != 0 && candidate->is_finallized() &&
        candidate->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
    if (built) {
        destination.clear();
        destination.copy(*candidate);
    }
    delete candidate;
    return built && destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: NOTI601 reads i32, u8, i32 and then returns without a
// further packet reader call. Field meanings stay at the proven owner-level
// names; this reader does not update dungeon state.
bool ReadSequentialDungeonInfoNotification(
    PacketBuf& packet,
    SequentialDungeonInfoNotification* notification) {
    if (!notification) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    int config_key = 0;
    unsigned char progress_index = 0u;
    int route_mask = 0;
    if (packet.get_int(config_key) != 1 ||
        packet.get_byte(progress_index) != 1 ||
        packet.get_int(route_mask) != 1 || !IsExactPacketEnd(packet)) {
        return false;
    }

    SequentialDungeonInfoNotification decoded;
    decoded.config_key = static_cast<int32_t>(config_key);
    decoded.progress_index = static_cast<uint8_t>(progress_index);
    decoded.route_mask = static_cast<int32_t>(route_mask);
    cursor.commit();
    *notification = decoded;
    return true;
}

bool BuildSequentialDungeonInfoNotification(
    PacketBuf& packet,
    const SequentialDungeonInfoNotification& notification) {
    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_SEQUENTIAL_DUNGEON_INFO);
    const bool fields_written =
        candidate &&
        candidate->put_int(static_cast<int>(notification.config_key)) == 1 &&
        candidate->put_byte(static_cast<int>(notification.progress_index)) ==
            1 &&
        candidate->put_int(static_cast<int>(notification.route_mask)) == 1;
    return FinishNotification(packet, candidate, 9, fields_written);
}

// CLIENT_IDA_EVIDENCE: NOTI602 reads exactly two i32 fields.
bool ReadDungeonClearLimitTimeStartNotification(
    PacketBuf& packet,
    DungeonClearLimitTimeStartNotification* notification) {
    if (!notification) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    int dungeon_index = 0;
    int start_time = 0;
    if (packet.get_int(dungeon_index) != 1 ||
        packet.get_int(start_time) != 1 || !IsExactPacketEnd(packet)) {
        return false;
    }

    DungeonClearLimitTimeStartNotification decoded;
    decoded.dungeon_index = static_cast<int32_t>(dungeon_index);
    decoded.start_time = static_cast<int32_t>(start_time);
    cursor.commit();
    *notification = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: HandleNotiSpawnRidableObject @ 0x00B47480 consumes
// five consecutive i32 values and forwards them unchanged to the spawner.
bool BuildRidableObjectSpawnNotification(
    PacketBuf& packet,
    const RidableObjectSpawnNotification& notification) {
    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_SPAWN_RIDABLE_OBJECT);
    const RidableObjectSpawnFields fields = {
        notification.spawn_value_0,
        notification.spawn_value_1,
        notification.spawn_value_2,
        notification.spawn_value_3,
        notification.spawn_value_4
    };
    const bool fields_written =
        candidate && WriteRidableObjectSpawnFields(*candidate, fields);
    return FinishNotification(packet, candidate, 20, fields_written);
}

// CLIENT_IDA_EVIDENCE: HandleNotiDungeonInoutMessage @ 0x00B2F020 reads
// exactly i32 dungeon index + u8 open flag.
bool BuildDungeonInoutMessageNotification(
    PacketBuf& packet,
    const DungeonInoutMessageNotification& notification) {
    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_DUNGEON_INOUT_MESSAGE);
    const bool fields_written =
        candidate && candidate->put_int(notification.dungeon_index) == 1 &&
        candidate->put_byte(static_cast<int>(notification.is_open)) == 1;
    return FinishNotification(packet, candidate, 5, fields_written);
}

// CLIENT_IDA_EVIDENCE: HandleNotiCompleteConditionPassGate @ 0x00B6D9B0
// reads exactly i32 gate value + u8 completion state.
bool BuildCompleteConditionPassGateNotification(
    PacketBuf& packet,
    const CompleteConditionPassGateNotification& notification) {
    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_COMPLETE_CONDITION_PASS_GATE);
    const bool fields_written =
        candidate && candidate->put_int(notification.gate_value) == 1 &&
        candidate->put_byte(
            static_cast<int>(notification.completion_state)) == 1;
    return FinishNotification(packet, candidate, 5, fields_written);
}

// CLIENT_IDA_EVIDENCE: NOTI623 reads u8, i32, i32 and has no packet-specific
// tail. Counter validation is a business-owner concern and is not guessed.
bool ReadQuestDungeonClearCountNotification(
    PacketBuf& packet,
    QuestDungeonClearCountNotification* notification) {
    if (!notification) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    unsigned char count = 0u;
    int clear_count = 0;
    int limit_count = 0;
    if (packet.get_byte(count) != 1 ||
        packet.get_int(clear_count) != 1 ||
        packet.get_int(limit_count) != 1 || !IsExactPacketEnd(packet)) {
        return false;
    }

    QuestDungeonClearCountNotification decoded;
    decoded.count = static_cast<uint8_t>(count);
    decoded.clear_count = static_cast<int32_t>(clear_count);
    decoded.limit_count = static_cast<int32_t>(limit_count);
    cursor.commit();
    *notification = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: NOTI636 reads two i32 fields and returns at the packet
// boundary. Linked-dungeon projection remains owned by the dungeon parser.
bool ReadLinkedDungeonInfoNotification(
    PacketBuf& packet,
    LinkedDungeonInfoNotification* notification) {
    if (!notification) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    int next_dungeon_id = 0;
    int difficulty = 0;
    if (packet.get_int(next_dungeon_id) != 1 ||
        packet.get_int(difficulty) != 1 || !IsExactPacketEnd(packet)) {
        return false;
    }

    LinkedDungeonInfoNotification decoded;
    decoded.next_dungeon_id = static_cast<int32_t>(next_dungeon_id);
    decoded.difficulty = static_cast<int32_t>(difficulty);
    cursor.commit();
    *notification = decoded;
    return true;
}

bool BuildLinkedDungeonInfoNotification(
    PacketBuf& packet,
    const LinkedDungeonInfoNotification& notification) {
    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_LINKED_DUNGEON_INFO);
    const bool fields_written =
        candidate &&
        candidate->put_int(static_cast<int>(notification.next_dungeon_id)) ==
            1 &&
        candidate->put_int(static_cast<int>(notification.difficulty)) == 1;
    return FinishNotification(packet, candidate, 8, fields_written);
}

// CLIENT_IDA_EVIDENCE: NOTI759 reads one u16 and no additional body bytes.
bool ReadRacingDungeonEnterCountNotification(
    PacketBuf& packet,
    RacingDungeonEnterCountNotification* notification) {
    if (!notification) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    unsigned short enter_count = 0u;
    if (packet.get_short(enter_count) != 1 || !IsExactPacketEnd(packet)) {
        return false;
    }

    RacingDungeonEnterCountNotification decoded;
    decoded.enter_count = static_cast<uint16_t>(enter_count);
    cursor.commit();
    *notification = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: NOTI906 reads u8, i32, u16, u16 and then returns.
bool ReadDungeonEnterCountInfoInAccountNotification(
    PacketBuf& packet,
    DungeonEnterCountInfoInAccountNotification* notification) {
    if (!notification) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    unsigned char count = 0u;
    int clear_count = 0;
    unsigned short dungeon_index = 0u;
    unsigned short difficulty = 0u;
    if (packet.get_byte(count) != 1 ||
        packet.get_int(clear_count) != 1 ||
        packet.get_short(dungeon_index) != 1 ||
        packet.get_short(difficulty) != 1 || !IsExactPacketEnd(packet)) {
        return false;
    }

    DungeonEnterCountInfoInAccountNotification decoded;
    decoded.count = static_cast<uint8_t>(count);
    decoded.clear_count = static_cast<int32_t>(clear_count);
    decoded.dungeon_index = static_cast<uint16_t>(dungeon_index);
    decoded.difficulty = static_cast<uint16_t>(difficulty);
    cursor.commit();
    *notification = decoded;
    return true;
}

}  // namespace notification
}  // namespace dungeon
