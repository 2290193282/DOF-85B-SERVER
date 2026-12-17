#include "old_game/pvp/season/pvp_season_request_contracts.h"

#include "infra/network/packet/packet_buf.h"

namespace pvp {
namespace season {
namespace {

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

}  // namespace

// CLIENT_IDA_EVIDENCE: CMD625's request writer finalizes immediately after
// the command header; no packet-specific bytes are consumed.
bool ReadPvpDailyWinCountRequest(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

// CLIENT_IDA_EVIDENCE: CMD676 reads one uint16 and finalizes immediately.
bool ReadPvpSeasonRewardRequest(PacketBuf& packet,
                                PvpSeasonRewardRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback cursor(packet);

    unsigned short value_00 = 0u;
    if (packet.get_short(value_00) != 1) {
        return false;
    }
    if (!packet.is_business_read_complete()) {
        return false;
    }

    PvpSeasonRewardRequest decoded;
    decoded.value_00 = static_cast<uint16_t>(value_00);
    cursor.commit();
    *request = decoded;
    return true;
}

}  // namespace season
}  // namespace pvp
