#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/economy/mall/auction_gold_item_ids.h"
#include "infra/log/format/trace.h"
#include "common/config.h"

#include "old_game/economy/mail/mail_trade_params.h"
#include "old_game/economy/mail/mail_trade_value_types.h"
#include "old_game/economy/mail/mailbox_wire_contract.h"
#include "old_game/economy/mail/mailbox_prepared_delete.h"
#include "old_data/db/mail/mailbox_payload.h"
#include "old_game/economy/mail/gm_native_mail.h"
#include "old_data/db/mail/letter_stat_payload.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/inventory/item_list.h"
#include "infra/security/policy/secu_gold_control_abi.h"
#include "old_game/economy/trade/trade_limit_item_abi.h"
#include "old_data/db/avatar_aura/db_avatar_change_owner.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/progression/career/monster_card_upgrade_state.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "common/manager/system_time.h"
#include "infra/concurrent/timer/timer_queue.h"

#include <algorithm>
#include <cstring>
#include <list>
#include <limits>

namespace {

const size_t kMailboxPackageLackCount = 20u;

size_t BoundedStringLength(const char* text, size_t capacity) {
    if (!text) {
        return capacity;
    }
    size_t length = 0;
    while (length < capacity && text[length] != 0) {
        ++length;
    }
    return length;
}

void DiscardPendingMailStreamsFrom(WongWork::CMailBox* mailbox,
                                   size_t original_size) {
    StreamPool* const pool = GlobalData::stream_pool();
    if (!mailbox || !pool) {
        return;
    }
    while (mailbox->pending_streams.size() > original_size) {
        Stream* const stream = mailbox->pending_streams.back();
        mailbox->pending_streams.pop_back();
        if (stream) {
            pool->Free(stream);
        }
    }
}

void MakeMailboxPackageItem(CUser* user,
                            const SIG_MAILBOX_MAIL_ENTRY& record,
                            uint32_t chronicle_value,
                            Inven_Item& package_item) {
    const int item_id = static_cast<int>(record.item_id);
    if (!item_id) {
        return;
    }

    if (item_id == 1) {
        package_item.item_id_ = item_id;
        package_item.add_info_ = record.add_info;
        package_item.avatar_select_ = record.endurance;
        return;
    }

    CItem* const item = G_CDataManager()->find_item(item_id);
    if (!item) {
        return;
    }

    // CItem's old virtual slot +0x08 initializes a physical Inven_Item from
    // the PVF prototype. The 0627 mail payload restores the fields it owns,
    // including the GUID bytes omitted by Inven_Item::setCopy. The appended
    // 0828 DB signal field restores Chronicle value_ independently from the
    // legacy 14-byte random-option record.
    const CItemVTable* const vtable =
        *reinterpret_cast<const CItemVTable* const*>(item);
    vtable->make_item(item, package_item);

    package_item.seal_or_state_ = record.seal_flag;
    package_item.item_id_ = item_id;
    package_item.add_info_ = record.add_info;
    package_item.SetItemAttr(record.upgrade);
    package_item.avatar_select_ = record.endurance;
    package_item.extend_info_ = static_cast<int32_t>(record.extend_info);
    std::memcpy(&package_item.globally_unique_id_,
                record.item_guid,
                sizeof(package_item.globally_unique_id_));
    package_item.amplify_option_.assign(record.amplify_option,
                                        record.amplify_value);
    std::memcpy(&package_item.chronicle_random_option_.random_option_,
                &record.random_option,
                sizeof(package_item.chronicle_random_option_.random_option_));
    package_item.chronicle_random_option_.value_ = chronicle_value;
    package_item.upgrade_separate_.SetUpgradeSeparateAndTradeRestriction(
        record.separate_upgrade);

    if (record.type == 4u && IsTradeLimitAttachTypeItem(package_item)) {
        package_item.SetTradeLimitCount(static_cast<uint8_t>(
            package_item.GetTradeLimitCount() - 1));
        user->history_log().ChangeItemLimitCount(
            1, -1, package_item.item_id_, -1, 4);
    }
}

bool PutMailboxLetter(PacketGuard* packet,
                      const SIG_MAILBOX_LIST* list,
                      const SIG_LETTER_INFO& letter) {
    if (!packet || !list) {
        return false;
    }
    const size_t sender_length = BoundedStringLength(
        letter.send_charac_name, sizeof(letter.send_charac_name));
    const size_t text_length = BoundedStringLength(
        letter.letter_text, sizeof(letter.letter_text));
    if (sender_length >= sizeof(letter.send_charac_name) ||
        text_length >= sizeof(letter.letter_text)) {
        return false;
    }
    return packet->put_int(static_cast<int>(letter.letter_id)) == 1 &&
           packet->put_int(letter.send_charac_no) == 1 &&
           packet->put_int(static_cast<int>(sender_length)) == 1 &&
           packet->put_str(letter.send_charac_name,
                           static_cast<int>(sender_length)) == 1 &&
           packet->put_int(static_cast<int>(text_length)) == 1 &&
           packet->put_str(letter.letter_text,
                           static_cast<int>(text_length)) == 1 &&
           packet->put_int(
               isUnlimitMail(list, static_cast<int>(letter.letter_id))
                   ? 0
                   : letter.reg_time) == 1 &&
           packet->put_short(letter.stat) == 1;
}

}  // namespace


namespace gm_native_mail {


int SubmitSealed(CUser* user,
                 const gm_reward_owner::Intent& intent,
                 const gm_reward_owner::Digest& hash,
                 uint32_t ordinal,
                 const gm_reward_owner::Identity& current_identity) {
  if (!AuthorizeProducer(user, intent, hash, ordinal, current_identity) ||
      user->GetUID() != current_identity.routing_user ||
      static_cast<uint32_t>(user->get_acc_id()) != current_identity.member_id ||
      static_cast<uint32_t>(user->getCurCharacNo()) != current_identity.character_no ||
      user->GetServerGroup() != current_identity.server_group)
    return -1;
  const gm_reward_owner::MailIntent& mail = intent.mails[ordinal];
  if (mail.request.size() != sizeof(SIG_MAILBOX_SEND_NEW_MAIL::Request))
    return -1;
  SIG_MAILBOX_SEND_NEW_MAIL_TRACKED tracked;
  std::memset(&tracked, 0, sizeof(tracked));
  std::memcpy(&tracked.mail.request, &mail.request[0], mail.request.size());
  gm_reward_owner::Digest request_hash;
  if (!gm_reward_owner::Hash(mail.request, request_hash) || request_hash != mail.payload_hash)
    return -1;
  tracked.context.magic = MAILBOX_PERSISTENCE_CONTEXT_MAGIC;
  tracked.context.version = MAILBOX_PERSISTENCE_CONTEXT_VERSION;
  tracked.context.consumer = MAILBOX_PERSISTENCE_CONSUMER_GM_REWARD;
  std::memcpy(tracked.context.delivery_token, mail.delivery_token, sizeof(mail.delivery_token));
  tracked.context.receiver_charac_no = intent.accepted_identity.character_no;
  tracked.context.reward_item_id = tracked.mail.request.item_id;
  tracked.context.server_group = intent.accepted_identity.server_group;
  if (!Context(tracked.context, tracked.mail.request))
    return -1;
  if (tracked.mail.request.item_id) {
    CItem* prototype =
        G_CDataManager() ? G_CDataManager()->find_item(tracked.mail.request.item_id) : 0;
    if (!prototype ||
        static_cast<uint32_t>(prototype->get_index()) != tracked.mail.request.item_id ||
        !prototype->vtable_ || !prototype->vtable_->is_avatar_item ||
        !prototype->vtable_->is_creature_item || prototype->vtable_->is_avatar_item(prototype) ||
        prototype->vtable_->is_creature_item(prototype))
      return -1;
    if (prototype->is_stackable()) {
      const int maximum = static_cast<const CStackableItem*>(prototype)->getStackableLimit();
      if (maximum <= 0 || tracked.mail.request.add_info == 0u ||
          tracked.mail.request.add_info > static_cast<uint32_t>(maximum))
        return -1;
    } else if (!prototype->vtable_->get_item_type ||
               prototype->vtable_->get_item_type(prototype) != 22) {
      return -1; // Avatar/creature/package owners use another native protocol.
    }
  }
  StreamPool* pool = GlobalData::stream_pool();
  MsgQueueMgr* queues = GlobalData::msgq_mgr();
  if (!pool || !queues)
    return -1;
  Stream* stream = pool->Acquire(__FILE__, __LINE__);
  if (!stream)
    return -1;
  CStreamGuard guard(stream, true);
  guard << 128;
  guard << -1;
  void* target = guard.GetInBufferUntyped(sizeof(tracked));
  if (!target)
    return -1;
  std::memcpy(target, &tracked, sizeof(tracked));
  return queues->put(MsgQueueMgr::DB_Q, guard) == 1 ? 0 : -1;
}


}  // namespace gm_native_mail

