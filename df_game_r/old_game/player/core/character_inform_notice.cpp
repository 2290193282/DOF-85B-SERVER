#include "old_game/player/core/character_inform_notice.h"
#include "old_game/player/core/inform_notice_notification_protocol.h"
#include "old_game/player/core/intro_notice_pending.h"

#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/game_manager.h"
#include "old_data/db/character/charac_inform_notice_payload.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/PacketHeader.h"
#include "infra/network/packet/stream_charac_inform_notice.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/log/format/trace.h"

#include <cstring>
#include <chrono>

typedef char CCharacInformNotice_Size_Must_Be_0x18[
    (sizeof(CCharacInformNotice) == 0x18) ? 1 : -1];

namespace {

// The 2015 CN client still contains the old Korean account-security/news
// resource at character-notice index 2, but the CN service no longer uses
// that mobile-auth prompt.  Keep the protocol/DB flag namespace intact while
// marking this retired resource acknowledged at the server boundary.
const uint32_t kRetiredCnSecurityNewsFlag = 2u;

}  // namespace


namespace intro_notice {
namespace {

PendingStore& Store() {
    static PendingStore store;
    return store;
}


uint64_t Now() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}


bool Capture(CUser* user, Identity& identity) {
    if (!user || !user->getCurCharacR() || user->getCurCharacNo() <= 0)
        return false;
    identity.routing = user->GetUID();
    identity.increment = user->GetIncreID();
    identity.unique = user->get_unique_id();
    identity.account = user->get_acc_id();
    identity.character = user->getCurCharacNo();
    identity.group = user->GetServerGroup();
    identity.login_tick = user->GetLoginTick();
    return identity.routing >= 0 && identity.increment > 0 && identity.account > 0;
}


void Trace(CUser* user, const char* phase, int queued, int bit_before, int bit_after) {
    // Diagnostic scope is the package's explicitly supplied test account.
    // No account names, raw network bytes, cookies or credentials are logged.
    if (!user || user->get_acc_id() != 1)
        return;
    static unsigned count = 0;
    if (count >= 96u)
        return;
    ++count;
    LogManager::logFormat(1, "intro_notice.cpp", "intro_notice", 0,
        "[INTRO_NOTICE] index=16 phase=%s charac=%d generation=%d increment=%d tick=%d state=%d loaded=%d queued=%d before=%d after=%d",
        phase, user->getCurCharacNo(), user->get_unique_id(), user->GetIncreID(),
        user->GetLoginTick(), user->get_state(),
        user->IsCharacInfoLoaded(static_cast<CACHE_SECTION>(11)) ? 1 : 0,
        queued, bit_before, bit_after);
}


void Flush(CUser* user, CCharacInformNotice* notice) {
    Identity current;
    if (!notice || !Capture(user, current) || user->get_state() <= 2)
        return;
    PendingStore::Entries::iterator found = Store().entries.find(current.routing);
    if (found == Store().entries.end())
        return;
    Pending& pending = found->second;
    const uint64_t now = Now();
    if (!user->IsCharacInfoLoaded(static_cast<CACHE_SECTION>(11)))
        return;  // never alter a placeholder which loadData would overwrite
    if (!Store().AdoptReady(pending, current)) {
        Trace(user, "stale_selection", -1, -1, -1);
        Store().entries.erase(found);
        return;
    }
    if (now < pending.retry_after)
        return;
    const int before = (notice->getInformNoticeFlag(2) & 1) != 0;
    const bool already_persisted = pending.awaiting_load && before && !notice->isSave();
    notice->handleInformNoticeFlag(kIntroIndex);  // native idempotent setter + dirty
    const int after = (notice->getInformNoticeFlag(2) & 1) != 0;
    pending.awaiting_load = false;
    pending.retry_after = now + 250u;
    Trace(user, "native_set", -1, before, after);
    if (already_persisted) {
        Store().entries.erase(found);  // bit was loaded from the authoritative row
        return;
    }
    // CData clears dirty after the virtual call even on queue failure. The
    // semantic sidecar survives failure and Tick re-alters only component19.
    notice->alter();
    notice->saveData(user);
}

}  // namespace


bool Accept(CUser* user, CCharacInformNotice* notice) {
    Identity identity;
    if (!notice || !Capture(user, identity) || user->get_state() <= 2 ||
        !Store().Accept(identity, Now()))
        return false;
    Trace(user, "validated_index16", -1, -1, -1);
    Flush(user, notice);
    return true;
}


void ObserveGuard(CUser* user, const char* phase) {
    Trace(user, phase, -1, -1, -1);
}


void OnNoticeLoaded(CUser* user, CCharacInformNotice* notice) {
    Identity identity;
    if (!notice || !Capture(user, identity))
        return;
    Store().ObserveNativeLoad(identity);
    Trace(user, "native_loaded", -1, -1,
          (notice->getInformNoticeFlag(2) & 1) != 0);
}


void OnCharacterReady(CUser* user) {
    if (user)
        Flush(user, static_cast<CCharacInformNotice*>(
            user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(19))));
}


