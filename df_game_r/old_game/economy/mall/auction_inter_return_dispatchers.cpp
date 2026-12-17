#include "old_game/economy/mall/auction_inter_return_dispatchers.h"
#include "old_game/economy/mall/auction_alarm_notification_protocol.h"
#include "old_game/economy/mall/auction_client_protocol.h"
#include "old_game/economy/mall/auction_gold_item_ids.h"
#include "infra/network/packet/PacketEnum.h"
#include "common/config.h"

#include <cstring>
#include <stdint.h>

#include "old_game/player/core/action_point_packet_dispatchers.h"
#include "old_game/economy/mall/auction_server_proxy_abi.h"
#include "common/manager/global_data.h"
#include "common/manager/global_tools.h"
#include "common/manager/ipg_runtime.h"
#include "old_game/economy/equipment/item_option.h"
#include "common/manager/prepay_info_abi.h"
#include "old_game/economy/trade/trade_limit_item_abi.h"
#include "common/manager/user_history_log_abi.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/mall/auction_inter_return_payloads.h"
#include "old_game/economy/mall/auction_pending_transaction.h"
#include "old_game/economy/mall/auction_regist_item_return_abi.h"
#include "old_game/economy/mail/mail_trade_packets.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/economy/inventory/taiwan_billing_runtime.h"
#include "old_data/db/core/db_runtime_payloads.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "common/manager/system_time.h"

namespace {

// IDA_DATA: _ZL6gmList_0.  These are the five literal character numbers read
// by every original auction acknowledgement trace branch.  They are not a
// configuration list and must remain in this exact order.
const int kAuctionDelayTraceCharacters[5] = {
    0x004c2dc8,
    0x005cf723,
    0x00a9c742,
    0x00a2ad85,
    0x009ae1ae,
};

template <typename Payload>
Payload CopyAuctionPayload(const char* source) {
    Payload value;
    std::memcpy(&value, source, sizeof(value));
    return value;
}

bool SendAuctionFailure(CUser* user,
                        int command_id,
                        unsigned char error_code,
                        PAY_TYPE payment_type) {
    if (!user) {
        return false;
    }
    PacketGuard response;
    return auction_client_protocol::BuildAuctionFailure(
               *response.get(),
               command_id,
               error_code,
               static_cast<uint8_t>(payment_type)) &&
           user->Send(response) != 0;
}

class RegistrationQueryResolutionGuard {
public:
    RegistrationQueryResolutionGuard(
        CUser* user,
        const oldsrv::auction_transaction::RegistrationIdentity& identity)
        : user_(user), identity_(identity), armed_(true) {}

    ~RegistrationQueryResolutionGuard() {
        if (armed_) {
            oldsrv::auction_transaction::CancelRegistrationQuery(user_,
                                                                 identity_);
        }
    }

    void Release() { armed_ = false; }

private:
    RegistrationQueryResolutionGuard(
        const RegistrationQueryResolutionGuard&);
    RegistrationQueryResolutionGuard& operator=(
        const RegistrationQueryResolutionGuard&);

    CUser* user_;
    oldsrv::auction_transaction::RegistrationIdentity identity_;
    bool armed_;
};

// CIPGMgr deliberately stays private to the IPG runtime because callers must
// not depend on its 0xf0-byte implementation layout.  The old non-virtual
// provider is nevertheless an exported ABI function; this declaration calls
// it by its original name rather than inventing an offset access.
}  // namespace

// IDA_EA: 0x8685838
// IDA_NAME: _ZN15cUserHistoryLog11BillingFailE17ENUM_BILLING_TYPEyiiPc
// DEMANGLED: cUserHistoryLog::BillingFail(ENUM_BILLING_TYPE,unsigned long long,int,int,char *)
int cUserHistoryLog::BillingFail(ENUM_BILLING_TYPE billing_type,
                                 unsigned long long transaction_id,
                                 int billing_item_id,
                                 int error_code,
                                 char* stage) {
    return owner_->LogHistory("BILLING, Fail,%d,%s,%d,%d,%s",
                              static_cast<int>(billing_type),
                              NumberToString(transaction_id, 0),
                              billing_item_id,
                              error_code,
                              stage);
}

// IDA_EA: 0x86858A0
// IDA_NAME: _ZN15cUserHistoryLog14BillingSuccessE17ENUM_BILLING_TYPEyi
// DEMANGLED: cUserHistoryLog::BillingSuccess(ENUM_BILLING_TYPE,unsigned long long,int)
int cUserHistoryLog::BillingSuccess(ENUM_BILLING_TYPE billing_type,
                                    unsigned long long transaction_id,
                                    int billing_item_id) {
    const char* const transaction_text = NumberToString(transaction_id, 0);
    if (static_cast<int>(billing_type) == 3) {
        return owner_->LogHistory("BILLING, Success,%d,%s",
                                  static_cast<int>(billing_type),
                                  transaction_text);
    }
    // The old format intentionally uses %d for the transaction text in the
    // non-type-3 branch.  Preserve the original audit record byte-for-byte.
    return owner_->LogHistory("BILLING, Success,%d,%d,%d",
                              static_cast<int>(billing_type),
                              transaction_text,
                              billing_item_id);
}

// IDA_EA: 0x84EDD20
// IDA_NAME: _ZN23Inter_NotifyAuctionMailC2Ev
Inter_NotifyAuctionMail::Inter_NotifyAuctionMail() : ISigDispatcher() {}