namespace WongWork {

// IDA_EA: 0x8554E90
// IDA_NAME: _ZN8WongWork14CMailBoxHelper16CheckMailTimeoutEP5CUserP11PacketGuard
// DEMANGLED: WongWork::CMailBoxHelper::CheckMailTimeout(CUser *,PacketGuard *)
int CMailBoxHelper::CheckMailTimeout(CUser* user, PacketGuard* packet) {
    if (!user || !packet) {
        return -1;
    }
    CMailBox* mailbox = user->GetMailBox();
    if (!mailbox) {
        return 0;
    }

    // The old stack buffer is exactly one count plus the twenty entries
    // permitted by the typed inner StaticPool<CMail,20>.
    unsigned int postal_ids[21] = {};
    const long current_sec = GlobalData::s_systemTime_.getCurSec();
    const int mail_ids_start_index = packet->get_index();
    if (mail_ids_start_index < static_cast<int>(sizeof(int32_t))) {
        return -1;
    }

    // Phase 1: collect and serialize the complete bounded NOTI98 body without
    // changing the live mailbox.  A failed write or DB_Q submission therefore
    // cannot leave a removed mail with a truncated/missing notification.
    for (std::map<unsigned int, CMailBox::CMail*>::const_iterator it =
             mailbox->mails.begin();
         it != mailbox->mails.end(); ++it) {
        const CMailBox::CMail* const mail = it->second;
        if (!mail->isUnlimit() && mail->IsTimeOver(current_sec)) {
            if (postal_ids[0] >= 20u) {
                return -1;
            }
            postal_ids[++postal_ids[0]] = it->first;
        }
    }

    if (postal_ids[0] == 0u) {
        return 0;
    }
    for (unsigned int index = 1; index <= postal_ids[0]; ++index) {
        if (packet->put_int(static_cast<int>(postal_ids[index])) != 1) {
            return -1;
        }
    }
    int count_index =
        mail_ids_start_index - static_cast<int>(sizeof(int32_t));
    if (packet->put_int(count_index,
                        static_cast<int>(postal_ids[0])) != 1 ||
        packet->finalize(true) == 0 || !packet->is_finallized()) {
        return -1;
    }
    if (ReqDBRemoveMailChecked(user, postal_ids, true) != 1) {
        return -1;
    }

    // Phase 2: the complete notification is prepared and the DB request is
    // accepted; now apply the local mailbox mutation.
    for (unsigned int index = 1; index <= postal_ids[0]; ++index) {
        std::map<unsigned int, CMailBox::CMail*>::iterator found =
            mailbox->mails.find(postal_ids[index]);
        if (found == mailbox->mails.end()) {
            continue;
        }
        CMailBox::CMail* const mail = found->second;
        mailbox->mails.erase(found);
        if (mail->GetLetterId()) {
            bool same_letter_exists = false;
            for (std::map<unsigned int, CMailBox::CMail*>::const_iterator check =
                     mailbox->mails.begin();
                 check != mailbox->mails.end(); ++check) {
                if (check->second->GetLetterId() == mail->GetLetterId()) {
                    same_letter_exists = true;
                    break;
                }
            }
            if (!same_letter_exists) {
                ++mailbox->loaded_letter_count;
            }
        }
        mail->ResetPackage();
        mailbox->mail_pool.Free(mail);
    }
    return static_cast<int>(postal_ids[0]);
}

// IDA_EA: 0x85552AC
// IDA_NAME: _ZN8WongWork14CMailBoxHelper13ReqDBLoadMailEP5CUserj
// DEMANGLED: WongWork::CMailBoxHelper::ReqDBLoadMail(CUser *,unsigned int)
void CMailBoxHelper::ReqDBLoadMail(CUser* user, unsigned int charac_no) {
    (void)ReqDBLoadMailChecked(user, charac_no);
}

int CMailBoxHelper::ReqDBLoadMailChecked(CUser* user,
                                         unsigned int charac_no) {
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    CMailBox* const mailbox = user ? user->GetMailBox() : 0;
    if (!user || !mailbox || !pool || !queues || charac_no == 0u) {
        return 0;
    }

    const int remain_size = mailbox->GetRemainSize();
    const int loaded_letter_count = mailbox->GetLoadedLetterCount();
    if (remain_size < 0 || remain_size > 20 ||
        loaded_letter_count < 0 || loaded_letter_count > 20 ||
        loaded_letter_count > remain_size) {
        return 0;
    }

    Stream* stream = pool->Acquire("MailBox.cpp", 1248);
    if (!stream) {
        return 0;
    }
    CStreamGuard guard(stream, true);
    guard << 127;
    guard << user->GetUID();

    // Three-byte private routing prefix already recognized by the restored
    // signal-127 owner.  The official SIG_MAILBOX_LIST ABI that follows is
    // unchanged and the prefix is never included in the response.
    guard << static_cast<uint16_t>(0x8247u);
    guard << static_cast<uint8_t>(user->GetServerGroup());

    SIG_MAILBOX_LIST* const payload =
        guard.GetInBuffer<SIG_MAILBOX_LIST>();
    if (!payload) {
        return 0;
    }
    std::memset(payload, 0, sizeof(*payload));
    payload->request.charac_no = static_cast<int32_t>(charac_no);
    payload->request.last_postal_id = mailbox->GetLastLoadIdx();
    payload->request.remain_count =
        remain_size - loaded_letter_count;
    payload->request.last_letter_id =
        mailbox->GetLastLoadLetterIdx();
    payload->request.mail_load_count = mailbox->getMailLoadCount();
    (void)mailbox->GetPackageLoadLack(
        payload->request.package_load_lack, 0x14u);

    return queues->put(MsgQueueMgr::DB_Q, guard) == 1 ? 1 : 0;
}

// IDA_EA: 0x8555464
// IDA_NAME: _ZN8WongWork14CMailBoxHelper18ReqDBCheckReceiverEP5CUserPKcP23MSG_CHECK_MAIL_RECEIVER
// DEMANGLED: WongWork::CMailBoxHelper::ReqDBCheckReceiver(CUser *,char const*,MSG_CHECK_MAIL_RECEIVER *)
int CMailBoxHelper::ReqDBCheckReceiver(
    CUser* user,
    const char* receiver,
    MSG_CHECK_MAIL_RECEIVER* message) {
    return ReqDBCheckReceiver_forchina(user, receiver, message);
}

// IDA_EA: 0x8555486
// IDA_NAME: _ZN8WongWork14CMailBoxHelper27ReqDBCheckReceiver_forchinaEP5CUserPKcP23MSG_CHECK_MAIL_RECEIVER
// DEMANGLED: WongWork::CMailBoxHelper::ReqDBCheckReceiver_forchina(CUser *,char const*,MSG_CHECK_MAIL_RECEIVER *)
int CMailBoxHelper::ReqDBCheckReceiver_forchina(
    CUser* user,
    const char* receiver,
    MSG_CHECK_MAIL_RECEIVER* message) {
    BigStreamPool* const pool = GlobalData::big_stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!user || !receiver || !message || !pool || !queues ||
        message->check_type > MSG_CHECK_MAIL_RECEIVER::kMultiMailboxSend ||
        BoundedStringLength(receiver,
                            sizeof(SIG_MAILBOX_CHECK_RECEIVER::receiver_name)) >=
            sizeof(SIG_MAILBOX_CHECK_RECEIVER::receiver_name)) {
        return 1;
    }
    const char* charac_name = user->getCurCharacName();
    if (!charac_name) {
        return 1;
    }
    if (std::strcmp(charac_name, receiver) == 0) {
        return 7;
    }

