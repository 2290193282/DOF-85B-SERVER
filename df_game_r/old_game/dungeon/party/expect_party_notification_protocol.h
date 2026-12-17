#ifndef OLDSRV_OLD_GAME_DUNGEON_PARTY_EXPECT_PARTY_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_PARTY_EXPECT_PARTY_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace expect_party_notification_protocol {

enum {
    kMaximumExpectPartyEntries = 255,
    kMaximumExpectPartyRelatedIds = 255,
    kMaximumExpectPartyDetails = 255,
};

struct ExpectPartyDetail {
    int32_t value_00;
    uint8_t value_04;
    uint8_t value_05;
};

struct ExpectPartyRecord {
    uint16_t value_00;
    uint16_t value_02;
    uint8_t value_04;
    const uint16_t* related_ids;
    size_t related_id_count;
    uint8_t value_after_ids;
    uint8_t active_quest_trigger;
    const ExpectPartyDetail* details;
    size_t detail_count;
};

bool BuildExpectPartyListNotification(PacketGuard& destination,
                                      uint8_t mode,
                                      const ExpectPartyRecord* records,
                                      size_t record_count);

bool BuildExpectPartyIdListNotification(PacketGuard& destination,
                                        const uint16_t* ids,
                                        size_t id_count);

}  // namespace expect_party_notification_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_PARTY_EXPECT_PARTY_NOTIFICATION_PROTOCOL_H_