// IDA_EA: 0x84F8A24 / 0x84F8A54
// IDA_NAME: _ZN23Inter_NotifyAuctionMailD2Ev / D0Ev
Inter_NotifyAuctionMail::~Inter_NotifyAuctionMail() {}

// IDA_EA: 0x84D55A4
// IDA_NAME: _ZN23Inter_NotifyAuctionMail12dispatch_sigEP5CUserPci
int Inter_NotifyAuctionMail::dispatch_sig(CUser* user,
                                          char* payload,
                                          int payload_size) {
    LogManager::logFormat(
        1,
        "InterDispatcher.cpp",
        "Inter_NotifyAuctionMail::dispatch_sig",
        0,
        "[AUCTION_MAIL_DIAG][INTER239_ENTER] payload_size=%d "
        "expected_size=%u user_present=%d",
        payload_size,
        static_cast<unsigned int>(sizeof(AuctionNotifyMailPayload)),
        user ? 1 : 0);
    if (!user || !payload ||
        payload_size !=
            static_cast<int>(sizeof(AuctionNotifyMailPayload))) {
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "Inter_NotifyAuctionMail::dispatch_sig",
            0,
            "[AUCTION_MAIL_DIAG][INTER239_REJECT_FRAME] "
            "payload_present=%d payload_size=%d expected_size=%u "
            "user_present=%d",
            payload ? 1 : 0,
            payload_size,
            static_cast<unsigned int>(sizeof(AuctionNotifyMailPayload)),
            user ? 1 : 0);
        return 0;
    }
    // The validated Inter body is the complete packed monitor frame.  Bind
    // it in place: PacketHeader intentionally has no default constructor, so
    // manufacturing a temporary here would invent sender-side state before
    // immediately overwriting it with the wire bytes.
    const AuctionNotifyMailPayload& result =
        *reinterpret_cast<const AuctionNotifyMailPayload*>(payload);
    if (!user->getCurCharacR() ||
        user->getCurCharacNo() != result.receiver_charac_no) {
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "Inter_NotifyAuctionMail::dispatch_sig",
            0,
            "[AUCTION_MAIL_DIAG][INTER239_REJECT_RECEIVER] "
            "character_loaded=%d receiver_match=%d",
            user->getCurCharacR() ? 1 : 0,
            user->getCurCharacR() &&
                    user->getCurCharacNo() == result.receiver_charac_no
                ? 1
                : 0);
        return 14152;
    }

    if (G_GameWorld()->GetChannelType() == 7) {
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "Inter_NotifyAuctionMail::dispatch_sig",
            0,
            "[AUCTION_MAIL_DIAG][INTER239_REJECT_CHANNEL] channel_type=7");
        return 0;
    }
    if (G_GameWorld()->IsIntegratedPvPBaseChannel()) {
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "Inter_NotifyAuctionMail::dispatch_sig",
            0,
            "[AUCTION_MAIL_DIAG][INTER239_REJECT_CHANNEL] "
            "integrated_pvp=1");
        return 0;
    }

    WongWork::CMailBox* const mailbox = user->GetMailBox();
    if (!mailbox) {
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "Inter_NotifyAuctionMail::dispatch_sig",
            0,
            "[AUCTION_MAIL_DIAG][INTER239_REJECT_MAILBOX] mailbox_present=0");
        return 0;
    }
    mailbox->IncNotLoadedMailCount();

    const uint32_t client_mail_item =
        auction_gold::ServiceToClientOrSame(result.mail_item_id);
    if (auction_gold::IsServiceGold(result.mail_item_id) && !client_mail_item) {
        // Historical 40..90m tickets have no current-CN item icon. The mail
        // itself loads as exact money; do not announce a fabricated item ID.
        LogManager::logFormat(1, "AuctionGold", __PRETTY_FUNCTION__, 0,
            "[AUCTION_GOLD][MAIL_ALARM_MONEY_ONLY] item=%u",
            result.mail_item_id);
        return 0;
    }
    PacketGuard packet;
    const bool packet_ready = auction_alarm::BuildAuctionAlarmNotification(
        *packet.get(),
        result.notification_type,
        result.mail_item_type,
        static_cast<int32_t>(client_mail_item),
        static_cast<int16_t>(mailbox->GetNotLoadedMailCount()),
        result.random_option);
    const int send_result = packet_ready ? user->Send(packet) : 0;
    LogManager::logFormat(
        1,
        "InterDispatcher.cpp",
        "Inter_NotifyAuctionMail::dispatch_sig",
        0,
        "[AUCTION_MAIL_DIAG][NOTI169_SEND] result=%d not_loaded=%d "
        "notification_type=%u mail_item_type=%u",
        send_result,
        mailbox->GetNotLoadedMailCount(),
        static_cast<unsigned int>(result.notification_type),
        static_cast<unsigned int>(result.mail_item_type));
    return 0;
}

// IDA_EA: 0x84EDD3C
// IDA_NAME: _ZN27Inter_AuctionResultAskPriceC2Ev
Inter_AuctionResultAskPrice::Inter_AuctionResultAskPrice()
    : ISigDispatcher() {}