    Stream* stream = pool->Acquire("MailBox.cpp", 1326);
    if (!stream) {
        return 1;
    }
    CStreamGuard guard(stream, true);
    guard << 126;
    // IDA 0x8555486 writes the full int UID.  This must match both
    // DBTask::DBProcess and DB_MailBox_Req_CheckReceiver's return frame.
    guard << user->GetUID();

    SIG_MAILBOX_CHECK_RECEIVER* const payload =
        guard.GetInBuffer<SIG_MAILBOX_CHECK_RECEIVER>();
    if (!payload) {
        return 1;
    }
    std::memset(payload, 0, sizeof(*payload));
    std::strncpy(payload->receiver_name,
                  receiver,
                  sizeof(payload->receiver_name) - 1u);
    // MSG_CHECK_MAIL_RECEIVER's discriminated union is much larger than
    // CMD94.  Its legacy constructor intentionally leaves the inactive tail
    // uninitialized, so copying the whole union would disclose stack bytes to
    // the DB worker.  Copy only the validated active request into the already
    // zero-filled destination.
    payload->message.check_type = message->check_type;
    switch (message->check_type) {
        case MSG_CHECK_MAIL_RECEIVER::kMailboxSend:
            std::memcpy(&payload->message.payload.mailbox_send,
                        &message->payload.mailbox_send,
                        sizeof(message->payload.mailbox_send));
            break;
        case MSG_CHECK_MAIL_RECEIVER::kBuyCeraShopItem:
            std::memcpy(&payload->message.payload.buy_cera_shop_item,
                        &message->payload.buy_cera_shop_item,
                        sizeof(message->payload.buy_cera_shop_item));
            break;
        case MSG_CHECK_MAIL_RECEIVER::kMultiMailboxSend:
            std::memcpy(&payload->message.payload.multi_mailbox_send,
                        &message->payload.multi_mailbox_send,
                        sizeof(message->payload.multi_mailbox_send));
            break;
        default:
            return 1;
    }
    payload->sender_charac_no = user->get_charac_no(-1);

    return queues->put(MsgQueueMgr::DB_Q, guard) == 1 ? 0 : 1;
}

// IDA_EA: 0x85555E8
// IDA_NAME: _ZN8WongWork14CMailBoxHelper22ReqDBSendNewSystemMailEPKcRK10Inven_ItemjjS2_ij17ENUM_SERVER_GROUPbb
// DEMANGLED: WongWork::CMailBoxHelper::ReqDBSendNewSystemMail(char const*,Inven_Item const&,unsigned int,unsigned int,char const*,int,unsigned int,ENUM_SERVER_GROUP,bool,bool)
int CMailBoxHelper::ReqDBSendNewSystemMail(
    const char* title,
    const Inven_Item& item,
    unsigned int money,
    unsigned int charac_no,
    const char* text,
    int text_len,
    unsigned int occ_time,
    ENUM_SERVER_GROUP server_group,
    bool unlimit,
    bool db_work) {
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) {
        return -1;
    }

    Stream* stream = pool->Acquire("MailBox.cpp", 1359);
    if (!stream) {
        return -1;
    }
    CStreamGuard guard(stream, true);
    guard << 128;
    guard << -1;

    SIG_MAILBOX_SEND_NEW_MAIL* const payload =
        guard.GetInBuffer<SIG_MAILBOX_SEND_NEW_MAIL>();
    std::memset(payload, 0, sizeof(*payload));
    _makeSendMailData(payload,
                      title,
                      0,
                      item,
                      money,
                      charac_no,
                      text,
                      text_len,
                      occ_time,
                      0);
    payload->request.server_group = server_group;
    payload->request.unlimit_flag = unlimit ? 1 : 0;
    payload->request.db_work = db_work ? 1 : 0;

    // IDA_EVIDENCE: the legacy helper ignores DB_Q::put and always returns
    // zero.  Keep that ABI for its many existing callers; only the additive
    // tracked helper below exposes submission failure to its explicit 0828
    // persistence consumers (CMD723, CMD725 and decide-level signal 844).
    (void)queues->put(MsgQueueMgr::DB_Q, guard);
    return 0;
}

int CMailBoxHelper::ReqDBSendNewSystemMailTracked(
    const char* title,
    const Inven_Item& item,
    unsigned int money,
    unsigned int charac_no,
    const char* text,
    int text_len,
    unsigned int occ_time,
    ENUM_SERVER_GROUP server_group,
    bool unlimit,
    bool db_work,
    const SIG_MAILBOX_PERSISTENCE_CONTEXT& persistence) {
    InvenItemMailRecord record;
    std::memset(&record, 0, sizeof(record));
    item.ExportMailRecord(record);
    return ReqDBSendNewSystemMailTrackedRecord(
        title, record, money, charac_no, text, text_len, occ_time,
        server_group, unlimit, db_work, persistence);
}

