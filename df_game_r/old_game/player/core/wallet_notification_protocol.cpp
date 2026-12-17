#include "old_game/player/core/wallet_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

#include <memory>
#include <new>

namespace wallet_notification_protocol {
namespace {

enum {
    kMoneyFullBodySize = 9,
    kCeraWalletBodySize = 13,
};

static_assert(ENUM_NOTIPACKET_MONEY_FULL == 51,
              "money-full notification id changed");
static_assert(ENUM_NOTIPACKET_CERA == 53,
              "cera-wallet notification id changed");

bool FinalizeAndCommit(PacketGuard& destination,
                       PacketGuard& candidate,
                       int expected_body_size) {
    if (!destination.get() || !candidate.get() || expected_body_size < 0 ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.get_index() !=
            PacketBuf::PACKET_HEADER_SIZE + expected_body_size ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.finalize(true) == 0 || !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*candidate.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiMoneyFull @0x00B497B0 reads exactly
// u8 reason, i32 current_money, i32 requested_money.
bool BuildMoneyFullNotification(PacketGuard& destination,
                                uint8_t reason,
                                uint32_t current_money,
                                uint32_t requested_money) {
    std::unique_ptr<PacketBuf> storage(new (std::nothrow) PacketBuf);
    if (!storage.get()) {
        return false;
    }

    PacketGuard candidate(storage.get());
    if (candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             ENUM_NOTIPACKET_MONEY_FULL) != 1 ||
        candidate.put_byte(static_cast<int>(reason)) != 1 ||
        candidate.put_int(static_cast<int>(current_money)) != 1 ||
        candidate.put_int(static_cast<int>(requested_money)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, candidate, kMoneyFullBodySize);
}

// CLIENT_IDA_EVIDENCE: HandleNotiCeraWallet @0x00B68500 reads exactly
// u8 update_flag followed by cera, mileage and cera_point as three i32 values.
bool BuildCeraWalletNotification(PacketGuard& destination,
                                 uint8_t update_flag,
                                 int32_t cera,
                                 int32_t mileage,
                                 int32_t cera_point) {
    std::unique_ptr<PacketBuf> storage(new (std::nothrow) PacketBuf);
    if (!storage.get()) {
        return false;
    }

    PacketGuard candidate(storage.get());
    if (candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             ENUM_NOTIPACKET_CERA) != 1 ||
        candidate.put_byte(static_cast<int>(update_flag)) != 1 ||
        candidate.put_int(cera) != 1 ||
        candidate.put_int(mileage) != 1 ||
        candidate.put_int(cera_point) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, candidate, kCeraWalletBodySize);
}

}  // namespace wallet_notification_protocol