// IDA_EA: 0x84F89D6 / 0x84F8A06
// IDA_NAME: _ZN27Inter_AuctionResultAskPriceD2Ev / D0Ev
Inter_AuctionResultAskPrice::~Inter_AuctionResultAskPrice() {}

// IDA_EA: 0x84D5740
// IDA_NAME: _ZN27Inter_AuctionResultAskPrice12dispatch_sigEP5CUserPci
int Inter_AuctionResultAskPrice::dispatch_sig(CUser* user,
                                              char* payload,
                                              int payload_size) {
    if (!user || !payload ||
        payload_size != static_cast<int>(sizeof(AuctionResultAskPricePayload))) {
        return 0;
    }
    const AuctionResultAskPricePayload result =
        CopyAuctionPayload<AuctionResultAskPricePayload>(payload);
    if (result.charac_no != user->getCurCharacNo()) {
        return 0;
    }

    for (int n4 = 0; n4 <= 4; ++n4) {
        if (kAuctionDelayTraceCharacters[n4] == user->getCurCharacNo()) {
            cMyTrace trace(
                "virtual int Inter_AuctionResultAskPrice::dispatch_sig(CUser*, char*, int)",
                14204,
                0);
            trace("Trace Auction Delay, %s(%d)",
                  "ACK AuctionResultAskPrice",
                  user->getCurCharacNo());
            break;
        }
    }

    PacketGuard packet;
    if (result.payment_type > 1u ||
        !auction_client_protocol::BuildAskAveragePriceSuccess(
            *packet.get(),
            static_cast<uint8_t>(result.payment_type),
            result.representative_price,
            result.first_price_values,
            result.second_price_values)) {
        return 0;
    }
    static_cast<void>(user->Send(packet));
    return 0;
}

// IDA_EA: 0x84EDD58
// IDA_NAME: _ZN37Inter_AuctionResultAskRegistedItemNumC2Ev
Inter_AuctionResultAskRegistedItemNum::Inter_AuctionResultAskRegistedItemNum()
    : ISigDispatcher() {}

// IDA_EA: 0x84F8988 / 0x84F89B8
// IDA_NAME: _ZN37Inter_AuctionResultAskRegistedItemNumD2Ev / D0Ev
Inter_AuctionResultAskRegistedItemNum::~Inter_AuctionResultAskRegistedItemNum() {}