int CMailBoxHelper::ReqDBSendNewSystemMailTrackedRecord(
    const char* title,
    const InvenItemMailRecord& item,
    unsigned int money,
    unsigned int charac_no,
    const char* text,
    int text_len,
    unsigned int occ_time,
    ENUM_SERVER_GROUP server_group,
    bool unlimit,
    bool db_work,
    const SIG_MAILBOX_PERSISTENCE_CONTEXT& persistence) {
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    const bool known_consumer =
        persistence.consumer ==
            MAILBOX_PERSISTENCE_CONSUMER_MAGIC_LAMP ||
        persistence.consumer ==
            MAILBOX_PERSISTENCE_CONSUMER_FACEBOOK_LIKE ||
        persistence.consumer ==
            MAILBOX_PERSISTENCE_CONSUMER_DECIDE_LEVELUP ||
        persistence.consumer ==
            MAILBOX_PERSISTENCE_CONSUMER_ABYSS_LEVEL_REWARD ||
        (persistence.consumer >= 5 && persistence.consumer <= 10);
    if (!pool || !queues ||
        !MailboxPersistenceCorrelationValid(persistence) ||
        !title || text_len < 0 || (text_len != 0 && !text) ||
        charac_no == 0u || item.item_id == 0u || !known_consumer) {
        return -1;
    }

    Stream* const stream = pool->Acquire("MailBox.cpp", 1407);
    if (!stream) {
        return -1;
    }
    CStreamGuard guard(stream, true);
    guard << 128;
    guard << -1;

    SIG_MAILBOX_SEND_NEW_MAIL_TRACKED* const tracked =
        reinterpret_cast<SIG_MAILBOX_SEND_NEW_MAIL_TRACKED*>(
            guard.GetInBufferUntyped(
                static_cast<int>(sizeof(SIG_MAILBOX_SEND_NEW_MAIL_TRACKED))));
    if (!tracked) {
        return -1;
    }
    std::memset(tracked, 0, sizeof(*tracked));
    SIG_MAILBOX_SEND_NEW_MAIL::Request& request = tracked->mail.request;
    std::strncpy(request.sender_charac_name, title,
                 sizeof(request.sender_charac_name) - 1u);
    request.sender_charac_no = 0;
    request.receiver_charac_no = static_cast<int32_t>(charac_no);
    request.gold = static_cast<int32_t>(money);
    request.seal_flag = item.seal_flag;
    request.item_id = item.item_id;
    request.add_info = item.add_info;
    request.upgrade = item.item_attr;
    request.endurance = item.endurance;
    request.extend_info = item.extend_info;
    std::memcpy(request.item_guid, item.item_guid,
                sizeof(request.item_guid));
    request.amplify_option = item.amplify_option;
    request.amplify_value = item.amplify_value;
    std::memcpy(request.random_option, item.random_option,
                sizeof(request.random_option));
    request.separate_upgrade = item.separate_upgrade;
    request.avatar_flag = item.avatar_flag ? 1 : 0;
    request.creature_flag = item.creature_flag ? 1 : 0;
    request.letter_text_length = 0u;
    if (text_len != 0) {
        const size_t available = std::strlen(text);
        size_t requested = static_cast<size_t>(text_len);
        if (requested > available) requested = available;
        if (requested > 255u) requested = 255u;
        request.letter_text_length = static_cast<uint16_t>(requested);
        std::memcpy(request.letter_text, text, requested);
    }
    request.occ_time = static_cast<int32_t>(occ_time);
    request.server_group = server_group;
    request.old_letter_id = 0;
    request.db_work = db_work ? 1 : 0;
    request.unlimit_flag = unlimit ? 1 : 0;
    request.chronicle_value = item.chronicle_value;

    // Bind the acknowledgement to what was actually serialized, rather than
    // trusting duplicate identity fields supplied by the feature caller.
    tracked->context = persistence;
    tracked->context.magic = MAILBOX_PERSISTENCE_CONTEXT_MAGIC;
    tracked->context.version = MAILBOX_PERSISTENCE_CONTEXT_VERSION;
    tracked->context.receiver_charac_no = charac_no;
    tracked->context.reward_item_id =
        static_cast<uint32_t>(request.item_id);
    tracked->context.server_group = static_cast<int32_t>(server_group);

    return queues->put(MsgQueueMgr::DB_Q, guard) == 1 ? 0 : -1;
}

// IDA_EA: 0x8555916
// IDA_NAME: _ZN8WongWork14CMailBoxHelper14_DoSendNewMailEP5CUserRK10Inven_ItemjjbPKcii
// DEMANGLED: WongWork::CMailBoxHelper::_DoSendNewMail(CUser *,Inven_Item const&,unsigned int,unsigned int,bool,char const*,int,int)
int CMailBoxHelper::_DoSendNewMail(CUser* user,
                                   const Inven_Item& item,
                                   unsigned int money,
                                   unsigned int charac_no,
                                   bool send_now,
                                   const char* text,
                                   int text_len,
                                   int unknown) {
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    CMailBox* const mailbox = user ? user->GetMailBox() : 0;
    if (!user || !pool || !queues || !mailbox || charac_no == 0u ||
        text_len < 0 || text_len > 255 ||
        (text_len != 0 && !text) ||
        (text && BoundedStringLength(text, 256u) <
                     static_cast<size_t>(text_len))) {
        return 1;
    }
    Stream* stream = pool->Acquire("MailBox.cpp", 1435);
    if (!stream) {
        return 1;
    }
    CStreamGuard guard(stream, false);
    guard << 128;
    // Signal 128 is not a byte-UID exception in DBTask.
    guard << user->GetUID();

    SIG_MAILBOX_SEND_NEW_MAIL* const payload =
        guard.GetInBuffer<SIG_MAILBOX_SEND_NEW_MAIL>();
    if (!payload) {
        pool->Free(stream);
        return 1;
    }
    std::memset(payload, 0, sizeof(*payload));

    const int sender_charac_no = user->getCurCharacNo();
    const char* sender_name = user->getCurCharacName();
    _makeSendMailData(payload,
                      sender_name,
                      sender_charac_no,
                      item,
                      money,
                      charac_no,
                      text,
                      text_len,
                      0,
                      unknown);
    payload->request.server_group = user->GetServerGroup();

    if (send_now) {
        if (queues->put(MsgQueueMgr::DB_Q, guard) != 1) {
            pool->Free(stream);
            return 1;
        }
    } else {
        Stream* stored_stream = guard.Get();
        mailbox->pending_streams.push_back(stored_stream);
    }
    return 0;
}

// IDA_EA: 0x8555AC8
// IDA_NAME: _ZN8WongWork14CMailBoxHelper16ReqDBSendNewMailEP5CUserRK10Inven_ItemjjbPKci
// DEMANGLED: WongWork::CMailBoxHelper::ReqDBSendNewMail(CUser *,Inven_Item const&,unsigned int,unsigned int,bool,char const*,int)
int CMailBoxHelper::ReqDBSendNewMail(CUser* user,
                                     const Inven_Item& item,
                                     unsigned int money,
                                     unsigned int charac_no,
                                     bool send_now,
                                     const char* text,
                                     int text_len) {
    return _DoSendNewMail(user,
                          item,
                          money,
                          charac_no,
                          send_now,
                          text,
                          text_len,
                          0);
}

