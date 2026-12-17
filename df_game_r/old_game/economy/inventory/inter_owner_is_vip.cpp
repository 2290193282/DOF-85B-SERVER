#include "old_game/economy/inventory/inter_owner_is_vip.h"

#include <cstring>

#include "old_game/economy/mall/auction_server_proxy_abi.h"
#include "common/manager/global_data.h"
#include "common/manager/prepay_info_abi.h"
#include "infra/log/format/trace.h"
#include "old_game/economy/mall/auction_runtime.h"
#include "old_game/economy/mall/auction_pending_transaction.h"
#include "old_game/economy/mail/mail_trade_packets.h"
#include "old_game/economy/trade/item_vending_machine_auction_runtime.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"

// IDA_EA: 0x84EB4D4
// IDA_NAME: _ZN16Inter_OwnerisVIPC2Ev
// DEMANGLED: Inter_OwnerisVIP::Inter_OwnerisVIP(void)
Inter_OwnerisVIP::Inter_OwnerisVIP() : ISigDispatcher() {}

// IDA_EA: 0x84EB4F0 / 0x84EB520
// IDA_NAME: _ZN16Inter_OwnerisVIPD2Ev / _ZN16Inter_OwnerisVIPD0Ev
// DEMANGLED: Inter_OwnerisVIP::~Inter_OwnerisVIP()
Inter_OwnerisVIP::~Inter_OwnerisVIP() {}

// IDA_EA: 0x84E7C90
// IDA_NAME: _ZN16Inter_OwnerisVIP12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_OwnerisVIP::dispatch_sig(CUser *,char *,int)
int Inter_OwnerisVIP::dispatch_sig(CUser* user,
                                   char* payload,
                                   int payload_size) {
    if (!payload || payload_size !=
                         static_cast<int>(sizeof(SIG_AUCTION_OWNER_IS_VIP))) {
        cMyTrace trace(
            "virtual int Inter_OwnerisVIP::dispatch_sig(CUser*, char*, int)",
            27302,
            5);
        trace("[Check point auction error] internal data is null.");
        return 27303;
    }
    SIG_AUCTION_OWNER_IS_VIP result;
    std::memcpy(&result, payload, sizeof(result));
    uint32_t returned_item_index = 0u;
    std::memcpy(&returned_item_index,
                result.relay_reserved_1e,
                sizeof(returned_item_index));
    if (!user) {
        static_cast<void>(oldsrv::auction_transaction::
            DrainUndeliverablePointOwnerReply(
                result.user_uid,
                result.auction_key_low,
                result.auction_key_high,
                static_cast<uint32_t>(result.bid_cera),
                returned_item_index));
        return 0;
    }
    if (result.user_uid != user->GetUID() || result.bid_cera <= 0) {
        return 0;
    }
    oldsrv::auction_transaction::BiddingIdentity pending_identity;
    if (oldsrv::auction_transaction::AdvancePointBiddingOwnerQuery(
            user,
            result.auction_key_low,
            result.auction_key_high,
            static_cast<uint32_t>(result.bid_cera),
            returned_item_index,
            &pending_identity) !=
        oldsrv::auction_transaction::RESOLUTION_MATCHED_OWNER) {
        static_cast<void>(oldsrv::auction_transaction::
            DrainUndeliverablePointOwnerReply(
                result.user_uid,
                result.auction_key_low,
                result.auction_key_high,
                static_cast<uint32_t>(result.bid_cera),
                returned_item_index));
        return 0;
    }

    // Billing writes directly into the already-owned pending operation.  A
    // partial purchase/cancel failure therefore never creates a stack-local
    // last owner, and no allocation-based Attach/Retain fallback is needed.
    const bool purchased =
        oldsrv::auction_transaction::PreparePointBiddingPurchases(
            user,
            pending_identity,
            result.billing_context,
            result.is_vip != 0,
            result.tax_divisor);
    if (!purchased) {
        static_cast<void>(oldsrv::auction_transaction::CancelBidding(
            user, pending_identity, 147u));
        return 0;
    }

    if (!oldsrv::auction_transaction::IsPointBiddingPreparedForService(
            user, pending_identity)) {
        static_cast<void>(oldsrv::auction_transaction::CancelBidding(
            user, pending_identity, 140u));
        return 0;
    }

    PCK_AUCTION_BIDDING_GP request;
    request.user_uid = user->GetUID();
    request.charac_no = user->getCurCharacNo();
    std::strncpy(request.charac_name,
                 user->getCurCharacName(),
                 sizeof(request.charac_name));
    request.bid_cera = static_cast<int32_t>(pending_identity.bid_value);
    std::memcpy(request.key.bytes,
                pending_identity.registration_key,
                sizeof(request.key.bytes));

    if (!GlobalData::s_cera_auction_proxy ||
        GlobalData::s_cera_auction_proxy->SendPacket(&request) == 0) {
        if (!oldsrv::auction_transaction::CancelBidding(
                user, pending_identity, 140u)) {
            // The pending lane owns every uncleared transaction and its
            // verified PrePay mirror; later retry/disconnect drain resumes it.
            LogManager::logFormat(
                1,
                "Inter_OwnerisVIP.cpp",
                "Inter_OwnerisVIP::dispatch_sig",
                0,
                "[AUCTION_BILLING_ROLLBACK_PENDING] uid=%d charac=%d "
                "primary=%d secondary=%d",
                user->GetUID(),
                user->getCurCharacNo(),
                0,
                0);
        }
    }
    return 0;
}