void OnDisconnect(CUser* user) {
    if (!user)
        return;
    PendingStore::Entries::iterator found = Store().entries.find(user->GetUID());
    if (found != Store().entries.end())
        found->second.retry_after = 0;  // do not throttle the final flush attempt
    OnCharacterReady(user);  // final bounded queue attempt before slot19 reset
    found = Store().entries.find(user->GetUID());
    if (found != Store().entries.end()) {
        Trace(user, "detach_unqueued", 0, -1, -1);
        Store().entries.erase(found);
    }
}


void OnSaveQueued(CUser* user, CCharacInformNotice* notice, bool accepted) {
    Identity current;
    if (!notice || !Capture(user, current))
        return;
    PendingStore::Entries::iterator found = Store().entries.find(current.routing);
    if (found == Store().entries.end() || !SameIdentity(found->second.identity, current))
        return;
    Trace(user, accepted ? "dbq_accepted_not_durable" : "dbq_retry", accepted ? 1 : 0,
          -1, (notice->getInformNoticeFlag(2) & 1) != 0);
    if (accepted)
        Store().entries.erase(found);
    else
        found->second.retry_after = Now() + 250u;
}


void Tick() {
    const uint64_t now = Now();
    for (PendingStore::Entries::iterator it = Store().entries.begin();
         it != Store().entries.end();) {
        const Identity wanted = it->second.identity;
        ++it;  // Flush may erase its own entry
        CUser* user = G_CGameManager() ? G_CGameManager()->getUser(wanted.routing, 0) : 0;
        Identity current;
        PendingStore::Entries::iterator found = Store().entries.find(wanted.routing);
        if (found == Store().entries.end())
            continue;
        if (!Capture(user, current) || !SameSelection(wanted, current)) {
            Store().entries.erase(found);
            continue;
        }
        if (found->second.awaiting_load && now >= found->second.deadline) {
            Trace(user, "load_timeout_unapplied", 0, -1, -1);
            Store().entries.erase(found);
            continue;
        }
        OnCharacterReady(user);
    }
}

}  // namespace intro_notice

// IDA_EA: 0x80E4790
// IDA_NAME: _ZN19CCharacInformNoticeC2Ev
// DEMANGLED: CCharacInformNotice::CCharacInformNotice(void)
CCharacInformNotice::CCharacInformNotice() {
    _reset();
}


// IDA_EA: 0x80E47B8
// IDA_NAME: _ZN19CCharacInformNoticeD2Ev
// DEMANGLED: CCharacInformNotice::~CCharacInformNotice()
// IDA_EA: 0x80E47E8
// IDA_NAME: _ZN19CCharacInformNoticeD0Ev
// DEMANGLED: CCharacInformNotice::~CCharacInformNotice()
CCharacInformNotice::~CCharacInformNotice() {}

// IDA_EA: 0x80E4806
// IDA_NAME: _ZN19CCharacInformNotice22handleInformNoticeFlagEj
// DEMANGLED: CCharacInformNotice::handleInformNoticeFlag(unsigned int)
void CCharacInformNotice::handleInformNoticeFlag(uint32_t flag_index) {
    const uint32_t bit = flag_index & 7u;
    if (bit > 7u) {
        return;
    }
    const uint32_t byte_index = flag_index >> 3;
    if (byte_index > 0x0Fu) {
        return;
    }
    if (!checkInformNoticeFlag(bit, byte_index)) {
        return;
    }
    flags_[byte_index] = static_cast<uint8_t>(
        flags_[byte_index] + (1u << bit));
    alter();
}


// IDA_EA: 0x80E4892
// IDA_NAME: _ZN19CCharacInformNotice21checkInformNoticeFlagEjj
// DEMANGLED: CCharacInformNotice::checkInformNoticeFlag(unsigned int,unsigned int)
bool CCharacInformNotice::checkInformNoticeFlag(uint32_t bit,
                                                uint32_t byte_index) {
    if (bit > 7u) {
        return false;
    }
    if (byte_index <= 0x0Fu) {
        return (((flags_[byte_index] >> bit) & 1u) == 0);
    }
    return false;
}


// IDA_EA: 0x80E48EC
// IDA_NAME: _ZN19CCharacInformNotice19getInformNoticeFlagEi
// DEMANGLED: CCharacInformNotice::getInformNoticeFlag(int)
int CCharacInformNotice::getInformNoticeFlag(int byte_index) {
    return flags_[byte_index];
}


// IDA_EA: 0x80E48FC
// IDA_NAME: _ZN19CCharacInformNotice24getInformNoticeFlagIndexERSt6vectorIhSaIhEE
// DEMANGLED: CCharacInformNotice::getInformNoticeFlagIndex(std::vector<unsigned char,std::allocator<unsigned char>> &)
bool CCharacInformNotice::getInformNoticeFlagIndex(
    std::vector<uint8_t>& indexes) {
    indexes.clear();
    for (int byte_index = 0; byte_index <= 15; ++byte_index) {
        const uint8_t flags = static_cast<uint8_t>(
            getInformNoticeFlag(byte_index));
        for (int bit = 0; bit <= 7; ++bit) {
            if (((flags >> bit) & 1u) != 0) {
                indexes.push_back(static_cast<uint8_t>(
                    8 * byte_index + bit));
            }
        }
    }
    return false;
}