// IDA_EA: 0x8555B14
// IDA_NAME: _ZN8WongWork14CMailBoxHelper16ReqDBSendNewMailEP5CUserP16MSG_MAILBOX_SENDjbji
// DEMANGLED: WongWork::CMailBoxHelper::ReqDBSendNewMail(CUser *,MSG_MAILBOX_SEND *,unsigned int,bool,unsigned int,int)
int CMailBoxHelper::ReqDBSendNewMail(CUser* user,
                                     MSG_MAILBOX_SEND* message,
                                     unsigned int receiver_charac_no,
                                     bool send_now,
                                     unsigned int receiver_account_id,
                                     int multi_mail_text_length) {
    if (!user || !message || send_now) {
        return 1;
    }
    if (message->receiver_name_length >= sizeof(message->receiver_name) ||
        BoundedStringLength(message->receiver_name,
                            sizeof(message->receiver_name)) !=
            message->receiver_name_length ||
        message->contents_length >= sizeof(message->contents) ||
        BoundedStringLength(message->contents, sizeof(message->contents)) !=
            message->contents_length) {
        return 1;
    }
    if (message->item_add_info < 0) {
        return 17;
    }

    uint64_t postage = message->item_id ? 1000u : 100u;
    if (message->money) {
        postage += static_cast<uint64_t>(message->money) * 5u / 100u;
        const uint64_t postage_limit = message->item_id ? 11000u : 10100u;
        if (postage > postage_limit) {
            postage = postage_limit;
        }
    }
    const uint64_t total_cost =
        static_cast<uint64_t>(message->money) + postage;
    const int current_money = user->getCurCharacMoney();
    if (current_money < 0 ||
        total_cost >
            static_cast<uint64_t>(std::numeric_limits<int>::max()) ||
        static_cast<uint64_t>(current_money) < total_cost) {
        return 10;
    }
    const int postage_cost = static_cast<int>(postage);

    CInventory* const inventory = user->getCurCharacInvenW();
    if (!inventory) {
        return 17;
    }

    int inventory_type = 6;
    Inven_Item source_item;
    Inven_Item mail_item;
    bool trade_limit_decreased = false;
    if (message->item_id) {
        switch (message->inventory_type) {
            case 0:
                inventory_type = 1;
                break;
            case 1:
                inventory_type = 2;
                break;
            case 7:
                inventory_type = 3;
                break;
            default:
                return 23;
        }

        source_item = inventory->GetInvenSlot(inventory_type,
                                               message->inventory_slot);
        if (static_cast<uint32_t>(source_item.item_id_) != message->item_id) {
            return 17;
        }
        if (source_item.item_attr_ == 4u &&
            !monster_card_upgrade_state::IsMonsterCard(source_item.item_id_)) {
            return 23;
        }
        if (!source_item.isEquipableItemType() &&
            source_item.get_add_info() < message->item_add_info) {
            return 17;
        }

        CItem* const item = G_CDataManager()->find_item(source_item.item_id_);
        if (!item) {
            return 1;
        }
        if (!item->isPackagable()) {
            return 23;
        }

        switch (item->GetAttachType()) {
            case 1:
            case 2:
                return 23;
            case 3:
                if (source_item.seal_or_state_ != 1u) {
                    return 23;
                }
                break;
            case 7:
                if (!DecreaseTradeLimitCount(source_item)) {
                    return 23;
                }
                trade_limit_decreased = true;
                break;
            default:
                break;
        }
        if (source_item.upgrade_separate_.IsTradeRestriction()) {
            return 23;
        }

        mail_item.setCopy(source_item);
        if (!mail_item.isEquipableItemType()) {
            mail_item.set_add_info(message->item_add_info);
        }

        if (item->vtable_ && item->vtable_->is_avatar_item &&
            item->vtable_->is_avatar_item(item)) {
            const int avatar_key = source_item.get_add_info();
            if (CAvatarItemMgr::IsTempKey(avatar_key)) {
                return 17;
            }
            const CAvatarItemMgr* const avatar_manager =
                inventory->GetAvatarItemMgrR();
            if (!avatar_manager || avatar_manager->GetExpireDate(avatar_key)) {
                return 17;
            }
        }
    }

    CMailBox* const mailbox = user->GetMailBox();
    if (!mailbox) {
        return 1;
    }
    const size_t pending_stream_count = mailbox->pending_streams.size();
    const int prepare_result = _DoSendNewMail(
        user,
        mail_item,
        message->money,
        receiver_charac_no,
        false,
        message->contents,
        static_cast<int>(message->contents_length),
        multi_mail_text_length);
    if (prepare_result != 0) {
        return prepare_result;
    }

    if (inventory->use_money(postage_cost,
                             static_cast<eMoneySubReason>(16),
                             true) != 1) {
        DiscardPendingMailStreamsFrom(mailbox, pending_stream_count);
        return 10;
    }
    if (message->money) {
        Secu_GoldControl* const gold_control =
            static_cast<Secu_GoldControl*>(user->GetGoldControl());
        if (gold_control) {
            gold_control->SetMailCharName(message->receiver_name);
        }
        if (inventory->use_money(static_cast<int>(message->money),
                                 static_cast<eMoneySubReason>(17),
                                 true) != 1) {
            DiscardPendingMailStreamsFrom(mailbox, pending_stream_count);
            return 10;
        }
    }

    if (message->item_id) {
        if (source_item.item_category_ == 8u) {
            if (inventory->delete_item(static_cast<INVEN_TYPE>(2),
                                       message->inventory_slot,
                                       1,
                                       static_cast<eItemDelReason>(2),
                                       true) != 1) {
                DiscardPendingMailStreamsFrom(mailbox, pending_stream_count);
                return 17;
            }
            const int avatar_key = source_item.get_add_info();
            inventory->SendAvatarEvent(54,
                                       avatar_key,
                                       2,
                                       static_cast<int>(message->inventory_slot) +
                                           oldsrv::config::
                                               kAvatarInventorySlotBase,
                                       0);
            DB_AvatarChangeOwner::makeRequest(
                static_cast<unsigned int>(avatar_key),
                static_cast<unsigned int>(user->getCurCharacNo()),
                receiver_charac_no,
                0);
            CAvatarItemMgr* const avatar_manager =
                inventory->GetAvatarItemMgrW();
            if (avatar_manager) {
                avatar_manager->UnRegistItem(avatar_key);
            }
        } else if (inventory->delete_item(
                       static_cast<INVEN_TYPE>(inventory_type),
                       message->inventory_slot,
                       message->item_add_info,
                       static_cast<eItemDelReason>(15),
                       true) != 1) {
            DiscardPendingMailStreamsFrom(mailbox, pending_stream_count);
            return 17;
        }

        if (source_item.IsCreatureItemType()) {
            user_creature::CCreatureMgr* const creature_manager =
                inventory->GetCreatureMgrW();
            if (creature_manager) {
                creature_manager->SendMail(&source_item,
                                           message->inventory_slot,
                                           15);
            }
        }
    }

    if (trade_limit_decreased) {
        user->history_log().ChangeItemLimitCount(
            inventory_type,
            message->inventory_slot,
            source_item.item_id_,
            -1,
            3);
    }
    user->history_log().SendMail(message, receiver_account_id);
    return 0;
}

// IDA_EA: 0x8556A14
// IDA_NAME: _ZN8WongWork14CMailBoxHelper25MakeSystemMultiMailPostalERSt6vectorISt4pairIiiESaIS3_EEP10Inven_Itemj
// DEMANGLED: WongWork::CMailBoxHelper::MakeSystemMultiMailPostal(std::vector<std::pair<int,int>,std::allocator<std::pair<int,int>>> &,Inven_Item *,unsigned int)
int CMailBoxHelper::MakeSystemMultiMailPostal(
    std::vector<std::pair<int, int> >& rewards,
    Inven_Item* items,
    unsigned int max_count) {
    if (rewards.size() > 0x0au || rewards.empty()) {
        return 0;
    }

    unsigned int item_index = 0;
    for (std::vector<std::pair<int, int> >::const_iterator it =
             rewards.begin();
         it != rewards.end() && item_index < max_count;
         ++it) {
        Inven_Item item;
        item.reset();
        item.item_id_ = it->first;
        const int item_count = it->second;
        CDataManager* data_manager = G_CDataManager();
        CItemList* item_list = data_manager->item_list_;
        item_list->create_item(ENUM_ITEM_CREATE_TYPE_DEFAULT,
                               item,
                               item_count);
        items[item_index].setCopy(item);
        ++item_index;
    }

    return 1;
}