// IDA_EA: 0x84D5930
// IDA_NAME: _ZN37Inter_AuctionResultAskRegistedItemNum12dispatch_sigEP5CUserPci
int Inter_AuctionResultAskRegistedItemNum::dispatch_sig(CUser* user,
                                                        char* payload,
                                                        int payload_size) {
    if (!payload ||
        payload_size !=
            static_cast<int>(sizeof(AuctionRegistrationQueryRelayPayload))) {
        return 0;
    }

    const AuctionRegistrationQueryRelayPayload relay =
        CopyAuctionPayload<AuctionRegistrationQueryRelayPayload>(payload);
    const AuctionResultAskRegistedItemNumPayload& result = relay.result;
    if (!user) {
        static_cast<void>(oldsrv::auction_transaction::
            DrainUndeliverableRegistrationQuery(relay.route_uid, result));
        return 0;
    }
    if (result.payment_type > 1u || result.registed_item_count < -2 ||
        result.charac_no != user->getCurCharacNo()) {
        return 0;
    }
    oldsrv::auction_transaction::RegistrationIdentity pending_identity;
    if (oldsrv::auction_transaction::ResolveRegistrationQuery(
            user, result, &pending_identity) !=
        oldsrv::auction_transaction::RESOLUTION_MATCHED_OWNER) {
        // A delayed, duplicated, UID-recycled, or field-mismatched phase-1
        // response must never reach the fee/item reservation branch.
        static_cast<void>(oldsrv::auction_transaction::
            DrainUndeliverableRegistrationQuery(user->GetUID(), result));
        return 0;
    }
    RegistrationQueryResolutionGuard query_guard(user, pending_identity);

    for (int n4 = 0; n4 <= 4; ++n4) {
        if (kAuctionDelayTraceCharacters[n4] == user->getCurCharacNo()) {
            cMyTrace trace(
                "virtual int Inter_AuctionResultAskRegistedItemNum::dispatch_sig(CUser*, char*, int)",
                14243,
                0);
            trace("Trace Auction Delay, %s(%d)",
                  "ACK AuctionResultAskRegistedItemNum",
                  user->getCurCharacNo());
            break;
        }
    }

    const PAY_TYPE payment_type = static_cast<PAY_TYPE>(result.payment_type);
    if (result.registed_item_count == -1) {
        static_cast<void>(SendAuctionFailure(
            user, ENUM_CMDPACKET_AUCTION_REGIST_ITEM, 158, payment_type));
        return 0;
    }
    if (result.registed_item_count == -2) {
        static_cast<void>(SendAuctionFailure(
            user, ENUM_CMDPACKET_AUCTION_REGIST_ITEM, 145, payment_type));
        return 0;
    }

    if (user->isAffectedPremium(static_cast<ENUM_PREMIUM_TYPE>(29))) {
        const int max_registed_item_count =
            result.payment_type == 1 ? 10 : 30;
        if (result.registed_item_count >= max_registed_item_count) {
            static_cast<void>(SendAuctionFailure(
                user, ENUM_CMDPACKET_AUCTION_REGIST_ITEM, 151, payment_type));
            return 0;
        }
    } else {
        const int max_registed_item_count =
            result.payment_type == 1 ? 3 : 10;
        if (result.registed_item_count >= max_registed_item_count) {
            static_cast<void>(SendAuctionFailure(
                user, ENUM_CMDPACKET_AUCTION_REGIST_ITEM, 151, payment_type));
            return 0;
        }
    }

    const int auction_fee = result.payment_type == 1 ? 0 : 10000;
    if (user->getCurCharacMoney() < auction_fee) {
        static_cast<void>(SendAuctionFailure(
            user, ENUM_CMDPACKET_AUCTION_REGIST_ITEM, 144, payment_type));
        return 0;
    }

    int cera_avatar_price = 0;
    if (result.payment_type == 1) {
        cera_avatar_price = auction_gold::ServiceGoldAmount(result.item_index);
    }

    PCK_AUCTION_REGIST_ITEM_GA request;
    AuctionRegistItemGaBody& request_body = AuctionRegistItemGaBodyOf(request);
    request_body.user_uid = user->GetUID();
    request_body.charac_no = user->getCurCharacNo();
    std::strncpy(request_body.charac_name,
                 user->getCurCharacR()->fields_.character_name_,
                 sizeof(request_body.charac_name));
    request_body.is_affected_premium =
        static_cast<uint8_t>(user->isAffectedPremium(
            static_cast<ENUM_PREMIUM_TYPE>(29)));
    request_body.field_28 = result.field_15;
    request_body.field_2c = result.field_19;
    request_body.curr_charac_black_count = user->getCurrCharacBlackCount();
    request_body.field_95 = result.field_1d;
    request_body.category = result.category;

    CInventory* const inventory = user->getCurCharacInvenW();
    int inventory_type = 6;
    Inven_Item inventory_item;

    if (result.item_index != 0) {
        if (result.item_space == 1) {
            inventory_type = 2;
        } else if (result.item_space == 7) {
            inventory_type = 3;
        } else if (result.item_space == 0) {
            inventory_type = 1;
        } else {
            static_cast<void>(SendAuctionFailure(
                user, ENUM_CMDPACKET_AUCTION_REGIST_ITEM, 145, payment_type));
            return 0;
        }

        if (auction_gold::IsServiceGold(result.item_index)) {
            if (result.payment_type != 1) {
                static_cast<void>(SendAuctionFailure(
                    user,
                    ENUM_CMDPACKET_AUCTION_REGIST_ITEM,
                    145,
                    payment_type));
                return 0;
            }
            request.setCategory(18);
            request_body.item.add_info_ = result.item_count;
            request_body.emblem.init();
            request_body.item.seal_or_state_ = 0;
            request_body.item.item_id_ = result.item_index;
            request_body.item.avatar_select_ = 0;
            request_body.item.extend_info_ = 0;
            const size_t account_length = std::strlen(user->get_acc_name());
            std::strncpy(request_body.account_name,
                         user->get_acc_name(),
                         account_length);
            oldsrv::auction_transaction::RegistrationReservationPlan plan;
            plan.registration_fee =
                static_cast<unsigned int>(cera_avatar_price);
            plan.money_reason = 38;
            plan.virtual_item = true;
            if (!oldsrv::auction_transaction::BeginRegistrationCommit(
                    user, pending_identity, plan)) {
                if (oldsrv::auction_transaction::CancelRegistrationCommit(
                        user, pending_identity, 147u)) {
                    query_guard.Release();
                } else {
                    static_cast<void>(SendAuctionFailure(
                        user,
                        ENUM_CMDPACKET_AUCTION_REGIST_ITEM,
                        147,
                        payment_type));
                }
                return 0;
            }
            query_guard.Release();
            if (!GlobalData::s_cera_auction_proxy ||
                GlobalData::s_cera_auction_proxy->SendPacket(
                    reinterpret_cast<nsl::PACKET_HEADER*>(&request)) == 0) {
                static_cast<void>(oldsrv::auction_transaction::
                    CancelRegistrationCommit(
                        user, pending_identity, 140u));
            }
            return 0;
        }

        inventory_item = inventory->GetInvenSlot(inventory_type,
                                                 result.item_slot);
        if (static_cast<uint32_t>(inventory_item.item_id_) !=
                result.item_index ||
            inventory_item.item_id_ == 4332) {
            static_cast<void>(SendAuctionFailure(
                user, ENUM_CMDPACKET_AUCTION_REGIST_ITEM, 145, payment_type));
            return 0;
        }

        if (IsTradeLimitAttachTypeItemByUser(*user,
                                             inventory_type,
                                             result.item_slot)) {
            bool can_move = true;
            CheckItemTradeLimitCountToMoveByUser(*user,
                                                 inventory_type,
                                                 result.item_slot,
                                                 can_move);
            if (!can_move) {
                static_cast<void>(SendAuctionFailure(
                    user,
                    ENUM_CMDPACKET_AUCTION_REGIST_ITEM,
                    114,
                    payment_type));
                return 0;
            }
        }

        if (!inventory_item.isEquipableItemType() &&
            inventory_item.add_info_ < result.item_count) {
            static_cast<void>(SendAuctionFailure(
                user, ENUM_CMDPACKET_AUCTION_REGIST_ITEM, 146, payment_type));
            return 0;
        }

        CItem* const item = G_CDataManager()->find_item(
            static_cast<int>(inventory_item.item_id_));
        if (!item || !item->isPackagable()) {
            static_cast<void>(SendAuctionFailure(
                user, ENUM_CMDPACKET_AUCTION_REGIST_ITEM, 145, payment_type));
            return 0;
        }

        if (item->vtable_->is_avatar_item(item)) {
            const int expire_date = inventory->GetAvatarItemMgrR()->GetExpireDate(
                inventory_item.add_info_);
            if (expire_date != 0 &&
                GlobalData::s_systemTime_.getCurSec() > expire_date) {
                static_cast<void>(SendAuctionFailure(
                    user,
                    ENUM_CMDPACKET_AUCTION_REGIST_ITEM,
                    145,
                    payment_type));
                return 0;
            }
        } else if (item->getUsablePeriod() || item->getExpirationDate()) {
            // Preserve the original second test even though the outer
            // condition makes its success path redundant.
            if (!item->getUsablePeriod() && !item->getExpirationDate()) {
                static_cast<void>(SendAuctionFailure(
                    user,
                    ENUM_CMDPACKET_AUCTION_REGIST_ITEM,
                    145,
                    payment_type));
                return 0;
            }
            const int expiration_date =
                86400 * static_cast<int>(inventory_item.avatar_select_) +
                1151683200;
            if (expiration_date <= GlobalData::s_systemTime_.getCurSec()) {
                static_cast<void>(SendAuctionFailure(
                    user,
                    ENUM_CMDPACKET_AUCTION_REGIST_ITEM,
                    145,
                    payment_type));
                return 0;
            }
        }

        if (inventory_item.item_category_ == 5 &&
            !inventory->GetCreatureMgrR()->FindCreatureItem(
                inventory_item.add_info_)) {
            static_cast<void>(SendAuctionFailure(
                user, ENUM_CMDPACKET_AUCTION_REGIST_ITEM, 145, payment_type));
            return 0;
        }

        if (!request_body.is_affected_premium && item->GetCashPrice() &&
            !G_CDataManager()->is_AuctionRegFreeCeraItem(result.item_index)) {
            static_cast<void>(SendAuctionFailure(
                user, ENUM_CMDPACKET_AUCTION_REGIST_ITEM, 149, payment_type));
            return 0;
        }

        switch (item->GetAttachType()) {
        case 1:
        case 2:
        case 5:
            static_cast<void>(SendAuctionFailure(
                user, ENUM_CMDPACKET_AUCTION_REGIST_ITEM, 145, payment_type));
            return 0;
        case 3:
            if (inventory_item.seal_or_state_ != 1) {
                static_cast<void>(SendAuctionFailure(
                    user,
                    ENUM_CMDPACKET_AUCTION_REGIST_ITEM,
                    145,
                    payment_type));
                return 0;
            }
            break;
        default:
            break;
        }

        if (inventory_item.upgrade_separate_.IsTradeRestriction()) {
            static_cast<void>(SendAuctionFailure(
                user, ENUM_CMDPACKET_AUCTION_REGIST_ITEM, 145, payment_type));
            return 0;
        }

        if (item->vtable_->is_avatar_item(item)) {
            const WongWork::CAvatarItemMgr* const avatar_items =
                inventory->GetAvatarItemMgrR();
            if (WongWork::CAvatarItemMgr::IsTempKey(
                    inventory_item.add_info_) ||
                avatar_items->GetExpireDate(inventory_item.add_info_)) {
                static_cast<void>(SendAuctionFailure(
                    user,
                    ENUM_CMDPACKET_AUCTION_REGIST_ITEM,
                    145,
                    payment_type));
                return 0;
            }
        }

        request_body.item.add_info_ = inventory_item.isEquipableItemType()
            ? inventory_item.add_info_
            : result.item_count;
        request_body.item.item_attr_ = static_cast<uint8_t>(
            inventory_item.GetItemAttr());
        request_body.emblem.init();

        if (item->vtable_->is_avatar_item(item)) {
            const WongWork::CAvatarItemMgr* const avatar_items =
                inventory->GetAvatarItemMgrR();
            std::memcpy(&request_body.emblem,
                        avatar_items->getJewelSocketData(
                            inventory_item.add_info_),
                        sizeof(request_body.emblem));
            const stAvatarExpansionInfo_t* const expansion =
                avatar_items->GetExpansionInfo(inventory_item.add_info_);
            if (expansion) {
                std::memcpy(&request_body.expansion,
                            expansion,
                            sizeof(request_body.expansion));
            } else {
                request_body.expansion.init();
            }
            if (request_body.emblem.sockets[0].socket_type) {
                request_body.item.item_attr_ =
                    static_cast<uint8_t>(
                        (request_body.item.item_attr_ & 0xe0u) | 1u);
            }
        }

        request_body.item.seal_or_state_ = inventory_item.seal_or_state_;
        request_body.item.item_id_ = inventory_item.item_id_;
        request_body.item.avatar_select_ = inventory_item.avatar_select_;
        request_body.item.extend_info_ = inventory_item.extend_info_;
        inventory_item.amplify_option_.getValues(
            request_body.item.amplify_type_,
            request_body.item.amplify_value_);
        std::memcpy(&request_body.item.globally_unique_id_,
                    &inventory_item.globally_unique_id_,
                    sizeof(request_body.item.globally_unique_id_));
        std::memcpy(&request_body.item.random_option_,
                    &inventory_item.chronicle_random_option_.random_option(),
                    sizeof(request_body.item.random_option_));
        request_body.item.upgrade_separate_.SetUpgradeSeparate(
            static_cast<uint8_t>(
                inventory_item.upgrade_separate_.GetUpgradeSeparate()));

        if (item->vtable_->is_random_option(item)) {
            if (request_body.category.category_0 == 0) {
                request_body.category.category_0 = 30000;
            }
            if (request_body.category.category_1 == 0) {
                request_body.category.category_1 = 30000;
            }
            if (request_body.category.category_2 == 0) {
                request_body.category.category_2 = 30000;
            }
        }
        request_body.category._sort();
    }

    const size_t account_length = std::strlen(user->get_acc_name());
    std::strncpy(request_body.account_name,
                 user->get_acc_name(),
                 account_length);
    oldsrv::auction_transaction::RegistrationReservationPlan plan;
    plan.inventory_type = inventory_type;
    plan.item_slot = result.item_slot;
    plan.registration_fee = static_cast<unsigned int>(auction_fee);
    plan.virtual_item = inventory_item.item_id_ == 0;
    plan.avatar_item = inventory_item.item_category_ == 8;
    plan.creature_item = inventory_item.IsCreatureItemType();
    plan.item = inventory_item;
    plan.item_count = inventory_item.isEquipableItemType()
                          ? 1
                          : result.item_count;
    if (!oldsrv::auction_transaction::BeginRegistrationCommit(
            user, pending_identity, plan)) {
        if (oldsrv::auction_transaction::CancelRegistrationCommit(
                user, pending_identity, 148u)) {
            query_guard.Release();
        } else {
            static_cast<void>(SendAuctionFailure(
                user, ENUM_CMDPACKET_AUCTION_REGIST_ITEM, 148, payment_type));
        }
        return 0;
    }
    query_guard.Release();
    if (!GlobalData::s_auction_proxy ||
        GlobalData::s_auction_proxy->SendPacket(
            reinterpret_cast<nsl::PACKET_HEADER*>(&request)) == 0) {
        static_cast<void>(oldsrv::auction_transaction::
            CancelRegistrationCommit(user, pending_identity, 140u));
    }
    return 0;
}

