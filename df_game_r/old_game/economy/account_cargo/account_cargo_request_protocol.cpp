#include "old_game/economy/account_cargo/account_cargo_request_protocol.h"

#include "infra/network/packet/packet_buf.h"

namespace account_cargo_protocol {
namespace {

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), original_index_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) {
            packet_.set_index(original_index_);
        }
    }

    void Commit() { committed_ = true; }

private:
    PacketCursorRollback(const PacketCursorRollback&);
    PacketCursorRollback& operator=(const PacketCursorRollback&);

    PacketBuf& packet_;
    int original_index_;
    bool committed_;
};

bool ReadExactEmptyRequest(PacketBuf& packet) {
    PacketCursorRollback cursor_rollback(packet);
    if (!packet.is_business_read_complete()) {
        return false;
    }
    cursor_rollback.Commit();
    return true;
}

bool ReadExactMoneyRequest(PacketBuf& packet, int32_t* money) {
    if (!money) {
        return false;
    }

    PacketCursorRollback cursor_rollback(packet);
    int decoded_money = 0;
    if (packet.get_int(decoded_money) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }

    *money = static_cast<int32_t>(decoded_money);
    cursor_rollback.Commit();
    return true;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: Client_SendCreateAccountCargoCommand@0x01CABC20
// begins CMD305 at 0x01CABC2C and immediately finalizes at 0x01CABC31.
bool ReadCreateAccountCargoRequest(PacketBuf& packet) {
    return ReadExactEmptyRequest(packet);
}

// CLIENT_IDA_EVIDENCE: Client_HandleAccountCargoUpgradeAction sends CMD306
// from 0x01CAD022; begin@0x01CAD02E is followed by finalize@0x01CAD033.
bool ReadUpgradeAccountCargoRequest(PacketBuf& packet) {
    return ReadExactEmptyRequest(packet);
}

// CLIENT_IDA_EVIDENCE: Client_SendDepositAccountCargoMoneyCommand@0x0106AFB0
// writes one i32 at 0x0106AFD0 and immediately finalizes at 0x0106AFD5.
bool ReadDepositMoneyRequest(PacketBuf& packet, int32_t* money) {
    return ReadExactMoneyRequest(packet, money);
}

// CLIENT_IDA_EVIDENCE: Client_HandleAccountCargoWithdrawAction@0x0106AFF0
// writes one i32 at 0x0106B04C and immediately finalizes at 0x0106B051.
bool ReadWithdrawMoneyRequest(PacketBuf& packet, int32_t* money) {
    return ReadExactMoneyRequest(packet, money);
}

}  // namespace account_cargo_protocol
