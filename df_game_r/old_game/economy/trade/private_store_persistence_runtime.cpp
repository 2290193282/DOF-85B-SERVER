#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/economy/trade/private_store_display_transaction.h"
#include "old_game/economy/trade/private_store_persistence_submission.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <new>

#include "common/manager/global_data.h"
#include "infra/log/format/trace.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "old_data/db/mail/mailbox_payload.h"
#include "old_game/economy/mail/mailbox_system_multi_mail_payload.h"

namespace private_store {

struct PrivateStorePersistenceBatch::Impl {
    Impl()
        : store_save(0),
          money_mail(0),
          item_mail_count(0),
          submitted(false) {
        item_mails[0] = 0;
        item_mails[1] = 0;
    }
    ~Impl() {
        delete store_save;
        delete money_mail;
        delete item_mails[0];
        delete item_mails[1];
    }

    CStreamGuard* store_save;
    CStreamGuard* money_mail;
    CStreamGuard* item_mails[2];
    unsigned int item_mail_count;
    bool submitted;
};

PrivateStorePersistenceBatch::PrivateStorePersistenceBatch()
    : impl_(new (std::nothrow) Impl()) {}

PrivateStorePersistenceBatch::~PrivateStorePersistenceBatch() {
    delete impl_;
}

bool PrivateStorePersistenceBatch::PrepareStoreSave(
    CUser* seller,
    const PrivateStoreItem* prepared_items,
    unsigned int item_count,
    bool use_doll) {
    if (!impl_ || impl_->submitted || impl_->store_save || !seller ||
        !prepared_items || item_count != 14u || !GlobalData::s_stream_pool ||
        !GlobalData::s_msgq_mgr || seller->get_charac_no(-1) <= 0) {
        return false;
    }

    Stream* const stream =
        GlobalData::s_stream_pool->Acquire("PrivateStore.cpp", 3014);
    if (!stream) {
        return false;
    }
    CStreamGuard* const guard =
        new (std::nothrow) CStreamGuard(stream, true);
    if (!guard) {
        GlobalData::s_stream_pool->Free(stream);
        return false;
    }

    *guard << 119;
    *guard << seller->GetUID();
    SIG_PRIVATE_STORE* const payload = guard->GetInBuffer<SIG_PRIVATE_STORE>();
    if (!payload) {
        delete guard;
        return false;
    }
    std::memset(payload, 0, sizeof(*payload));
    payload->charac_no = static_cast<uint32_t>(seller->get_charac_no(-1));
    // PrivateStoreItem::operator= follows Inven_Item::setCopy and therefore
    // omits the ten-byte GUID.  Persistence is an ownership record, so copy
    // the byte-exact prepared image instead of manufacturing new identities.
    std::memcpy(payload->item,
                prepared_items,
                sizeof(payload->item));
    for (unsigned int index = 0; index < 14u; ++index) {
        if (payload->item[index].state == 0) {
            // Inven_Item::reset intentionally leaves the ownership GUID
            // untouched.  An empty persistence slot must not retain a prior
            // item's identity or uninitialized constructor bytes.
            std::memset(&payload->item[index],
                        0,
                        sizeof(payload->item[index]));
        }
    }
    payload->use_doll = use_doll ? 1 : 0;
    impl_->store_save = guard;
    return true;
}

bool PrivateStorePersistenceBatch::PrepareMoneyMail(
    const char* title,
    const Inven_Item& item,
    unsigned int money,
    unsigned int receiver_charac_no,
    const char* text,
    int text_length,
    ENUM_SERVER_GROUP server_group) {
    if (!impl_ || impl_->submitted || impl_->money_mail || !title || !text ||
        money == 0u || receiver_charac_no == 0u || text_length < 0 ||
        text_length > 255 || !GlobalData::s_stream_pool ||
        !GlobalData::s_msgq_mgr) {
        return false;
    }

    Stream* const stream =
        GlobalData::s_stream_pool->Acquire("PrivateStore.cpp", 2668);
    if (!stream) {
        return false;
    }
    CStreamGuard* const guard =
        new (std::nothrow) CStreamGuard(stream, true);
    if (!guard) {
        GlobalData::s_stream_pool->Free(stream);
        return false;
    }

    *guard << 128;
    *guard << -1;
    SIG_MAILBOX_SEND_NEW_MAIL* const payload =
        guard->GetInBuffer<SIG_MAILBOX_SEND_NEW_MAIL>();
    if (!payload) {
        delete guard;
        return false;
    }
    std::memset(payload, 0, sizeof(*payload));
    WongWork::CMailBoxHelper::_makeSendMailData(
        payload, title, 0, item, money, receiver_charac_no, text,
        text_length, 0u, 0);
    payload->request.server_group = server_group;
    payload->request.unlimit_flag = 0;
    payload->request.db_work = 0;
    impl_->money_mail = guard;
    return true;
}

bool PrivateStorePersistenceBatch::PrepareItemMail(
    const char* title,
    const Inven_Item* items,
    unsigned int item_count,
    unsigned int sender,
    unsigned int receiver_charac_no,
    const char* text,
    int text_length,
    unsigned int occurrence_days,
    ENUM_SERVER_GROUP server_group,
    bool unlimit) {
    if (!impl_ || impl_->submitted || impl_->item_mail_count != 0u ||
        !title || !items || !text || item_count == 0u || item_count > 14u ||
        receiver_charac_no == 0u || text_length < 0 || text_length > 255 ||
        static_cast<std::size_t>(text_length) != std::strlen(text) ||
        std::strlen(title) >=
            sizeof(((SIG_MAILBOX_SEND_SYSTEM_MULTI_MAIL*)0)->title) ||
        !GlobalData::s_stream_pool || !GlobalData::s_msgq_mgr) {
        return false;
    }

    const unsigned int mail_count = (item_count + 9u) / 10u;
    unsigned int item_offset = 0u;
    for (unsigned int mail_index = 0; mail_index < mail_count; ++mail_index) {
        Stream* const stream = GlobalData::s_stream_pool->Acquire(
            "PrivateStore.cpp", 961);
        if (!stream) {
            return false;
        }
        CStreamGuard* const guard =
            new (std::nothrow) CStreamGuard(stream, true);
        if (!guard) {
            GlobalData::s_stream_pool->Free(stream);
            return false;
        }
        impl_->item_mails[mail_index] = guard;
        impl_->item_mail_count = mail_index + 1u;

        *guard << 676;
        *guard << -1;
        SIG_MAILBOX_SEND_SYSTEM_MULTI_MAIL* const payload =
            guard->GetInBuffer<SIG_MAILBOX_SEND_SYSTEM_MULTI_MAIL>();
        if (!payload) {
            return false;
        }
        std::memset(payload, 0, sizeof(*payload));
        std::strncpy(payload->title, title, sizeof(payload->title) - 1u);
        std::strncpy(payload->letter_text,
                     text,
                     sizeof(payload->letter_text) - 1u);

        const unsigned int remaining = item_count - item_offset;
        const unsigned int current_count =
            remaining < 10u ? remaining : 10u;
        for (unsigned int index = 0; index < current_count; ++index) {
            std::memcpy(&payload->items[index],
                        &items[item_offset + index],
                        sizeof(payload->items[index]));
        }
        payload->item_count = current_count;
        payload->sender = mail_index == 0u ? sender : 0u;
        payload->charac_no = receiver_charac_no;
        payload->text_length = text_length;
        payload->occurrence_days = occurrence_days;
        payload->server_group = server_group;
        payload->unlimit_flag = unlimit ? 1 : 0;
        payload->letter_stat = 1;
        item_offset += current_count;
    }
    return item_offset == item_count;
}

bool PrivateStorePersistenceBatch::Submit() {
    if (!impl_ || impl_->submitted ||
        (!impl_->store_save && !impl_->money_mail &&
         impl_->item_mail_count == 0u) ||
        !GlobalData::s_msgq_mgr) {
        return false;
    }

    // Mail requests precede the store snapshot.  Queue ownership is accepted
    // for the whole group at once; if validation rejects any member, no
    // stream leaves its guard and the caller can retain/rollback live items.
    CStreamGuard* guards[4] = {};
    unsigned int guard_count = 0u;
    for (unsigned int index = 0; index < impl_->item_mail_count; ++index) {
        guards[guard_count++] = impl_->item_mails[index];
    }
    if (impl_->money_mail) guards[guard_count++] = impl_->money_mail;
    if (impl_->store_save) guards[guard_count++] = impl_->store_save;
    const int queued = GlobalData::s_msgq_mgr->put_batch(
        MsgQueueMgr::DB_Q, guards, guard_count);
    if (queued != 1) {
        return false;
    }
    impl_->submitted = true;
    return true;
}


// IDA_EA: 0x85CA116
// IDA_NAME: _ZN13private_store13CPrivateStore16SavePrivateStoreEv
// DEMANGLED: private_store::CPrivateStore::SavePrivateStore(void)
void CPrivateStore::SavePrivateStore() {
    if (!seller || items.size() < 14u) {
        return;
    }
    PrivateStoreItem prepared_items[14];
    std::memcpy(prepared_items,
                &items[0],
                sizeof(prepared_items));
    PrivateStorePersistenceBatch submission;
    if (!submission.PrepareStoreSave(
            seller, prepared_items, 14u, isDollCreated() != 0) ||
        !submission.Submit()) {
        LogManager::logFormat(
            1,
            "PrivateStore.cpp",
            "private_store::CPrivateStore::SavePrivateStore",
            3014,
            "private store save queue rejected charac_no=%d",
            seller->get_charac_no(-1));
    }
}

// IDA_EA: 0x85C7800
// IDA_NAME: _ZN13private_store13CPrivateStore15CompleteDisplayEPKct
// DEMANGLED: private_store::CPrivateStore::CompleteDisplay(char const*,unsigned short)
int CPrivateStore::CompleteDisplay(const char* display_name, uint16_t doll_slot) {
    error_handler.Set(seller, 1, ENUM_CMDPACKET_COMPLETE_DISPLAY);
    if (!seller || !display_name || std::strlen(display_name) > 40u) return 0;
    if (!manager) {
        error_handler.Do(58);
        return 0;
    }

    // All fallible input, inventory, doll and queue preparation completes
    // before the first live mutation.  The subject allocation is also staged
    // so its commit is a non-allocating swap.
    std::string prepared_subject(display_name);
    PrivateStoreDisplayTransaction transaction(this, doll_slot);
    if (!transaction.Prepare()) {
        error_handler.Do(17);
        return 0;
    }
    PrivateStoreItem prepared_items[14];
    if (!transaction.CopyPreparedItems(prepared_items, 14u)) {
        error_handler.Do(17);
        return 0;
    }
    PrivateStorePersistenceBatch submission;
    if (!submission.PrepareStoreSave(
            seller, prepared_items, 14u, isDollCreated() != 0)) {
        error_handler.Do(17);
        return 0;
    }
    if (!transaction.Commit()) {
        error_handler.Do(17);
        return 0;
    }
    if (!submission.Submit()) {
        transaction.Rollback();
        error_handler.Do(17);
        return 0;
    }
    transaction.Publish();

    subject.swap(prepared_subject);
    seller->UpdateData();
    seller->send_itemspace(0);
    seller->send_itemspace(1);
    seller->getCurCharacInvenR()->SendItemLockListInven();
    seller->getCurCharacInvenR()->SendItemLockListAvatar();

    CPacketBufPrivate packet;
    if (packet.MakeNotipacketCompleteDisplay(
            GetSellerIndex(), subject, isDollCreated() != 0) == 1) {
        CBroadcastPrivate::Send(position.zone.village, position.zone.area,
                                packet);
    }
    packet.MakeCmdpacketCompleteDisplay(isDollCreated() != 0);
    seller->Send(packet);
    state = 2;
    return 1;
}

}  // namespace private_store