// IDA_EA: 0x84EDD74
// IDA_NAME: _ZN25Inter_AuctionResultRegistC2Ev
Inter_AuctionResultRegist::Inter_AuctionResultRegist() : ISigDispatcher() {}

// IDA_EA: 0x84F893A / 0x84F896A
// IDA_NAME: _ZN25Inter_AuctionResultRegistD2Ev / D0Ev
Inter_AuctionResultRegist::~Inter_AuctionResultRegist() {}

// IDA_EA: 0x84D6AD6
// IDA_NAME: _ZN25Inter_AuctionResultRegist12dispatch_sigEP5CUserPci
int Inter_AuctionResultRegist::dispatch_sig(CUser* user,
                                            char* payload,
                                            int payload_size) {
    if (!user || !payload ||
        payload_size != static_cast<int>(sizeof(AuctionSimpleResultPayload))) {
        return 0;
    }
    const AuctionSimpleResultPayload response =
        CopyAuctionPayload<AuctionSimpleResultPayload>(payload);
    if (response.charac_no != user->getCurCharacNo()) {
        return 0;
    }

    for (int n4 = 0; n4 <= 4; ++n4) {
        if (kAuctionDelayTraceCharacters[n4] == user->getCurCharacNo()) {
            cMyTrace trace(
                "virtual int Inter_AuctionResultRegist::dispatch_sig(CUser*, char*, int)",
                15028,
                0);
            trace("Trace Auction Delay, %s(%d)",
                  "ACK AuctionResultRegist",
                  user->getCurCharacNo());
            break;
        }
    }

    if (response.payment_type > 1u) {
        return 0;
    }
    // The service bridge has already locked this exact terminal decision and
    // moved it to the stable owner-keyed saga.  Finalize and send only on the
    // game/user thread; a failed Send leaves the packet pending for retry.
    static_cast<void>(
        oldsrv::auction_transaction::ResumeDeferredAuctionOperation(user));
    return 0;
}