// IDA_EA: 0x80E4994
// IDA_NAME: _ZN19CCharacInformNotice20sendInformNoticeFlagEP5CUser
// DEMANGLED: CCharacInformNotice::sendInformNoticeFlag(CUser *)
void CCharacInformNotice::sendInformNoticeFlag(CUser* user) {
    std::vector<uint8_t> indexes;
    getInformNoticeFlagIndex(indexes);

    // The 2015 CN client still calls the legacy Korean security/news dialog
    // when character-notice index 2 is absent from NOTI441.  Some migrated
    // characters have no usable charac_option row, and an old provider can
    // also return a short/empty blob after loadData() has run.  Enforce the
    // retired acknowledgement at the final wire boundary so every NOTI441
    // snapshot is deterministic and the client never emits CMD504(2) or
    // dispatches the obsolete security window.  This is idempotent and does
    // not alter any active notice index.
    bool has_retired_cn_security_news = false;
    for (std::vector<uint8_t>::const_iterator it = indexes.begin();
         it != indexes.end();
         ++it) {
        if (*it == kRetiredCnSecurityNewsFlag) {
            has_retired_cn_security_news = true;
            break;
        }
    }
    if (!has_retired_cn_security_news) {
        indexes.push_back(static_cast<uint8_t>(kRetiredCnSecurityNewsFlag));
    }

    PacketGuard packet;
    const uint8_t* const data = indexes.empty() ? 0 : &indexes[0];
    if (!inform_notice_protocol::BuildCharacterInformNoticeNotification(
            packet, data, indexes.size())) {
        return;
    }
    user->Send(packet);
}


// IDA_EA: 0x80E4AB8
// IDA_NAME: _ZN19CCharacInformNotice6_resetEv
// DEMANGLED: CCharacInformNotice::_reset(void)
int CCharacInformNotice::_reset() {
    return static_cast<int>(reinterpret_cast<uintptr_t>(
        std::memset(flags_, 0, sizeof(flags_))));
}


// IDA_EA: 0x80E4ADE
// IDA_NAME: _ZN19CCharacInformNotice8loadDataEP5CUserPc
// DEMANGLED: CCharacInformNotice::loadData(CUser *,char *)
bool CCharacInformNotice::loadData(CUser* user, char* src) {
    _reset();
    if (src) {
        std::memcpy(flags_, src, sizeof(flags_));
    }
    // Do not re-open the legacy Korean security/news dialog on every world
    // entry.  This is deliberately a single retired notice bit, not a global
    // bypass of the character-notice protocol or of normal CN account login.
    const uint32_t byte_index = kRetiredCnSecurityNewsFlag >> 3;
    const uint32_t bit = kRetiredCnSecurityNewsFlag & 7u;
    flags_[byte_index] = static_cast<uint8_t>(
        flags_[byte_index] | static_cast<uint8_t>(1u << bit));
    intro_notice::OnNoticeLoaded(user, this);
    sendInformNoticeFlag(user);
    return true;
}


// IDA_EA: 0x80E4B2C
// IDA_NAME: _ZNK19CCharacInformNotice7getDataEPc
// DEMANGLED: CCharacInformNotice::getData(char *)const
void CCharacInformNotice::getData(char* dest) const {
    std::memcpy(dest, flags_, sizeof(flags_));
}


// IDA_EA: 0x80E4B52
// IDA_NAME: _ZN19CCharacInformNotice9_saveDataEP5CUser
// DEMANGLED: CCharacInformNotice::_saveData(CUser *)
int CCharacInformNotice::_saveData(CUser* user) {
    if (!user || !GlobalData::stream_pool() || !GlobalData::msgq_mgr()) {
        intro_notice::OnSaveQueued(user, this, false);
        return 0;
    }
    Stream* stream =
        GlobalData::stream_pool()->Acquire("CharacInformNotice.cpp", 119);
    if (!stream) {
        intro_notice::OnSaveQueued(user, this, false);
        return 0;
    }
    CStreamGuard guard(stream, true);
    *guard << 0x311;
    *guard << user->GetUID();

    SIG_SAVE_CHARAC_INFORM_NOTICE* payload =
        guard.GetInBuffer<SIG_SAVE_CHARAC_INFORM_NOTICE>();
    if (!payload) {
        intro_notice::OnSaveQueued(user, this, false);
        return 0;
    }

    std::memset(payload, 0, sizeof(*payload));
    payload->charac_no =
        static_cast<uint32_t>(user->get_charac_no(-1));
    std::memcpy(payload->flags, flags_, sizeof(flags_));
    const bool queued = GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q, guard) == 1;
    intro_notice::OnSaveQueued(user, this, queued);
    return queued ? 1 : 0;
}
