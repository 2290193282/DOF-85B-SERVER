#include "old_game/economy/mail/mail_trade_runtime.h"

#include "common/manager/global_data.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/mail/mailbox_system_multi_mail_payload.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"

#include <cstddef>
#include <cstring>

namespace {

bool GetBoundedStringLength(const char* value,
                            std::size_t capacity,
                            std::size_t* length) {
    if (!value || !length) {
        return false;
    }
    for (std::size_t index = 0; index < capacity; ++index) {
        if (value[index] == '\0') {
            *length = index;
            return true;
        }
    }
    return false;
}

}  // namespace

namespace WongWork {

// IDA_EA: 0x8556B68
// IDA_NAME: _ZN8WongWork14CMailBoxHelper27ReqDBSendNewSystemMultiMailEPKcPK10Inven_ItemjjjS2_ij17ENUM_SERVER_GROUPb
// DEMANGLED: WongWork::CMailBoxHelper::ReqDBSendNewSystemMultiMail(char const*, Inven_Item const*, unsigned int, unsigned int, unsigned int, char const*, int, unsigned int, ENUM_SERVER_GROUP, bool)
int CMailBoxHelper::ReqDBSendNewSystemMultiMail(
    const char* title,
    const Inven_Item* items,
    unsigned int item_count,
    unsigned int sender,
    unsigned int charac_no,
    const char* text,
    int text_len,
    unsigned int occ_time,
    ENUM_SERVER_GROUP server_group,
    bool unlimit) {
    if (!title || !items || !text || item_count > 10u || item_count == 0u ||
        text_len < 0) {
        return 17;
    }

    std::size_t title_length = 0;
    std::size_t text_length = 0;
    const std::size_t title_capacity =
        sizeof(((SIG_MAILBOX_SEND_SYSTEM_MULTI_MAIL*)0)->title);
    const std::size_t text_capacity =
        sizeof(((SIG_MAILBOX_SEND_SYSTEM_MULTI_MAIL*)0)->letter_text);
    if (!GetBoundedStringLength(title, title_capacity, &title_length) ||
        !GetBoundedStringLength(text, text_capacity, &text_length) ||
        static_cast<std::size_t>(text_len) != text_length) {
        return 17;
    }

    StreamPool* const stream_pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!stream_pool || !queues) {
        return 1;
    }

    Stream* stream = stream_pool->Acquire("MailBox.cpp", 2327);
    if (!stream) {
        return 1;
    }
    CStreamGuard guard(stream, true);
    guard << 676;
    guard << -1;

    SIG_MAILBOX_SEND_SYSTEM_MULTI_MAIL* const payload =
        guard.GetInBuffer<SIG_MAILBOX_SEND_SYSTEM_MULTI_MAIL>();
    if (!payload) {
        return 1;
    }
    std::memset(payload, 0, sizeof(*payload));
    payload->sender_charac_no = 0;
    std::memcpy(payload->title, title, title_length + 1u);
    for (unsigned int index = 0; index < item_count; ++index) {
        // The DB payload owns the complete persisted item identity, including
        // the ten-byte GUID and option bytes that Inven_Item::setCopy omits.
        std::memcpy(&payload->items[index], &items[index], sizeof(items[index]));
    }
    payload->item_count = item_count;
    payload->sender = sender;
    payload->charac_no = charac_no;
    std::memcpy(payload->letter_text, text, text_length + 1u);
    payload->text_length = text_len;
    payload->occurrence_days = occ_time;
    payload->server_group = server_group;
    payload->unlimit_flag = unlimit ? 1 : 0;
    payload->letter_stat = 1;

    // A caller may only mutate/remove the live items after the DB queue has
    // accepted ownership of the complete request.
    return queues->put(MsgQueueMgr::DB_Q, guard) == 1 ? 0 : 1;
}

}  // namespace WongWork