// IDA_EA: 0x84EDD90
// IDA_NAME: _ZN26Inter_AuctionResultBiddingC2Ev
Inter_AuctionResultBidding::Inter_AuctionResultBidding()
    : ISigDispatcher() {}

// IDA_EA: 0x84F88EC / 0x84F891C
// IDA_NAME: _ZN26Inter_AuctionResultBiddingD2Ev / D0Ev
Inter_AuctionResultBidding::~Inter_AuctionResultBidding() {}

// IDA_EA: 0x84D6CA4
// IDA_NAME: _ZN26Inter_AuctionResultBidding12dispatch_sigEP5CUserPci
int Inter_AuctionResultBidding::dispatch_sig(CUser* user,
                                             char* payload,
                                             int payload_size) {
    if (user) {
        return dispatch_sig_taiwan(user, payload, payload_size);
    }
    return 0;
}

// IDA_EA: 0x84D6CDA
// IDA_NAME: _ZN26Inter_AuctionResultBidding19dispatch_sig_taiwanEP5CUserPci
int Inter_AuctionResultBidding::dispatch_sig_taiwan(CUser* user,
                                                    char* payload,
                                                    int payload_size) {
    if (!user || !payload ||
        (payload_size != static_cast<int>(sizeof(AuctionBiddingRelayPayload)) &&
         payload_size !=
             static_cast<int>(sizeof(PointAuctionBiddingRelayPayload)))) {
        return 0;
    }
    AuctionResultBiddingPayload response = {};
    uint32_t relay_value_0 = 0u;
    uint32_t relay_value_1 = 0u;
    if (payload_size == static_cast<int>(sizeof(AuctionBiddingRelayPayload))) {
        const AuctionBiddingRelayPayload relay =
            CopyAuctionPayload<AuctionBiddingRelayPayload>(payload);
        if (relay.result.payment_type != 0u) {
            return 0;
        }
        response = relay.result;
        relay_value_0 = relay.relay_value_0;
        relay_value_1 = relay.relay_value_1;
    } else {
        const PointAuctionBiddingRelayPayload relay =
            CopyAuctionPayload<PointAuctionBiddingRelayPayload>(payload);
        if (relay.common.result.payment_type != 1u) {
            return 0;
        }
        response = relay.common.result;
        relay_value_0 = relay.common.relay_value_0;
        relay_value_1 = relay.common.relay_value_1;
    }
    // The two correlation values are deliberately parsed even before the
    // pending-operation gate consumes them.  Keeping them typed prevents the
    // service relay tail from being silently ignored or accepted truncated.
    static_cast<void>(relay_value_0);
    static_cast<void>(relay_value_1);
    if (response.charac_no != user->getCurCharacNo()) {
        return 0;
    }

    for (int n4 = 0; n4 <= 4; ++n4) {
        if (kAuctionDelayTraceCharacters[n4] == user->getCurCharacNo()) {
            cMyTrace trace(
                "int Inter_AuctionResultBidding::dispatch_sig_taiwan(CUser*, char*, int)",
                15378,
                0);
            trace("Trace Auction Delay, %s(%d)",
                  "ACK AuctionResultBidding",
                  user->getCurCharacNo());
            break;
        }
    }

    if (response.payment_type > 1u) {
        return 0;
    }
    // relay_value_0/1 were authenticated by the bridge before the operation
    // entered the terminal map.  The user-thread resume owns billing,
    // inventory publication and the one client send as a single retryable
    // terminal action.
    static_cast<void>(relay_value_0);
    static_cast<void>(relay_value_1);
    static_cast<void>(
        oldsrv::auction_transaction::ResumeDeferredAuctionOperation(user));
    return 0;
}