// IDA_EA: 0x85566AE
// IDA_NAME: _ZN8WongWork14CMailBoxHelper19ReqDBSendStoredMailEP5CUser
// DEMANGLED: WongWork::CMailBoxHelper::ReqDBSendStoredMail(CUser *)
int CMailBoxHelper::ReqDBSendStoredMail(CUser* user) {
    CMailBox* mailbox = user->GetMailBox();
    if (!mailbox) {
        return 0;
    }

    if (mailbox->pending_streams.empty()) {
        return 1;
    }

    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!queues) {
        return -1;
    }
    std::list<Stream*>::iterator it = mailbox->pending_streams.begin();
    while (it != mailbox->pending_streams.end()) {
        if (!*it || queues->put(MsgQueueMgr::DB_Q, *it) != 1) {
            return -1;
        }
        it = mailbox->pending_streams.erase(it);
    }
    return 0;
}

// IDA_EA: 0x8556772
// IDA_NAME: _ZN8WongWork14CMailBoxHelper15ReqDBRemoveMailEPK5CUserPjb
// DEMANGLED: WongWork::CMailBoxHelper::ReqDBRemoveMail(CUser const*,unsigned int *,bool)
void CMailBoxHelper::ReqDBRemoveMail(const CUser* user,
                                     unsigned int* postal_ids,
                                     bool permanent_delete) {
    (void)ReqDBRemoveMailChecked(user, postal_ids, permanent_delete);
}

PreparedMailboxDelete::PreparedMailboxDelete()
    : pool_(0), queues_(0), stream_(0) {}

PreparedMailboxDelete::~PreparedMailboxDelete() {
    if (stream_ && pool_) pool_->Free(stream_);
}

bool PreparedMailboxDelete::Prepare(const CUser* user, unsigned int postal_id) {
    if (stream_ || !user || !postal_id) return false;
    pool_ = GlobalData::stream_pool();
    queues_ = GlobalData::msgq_mgr();
    if (!pool_ || !queues_) return false;
    stream_ = pool_->Acquire("MailBox.cpp", 2254);
    if (!stream_) return false;
    CStreamGuard guard(stream_, false);
    guard << 129 << user->GetUID();
    SIG_MAILBOX_DEL_MAIL* const payload =
        guard.GetInBuffer<SIG_MAILBOX_DEL_MAIL>();
    if (!payload) {
        pool_->Free(stream_);
        stream_ = 0;
        return false;
    }
    std::memset(payload, 0, sizeof(*payload));
    payload->count = 1u;
    payload->postal_ids[0] = postal_id;
    payload->delete_flag = 1u;
    return true;
}

bool PreparedMailboxDelete::TryPublish() {
    if (!stream_ || !queues_ ||
        queues_->put(MsgQueueMgr::DB_Q, stream_) != 1) return false;
    stream_ = 0;  // The queue now owns the request.
    return true;
}

int CMailBoxHelper::ReqDBRemoveMailChecked(
    const CUser* user,
    const unsigned int* postal_ids,
    bool permanent_delete) {
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!user || !postal_ids || postal_ids[0] == 0u ||
        postal_ids[0] > 20u || !pool || !queues) {
        return 0;
    }
    Stream* const stream = pool->Acquire("MailBox.cpp", 2254);
    if (!stream) {
        return 0;
    }
    CStreamGuard guard(stream, false);
    guard << 129;
    guard << user->GetUID();

    SIG_MAILBOX_DEL_MAIL* const payload =
        guard.GetInBuffer<SIG_MAILBOX_DEL_MAIL>();
    if (!payload) {
        pool->Free(stream);
        return 0;
    }
    std::memset(payload, 0, sizeof(*payload));
    payload->count = postal_ids[0];
    for (unsigned int index = 0; index < payload->count; ++index) {
        payload->postal_ids[index] = postal_ids[index + 1u];
    }
    payload->delete_flag = permanent_delete ? 2u : 1u;

    if (queues->put(MsgQueueMgr::DB_Q, guard) == 1) {
        return 1;
    }

    // Preserve an already prepared deletion stream for the same update-data
    // retry path used by staged outgoing mail.  Queue pressure must not force
    // callers to choose between a lost delete and an unsafe local mutation.
    CMailBox* const mailbox = const_cast<CUser*>(user)->GetMailBox();
    if (!mailbox) {
        pool->Free(stream);
        return 0;
    }
    mailbox->pending_streams.push_back(stream);
    return 1;
}

// IDA_EA: 0x85568A6
// IDA_NAME: _ZN8WongWork14CMailBoxHelper19ReqChangeLetterStatEP5CUserii
// DEMANGLED: WongWork::CMailBoxHelper::ReqChangeLetterStat(CUser *,int,int)
int CMailBoxHelper::ReqChangeLetterStat(CUser* user,
                                        int letter_id,
                                        int stat) {
    switch (stat) {
        case 2:
        case 0:
            break;
        case 3: {
            CMailBox* mailbox = user->GetMailBox();
            if (!mailbox) {
                return 21;
            }
            if (mailbox->GetLetterKeepCount() + 1 > 10) {
                return 22;
            }
            break;
        }
        default:
            return 19;
    }

    Stream* stream = GlobalData::stream_pool()->Acquire("MailBox.cpp", 2288);
    CStreamGuard guard(stream, true);
    guard << 194;
    guard << user->GetUID();

    SIG_LETTER_STAT* const payload =
        guard.GetInBuffer<SIG_LETTER_STAT>();
    payload->charac_no = user->getCurCharacNo();
    payload->letter_id = letter_id;
    payload->letter_stat = static_cast<int16_t>(stat);
    payload->reserved_0a[0] = 0;
    payload->reserved_0a[1] = 0;

    GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q, guard);
    return 0;
}

// IDA_EA: 0x8556D5C
// IDA_NAME: _ZN8WongWork14CMailBoxHelper24ReqDBSendNewMailCashShopEP5CUserRK10Inven_ItemjjbPKci
// DEMANGLED: WongWork::CMailBoxHelper::ReqDBSendNewMailCashShop(CUser *,Inven_Item const&,unsigned int,unsigned int,bool,char const*,int)
int CMailBoxHelper::ReqDBSendNewMailCashShop(CUser* user,
                                             const Inven_Item& item,
                                             unsigned int money,
                                             unsigned int charac_no,
                                             bool send_now,
                                             const char* text,
                                             int text_len) {
    if (G_GameWorld()->GetChannelType() == 7) {
        return 0;
    }

    CStreamGuard guard(
        GlobalData::stream_pool()->Acquire("MailBox.cpp", 2397), true);
    guard << 128;
    // Signal 128 is not a byte-UID exception in DBTask.
    guard << user->GetUID();

    SIG_MAILBOX_SEND_NEW_MAIL* const payload =
        guard.GetInBuffer<SIG_MAILBOX_SEND_NEW_MAIL>();
    _makeSendMailData(payload,
                      user->getCurCharacName(),
                      user->getCurCharacNo(),
                      item,
                      money,
                      charac_no,
                      text,
                      text_len,
                      0,
                      0);
    payload->request.server_group = 0;
    payload->request.unlimit_flag = 1;

    if (send_now) {
        GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q, guard);
    } else {
        Stream* const stream = guard.Get();
        user->GetMailBox()->pending_streams.push_back(stream);
    }
    return 0;
}