// IDA_EA: 0x84EDDAC
// IDA_NAME: _ZN31Inter_AuctionResultRegistCancelC2Ev
Inter_AuctionResultRegistCancel::Inter_AuctionResultRegistCancel()
    : ISigDispatcher() {}

// IDA_EA: 0x84F889E / 0x84F88CE
// IDA_NAME: _ZN31Inter_AuctionResultRegistCancelD2Ev / D0Ev
Inter_AuctionResultRegistCancel::~Inter_AuctionResultRegistCancel() {}

// IDA_EA: 0x84D741C
// IDA_NAME: _ZN31Inter_AuctionResultRegistCancel12dispatch_sigEP5CUserPci
int Inter_AuctionResultRegistCancel::dispatch_sig(CUser* user,
                                                  char* payload,
                                                  int payload_size) {
    if (!user || !payload ||
        payload_size != static_cast<int>(sizeof(AuctionSimpleResultPayload))) {
        return 0;
    }
    const AuctionSimpleResultPayload response =
        CopyAuctionPayload<AuctionSimpleResultPayload>(payload);
    if (response.charac_no != user->getCurCharacNo()) {
        return 0;
    }

    for (int n4 = 0; n4 <= 4; ++n4) {
        if (kAuctionDelayTraceCharacters[n4] == user->getCurCharacNo()) {
            cMyTrace trace(
                "virtual int Inter_AuctionResultRegistCancel::dispatch_sig(CUser*, char*, int)",
                15496,
                0);
            trace("Trace Auction Delay, %s(%d)",
                  "ACK AuctionResultRegistCancel",
                  user->getCurCharacNo());
            break;
        }
    }

    PacketGuard packet;
    const unsigned char result = response.result;
    if (response.payment_type > 1u ||
        !auction_client_protocol::BuildSimpleAuctionResult(
            *packet.get(),
            ENUM_CMDPACKET_AUCTION_REGIST_CANCEL,
            result != 0u,
            response.error_code,
            static_cast<uint8_t>(response.payment_type))) {
        return 0;
    }
    static_cast<void>(user->Send(packet));
    return 0;
}

// IDA_EA: 0x84EDDC8
// IDA_NAME: _ZN27Inter_AuctionResultItemListC2Ev
Inter_AuctionResultItemList::Inter_AuctionResultItemList()
    : ISigDispatcher() {}

// IDA_EA: 0x84F8850 / 0x84F8880
// IDA_NAME: _ZN27Inter_AuctionResultItemListD2Ev / D0Ev
Inter_AuctionResultItemList::~Inter_AuctionResultItemList() {}

// IDA_EA: 0x84D75BC
// IDA_NAME: _ZN27Inter_AuctionResultItemList12dispatch_sigEP5CUserPci
int Inter_AuctionResultItemList::dispatch_sig(CUser* user,
                                              char* payload,
                                              int payload_size) {
    if (!user || !payload ||
        payload_size < static_cast<int>(sizeof(AuctionVariableListPrefix))) {
        return 0;
    }
    const AuctionVariableListPrefix response =
        CopyAuctionPayload<AuctionVariableListPrefix>(payload);
    if (response.charac_no != user->getCurCharacNo()) {
        return 0;
    }

    for (int n4 = 0; n4 <= 4; ++n4) {
        if (kAuctionDelayTraceCharacters[n4] == user->getCurCharacNo()) {
            cMyTrace trace(
                "virtual int Inter_AuctionResultItemList::dispatch_sig(CUser*, char*, int)",
                15531,
                0);
            trace("Trace Auction Delay, %s(%d)",
                  "ACK AuctionResultItemList",
                  user->getCurCharacNo());
            break;
        }
    }

    const char* const body = payload + sizeof(response);
    const size_t body_size =
        static_cast<size_t>(payload_size) - sizeof(response);
    PacketGuard packet;
    if (!auction_client_protocol::BuildSearchResultSuccess(
            *packet.get(), body, body_size)) {
        return 0;
    }
    static_cast<void>(user->Send(packet));
    return 0;
}

// IDA_EA: 0x84EDDE4
// IDA_NAME: _ZN34Inter_AuctionResultMyRegistedItemsC2Ev
Inter_AuctionResultMyRegistedItems::Inter_AuctionResultMyRegistedItems()
    : ISigDispatcher() {}

// IDA_EA: 0x84F8802 / 0x84F8832
// IDA_NAME: _ZN34Inter_AuctionResultMyRegistedItemsD2Ev / D0Ev
Inter_AuctionResultMyRegistedItems::~Inter_AuctionResultMyRegistedItems() {}

// IDA_EA: 0x84D7758
// IDA_NAME: _ZN34Inter_AuctionResultMyRegistedItems12dispatch_sigEP5CUserPci
int Inter_AuctionResultMyRegistedItems::dispatch_sig(CUser* user,
                                                      char* payload,
                                                      int payload_size) {
    if (!user || !payload ||
        payload_size < static_cast<int>(sizeof(AuctionVariableListPrefix))) {
        return 0;
    }
    const AuctionVariableListPrefix response =
        CopyAuctionPayload<AuctionVariableListPrefix>(payload);
    if (response.charac_no != user->getCurCharacNo()) {
        return 0;
    }

    for (int n4 = 0; n4 <= 4; ++n4) {
        if (kAuctionDelayTraceCharacters[n4] == user->getCurCharacNo()) {
            cMyTrace trace(
                "virtual int Inter_AuctionResultMyRegistedItems::dispatch_sig(CUser*, char*, int)",
                15597,
                0);
            trace("Trace Auction Delay, %s(%d)",
                  "ACK AuctionResultMyRegistedItems",
                  user->getCurCharacNo());
            break;
        }
    }

    const char* const body = payload + sizeof(response);
    const size_t body_size =
        static_cast<size_t>(payload_size) - sizeof(response);
    PacketGuard packet;
    if (!auction_client_protocol::BuildMyRegistedResultSuccess(
            *packet.get(), body, body_size)) {
        return 0;
    }
    static_cast<void>(user->Send(packet));
    return 0;
}

// IDA_EA: 0x84EDE00
// IDA_NAME: _ZN28Inter_AuctionResultMyBiddingC2Ev
Inter_AuctionResultMyBidding::Inter_AuctionResultMyBidding()
    : ISigDispatcher() {}

// IDA_EA: 0x84F87B4 / 0x84F87E4
// IDA_NAME: _ZN28Inter_AuctionResultMyBiddingD2Ev / D0Ev
Inter_AuctionResultMyBidding::~Inter_AuctionResultMyBidding() {}

// IDA_EA: 0x84D78F4
// IDA_NAME: _ZN28Inter_AuctionResultMyBidding12dispatch_sigEP5CUserPci
int Inter_AuctionResultMyBidding::dispatch_sig(CUser* user,
                                               char* payload,
                                               int payload_size) {
    if (!user || !payload ||
        payload_size < static_cast<int>(sizeof(AuctionVariableListPrefix))) {
        return 0;
    }
    const AuctionVariableListPrefix response =
        CopyAuctionPayload<AuctionVariableListPrefix>(payload);
    if (response.charac_no != user->getCurCharacNo()) {
        return 0;
    }

    for (int n4 = 0; n4 <= 4; ++n4) {
        if (kAuctionDelayTraceCharacters[n4] == user->getCurCharacNo()) {
            cMyTrace trace(
                "virtual int Inter_AuctionResultMyBidding::dispatch_sig(CUser*, char*, int)",
                15665,
                0);
            trace("Trace Auction Delay, %s(%d)",
                  "ACK AuctionResultMyBidding",
                  user->getCurCharacNo());
            break;
        }
    }

    const char* const body = payload + sizeof(response);
    const size_t body_size =
        static_cast<size_t>(payload_size) - sizeof(response);
    PacketGuard packet;
    if (!auction_client_protocol::BuildMyBiddingResultSuccess(
            *packet.get(), body, body_size)) {
        return 0;
    }
    static_cast<void>(user->Send(packet));
    return 0;
}