// IDA_EA: 0x85523E2
// IDA_NAME: _ZN8WongWork14CMailBoxHelper19SetPeriodCheckTimerEP5CUser
// DEMANGLED: WongWork::CMailBoxHelper::SetPeriodCheckTimer(CUser *)
int CMailBoxHelper::SetPeriodCheckTimer(CUser* user) {
    CMailBox* const mailbox = user->GetMailBox();
    if (!mailbox) {
        return 0;
    }

    const int current_sec = GlobalData::s_systemTime_.getCurSec();
    const int fallback_period = current_sec + 1382400;
    int earliest_period = fallback_period;
    for (std::map<unsigned int, CMailBox::CMail*>::const_iterator it =
             mailbox->mails.begin();
         it != mailbox->mails.end();
         ++it) {
        CMailBox::CMail* const mail = it->second;
        if (!mail->isUnlimit()) {
            earliest_period = std::min(
                earliest_period, static_cast<int>(mail->GetPeriod()));
        }
    }

    if (earliest_period != fallback_period) {
        return G_TimerQueue()->InsertTimer(
            0,
            user->GetUID(),
            8,
            user->GetLoginTick(),
            static_cast<unsigned int>(user->getCurCharacNo()),
            0);
    }
    return earliest_period;
}

// IDA_EA: 0x8555118
// IDA_NAME: _ZN8WongWork14CMailBoxHelper21MakeMailBoxListPacketEP5CUserP11PacketGuard
// DEMANGLED: WongWork::CMailBoxHelper::MakeMailBoxListPacket(CUser *,PacketGuard *)
CMailBox* CMailBoxHelper::MakeMailBoxListPacket(CUser* user,
                                                PacketGuard* packet) {
    if (!user || !packet) {
        return 0;
    }
    CMailBox* const mailbox = user->GetMailBox();
    if (!mailbox) {
        return 0;
    }
    const int receive_count = mailbox->GetRecvSize();
    const int not_loaded_count = mailbox->GetNotLoadedMailCount();
    if (receive_count < 0 || receive_count > 20 ||
        not_loaded_count < 0 || not_loaded_count > 0xffff) {
        return 0;
    }

    const int current_sec = GlobalData::s_systemTime_.getCurSec();
    if (packet->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_MAILBOX_MAIL_LIST) != 1) {
        return 0;
    }
    int mail_count_index = packet->get_index();
    int mail_count = 0;
    if (packet->put_byte(receive_count) != 1 ||
        packet->put_byte(0) != 1) {
        return 0;
    }

    for (std::map<unsigned int, CMailBox::CMail*>::const_iterator it =
             mailbox->mails.begin();
         it != mailbox->mails.end();
         ++it) {
        CMailBox::CMail* const mail = it->second;
        if (!mailbox->FindPackageLoadLack(
                static_cast<unsigned int>(mail->GetLetterId()))) {
            if (mail_count >= 20 ||
                mail->MakePacket(packet, current_sec, user) != 1) {
                return 0;
            }
            ++mail_count;
        }
    }

    if (packet->put_byte(mail_count_index, mail_count) != 1 ||
        packet->put_short(not_loaded_count) != 1) {
        return 0;
    }
    // The declared old return type is CMailBox*, but 0x8555118 returns the
    // final InterfacePacketBuf::put_short EAX value verbatim.  Its known
    // caller ignores it; preserve that ABI-visible return rather than making
    // up a convenient mailbox return value.
    return reinterpret_cast<CMailBox*>(static_cast<uintptr_t>(1u));
}

// IDA_EA: 0x85525A6
// IDA_NAME: _ZN8WongWork14CMailBoxHelper14SetMailBoxInfoEP5CUserPK16SIG_MAILBOX_LIST
// DEMANGLED: WongWork::CMailBoxHelper::SetMailBoxInfo(CUser *,SIG_MAILBOX_LIST const*)
int CMailBoxHelper::SetMailBoxInfo(CUser* user, const SIG_MAILBOX_LIST* list) {
    if (!user || !list) {
        return 0;
    }
    CMailBox* const mailbox = user->GetMailBox();
    if (!mailbox) {
        return 0;
    }

    const int mail_count = list->response.mail_count;
    const int avatar_count = list->response.avatar_count;
    const int creature_count = list->response.creature_count;
    const int letter_count = list->response.letter_count;
    const int not_loaded_count = list->response.not_loaded_mail_count;
    const int loaded_letter_adjusted =
        list->response.loaded_letter_adjusted;
    const int loaded_letter_count = mailbox->GetLoadedLetterCount();
    const int remaining_slots = mailbox->GetRemainSize();
    if (mail_count < 0 || mail_count > 20 ||
        avatar_count < 0 || avatar_count > 20 ||
        creature_count < 0 || creature_count > 20 ||
        letter_count < 0 || letter_count > 30 ||
        not_loaded_count < 0 || not_loaded_count > 0xffff ||
        loaded_letter_adjusted < 0 || loaded_letter_adjusted > 20 ||
        loaded_letter_adjusted > letter_count ||
        loaded_letter_count < 0 || loaded_letter_count > 20 ||
        remaining_slots < 0 || remaining_slots > 20 ||
        loaded_letter_count > remaining_slots ||
        loaded_letter_adjusted > remaining_slots - loaded_letter_count ||
        mail_count > remaining_slots - loaded_letter_count -
                         loaded_letter_adjusted) {
        return 0;
    }

    std::set<unsigned int> incoming_mail_ids;
    int32_t normalized_mail_money[20] = {};
    for (int index = 0; index < mail_count; ++index) {
        const SIG_MAILBOX_MAIL_ENTRY& incoming = list->response.mails[index];
        normalized_mail_money[index] = incoming.gold;
        if (auction_gold::IsServiceGold(incoming.item_id) &&
            (incoming.avatar_flag || incoming.creature_flag ||
             !auction_gold::NormalizeServiceGoldMail(
                 incoming.item_id, incoming.add_info, incoming.gold,
                 &normalized_mail_money[index]))) {
            // Validate every row before publishing any mail or mutating any
            // inventory state. Malformed/overflowed attachments stay in DB.
            LogManager::logFormat(1, "AuctionGold", __PRETTY_FUNCTION__, 0,
                "[AUCTION_GOLD][MAIL_REJECT] postal=%u item=%u count=%d money=%d",
                incoming.postal_id, incoming.item_id, incoming.add_info,
                incoming.gold);
            return 0;
        }
        const unsigned int postal_id =
            list->response.mails[index].postal_id;
        if (BoundedStringLength(
                list->response.mails[index].send_charac_name,
                sizeof(list->response.mails[index].send_charac_name)) >=
                sizeof(list->response.mails[index].send_charac_name) ||
            postal_id == 0u ||
            !incoming_mail_ids.insert(postal_id).second ||
            mailbox->mails.find(postal_id) != mailbox->mails.end()) {
            return 0;
        }
    }
    for (int index = 0; index < avatar_count; ++index) {
        if (BoundedStringLength(
                list->response.avatars[index].ipg_agency_no,
                sizeof(list->response.avatars[index].ipg_agency_no)) >=
            sizeof(list->response.avatars[index].ipg_agency_no)) {
            return 0;
        }
    }
    for (int index = 0; index < creature_count; ++index) {
        if (BoundedStringLength(
                list->response.creatures[index].ipg_agency_no,
                sizeof(list->response.creatures[index].ipg_agency_no)) >=
            sizeof(list->response.creatures[index].ipg_agency_no)) {
            return 0;
        }
    }
    for (int index = 0; index < letter_count; ++index) {
        const SIG_LETTER_INFO& letter = list->response.letters[index];
        if (BoundedStringLength(letter.send_charac_name,
                                sizeof(letter.send_charac_name)) >=
                sizeof(letter.send_charac_name) ||
            BoundedStringLength(letter.letter_text,
                                sizeof(letter.letter_text)) >=
                sizeof(letter.letter_text)) {
            return 0;
        }
    }

    CInventory* const inventory = user->getCurCharacInvenW();
    CAvatarItemMgr* const avatar_manager =
        inventory ? inventory->GetAvatarItemMgrW() : 0;
    user_creature::CCreatureMgr* const creature_manager =
        inventory ? inventory->GetCreatureMgrW() : 0;
    if ((avatar_count != 0 && !avatar_manager) ||
        (creature_count != 0 && !creature_manager)) {
        return 0;
    }

    const int was_unloaded = mailbox->IsLoaded() ^ 1;
    PacketGuard packet;
    PacketGuard response;
    const bool send_open_response = was_unloaded != 1;
    const int current_sec = GlobalData::s_systemTime_.getCurSec();

    if (send_open_response &&
        (response.put_header(ENUM_PACKETCLASS_CMDPACKET,
                             ENUM_CMDPACKET_MAILBOX_OPEN) != 1 ||
         !mailbox_wire::PutMailboxOpenResult(
             response, 0u, not_loaded_count) ||
         response.finalize(true) == 0 || !response.is_finallized())) {
        return 0;
    }

    int mail_update_count = 0;
    int mail_update_count_index = 0;
    if (was_unloaded != 1) {
        if (packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_MAILBOX_MAIL_LIST) != 1) {
            return 0;
        }
        mail_update_count_index = packet.get_index();
        if (packet.put_byte(mail_count) != 1 ||
            packet.put_byte(1) != 1) {
            return 0;
        }
    }

    mailbox->incMailLoadCount();

    std::set<unsigned int> changed_package_ids;
    (void)mailbox->SetPackageLoadLack(
        list->response.changed_package_ids,
        static_cast<int>(kMailboxPackageLackCount),
        changed_package_ids);

    if (was_unloaded != 1) {
        for (std::map<unsigned int, CMailBox::CMail*>::const_iterator it =
                 mailbox->mails.begin();
             it != mailbox->mails.end();
             ++it) {
            CMailBox::CMail* const mail = it->second;
            if (changed_package_ids.find(
                    static_cast<unsigned int>(mail->GetLetterId())) !=
                changed_package_ids.end()) {
                if (mail_update_count >= 20 ||
                    mail->MakePacket(&packet, current_sec, user) != 1) {
                    return 0;
                }
                ++mail_update_count;
            }
        }
    }

    for (int index = 0; avatar_count > index; ++index) {
        const SIG_MAILBOX_AVATAR_ENTRY& avatar =
            list->response.avatars[index];
        stAvatarEmblemInfo_t emblem;
        stAvatarExpansionInfo_t expansion;
        for (size_t socket = 0; socket != 5u; ++socket) {
            emblem.sockets[socket].socket_type =
                avatar.emblem_info.sockets[socket].socket_type;
            emblem.sockets[socket].emblem_item_index =
                avatar.emblem_info.sockets[socket].emblem_item_index;
        }
        expansion.avatar_expansion[0] = avatar.avatar_expansion[0];
        expansion.avatar_expansion[1] = avatar.avatar_expansion[1];

        avatar_manager->RegistItem(
            avatar.ui_id,
            avatar.expire_time,
            static_cast<int>(avatar.reg_time),
            avatar.ipg_agency_no,
            emblem,
            expansion,
            false);
    }

    for (int index = 0; creature_count > index; ++index) {
        const SIG_MAILBOX_CREATURE_ENTRY& creature =
            list->response.creatures[index];
        creature_manager->RegistTempPeriod(creature.ui_id,
                                           creature.expire_time);
    }

    mailbox->SetLoadState(true,
                          static_cast<int>(list->response.last_postal_id));
    for (int index = 0; mail_count > index; ++index) {
        const SIG_MAILBOX_MAIL_ENTRY& mail = list->response.mails[index];
        Inven_Item package_item;
        if (!auction_gold::IsServiceGold(mail.item_id)) {
            MakeMailboxPackageItem(user,
                                   mail,
                                   list->response.chronicle_values[index],
                                   package_item);
        }

        int package_type = 0;
        if (mail.avatar_flag) {
            package_type = 1;
        } else if (mail.creature_flag) {
            package_type = 2;
        }

        CMailBox::stAddNewMailInput input;
        input.mail_idx = mail.postal_id;
        input.sender_charac_no = mail.send_charac_no;
        // Old point-service gold IDs do not exist in the current PVF. Keep
        // their exact value as ordinary mail money, not an unresolvable item.
        // No postal data is rewritten and normal money limits/deletion apply.
        input.package_money = normalized_mail_money[index];
        input.period = static_cast<int>(mail.letter_id);
        input.letter_id = mail.type;
        input.package_type = package_type;
        input.package_period = mail.expire_time;
        input.unlimit = mail.unlimit_flag;
        input.sender_name = mail.send_charac_name;
        input.package_item = &package_item;

        CMailBox::CMail* const new_mail = mailbox->AddNewMail(input);
        if (new_mail && !mailbox->FindPackageLoadLack(
                            static_cast<unsigned int>(input.period))) {
            if (was_unloaded != 1) {
                if (mail_update_count >= 40 ||
                    new_mail->MakePacket(&packet, current_sec, user) != 1) {
                    return 0;
                }
            }
            ++mail_update_count;
        }
    }

    mailbox->SetNotLoadedMailCount(list->response.not_loaded_mail_count);
    if (was_unloaded) {
        if (!MakeMailBoxListPacket(user, &packet)) {
            return 0;
        }
        if (mail_count > 0) {
            SetPeriodCheckTimer(user);
        }
        mailbox->ClearLetterKeepCount();
        mailbox->SetLoadedLetterCount(0);
    } else {
        if (packet.put_byte(mail_update_count_index, mail_update_count) != 1 ||
            packet.put_short(mailbox->GetNotLoadedMailCount()) != 1) {
            return 0;
        }
    }

    mailbox->SetLoadedLetterCount(list->response.loaded_letter_adjusted +
                                  mailbox->GetLoadedLetterCount());

    int letter_output_count = 0;
    int letter_count_index = packet.get_index();
    if (packet.put_short(letter_count) != 1) {
        return 0;
    }

    for (std::set<unsigned int>::const_iterator changed =
             changed_package_ids.begin();
         changed != changed_package_ids.end();
         ++changed) {
        std::map<unsigned int, SIG_LETTER_INFO>::iterator found =
            mailbox->letter_infos_map.find(*changed);
        if (found != mailbox->letter_infos_map.end()) {
            if (!PutMailboxLetter(&packet, list, found->second)) {
                return 0;
            }
            ++letter_output_count;
            mailbox->letter_infos_map.erase(found);
        }
    }

    for (int index = 0; letter_count > index; ++index) {
        const SIG_LETTER_INFO& letter = list->response.letters[index];

        if (mailbox->FindPackageLoadLack(letter.letter_id)) {
            mailbox->letter_infos_map.insert(
                std::make_pair(letter.letter_id, letter));
        } else {
            if (!PutMailboxLetter(&packet, list, letter)) {
                return 0;
            }
            ++letter_output_count;
        }

        mailbox->SetLastLoadLetterIdx(std::max(
            static_cast<unsigned int>(mailbox->GetLastLoadLetterIdx()),
            letter.letter_id));
        if (letter.stat == 3) {
            mailbox->InsertLetterKeepCount(letter.letter_id);
        }
    }

    if (letter_output_count < 0 || letter_output_count > 0xffff ||
        packet.put_short(letter_count_index, letter_output_count) != 1 ||
        packet.finalize(true) == 0 || !packet.is_finallized() ||
        user->Send(packet) != 1) {
        return 0;
    }

    if (send_open_response && user->Send(response) != 1) {
        return 0;
    }
    return 1;
}

}  // namespace WongWork
