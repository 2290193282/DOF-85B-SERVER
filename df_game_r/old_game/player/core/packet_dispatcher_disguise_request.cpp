#include "old_game/player/core/packet_dispatcher_disguise_request.h"

#include <map>
#include <pthread.h>
#include <stdint.h>

#include "common/manager/global_data.h"
#include "common/manager/global_tools.h"
#include "common/manager/system_time.h"
#include "old_data/PVF/stackable/disguise_stackable_registry.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace {

const char kDispatchSignature[] =
    "virtual int Dispatcher_DisguiseRequest::dispatch_sig(CUser*, PacketBuf&)";

const int kDisguiseContinuationLifetimeSeconds = 10;

struct PendingDisguiseRequest {
    uint32_t item_id;
    int32_t expires_at;
};

typedef std::map<int, PendingDisguiseRequest> PendingDisguiseRequestMap;

PendingDisguiseRequestMap& PendingRequests() {
    static PendingDisguiseRequestMap requests;
    return requests;
}

pthread_mutex_t& PendingRequestsMutex() {
    static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    return mutex;
}

class PendingRequestsLock {
public:
    PendingRequestsLock() { pthread_mutex_lock(&PendingRequestsMutex()); }
    ~PendingRequestsLock() { pthread_mutex_unlock(&PendingRequestsMutex()); }
};

}  // namespace

namespace disguise_request_state {

bool CanArm(uint32_t item_id) {
    disguise_pvf::DisguiseStackableRule direct;
    disguise_pvf::RandomDisguiseStackableRule random;
    return disguise_pvf::FindDisguiseStackable(item_id, direct) ||
           disguise_pvf::FindRandomDisguiseStackable(item_id, random);
}

bool Arm(CUser* user, uint32_t item_id) {
    if (!user || !CanArm(item_id)) return false;
    PendingDisguiseRequest pending;
    pending.item_id = item_id;
    const int32_t now = GlobalData::s_systemTime_.getCurSec();
    pending.expires_at = now +
                         kDisguiseContinuationLifetimeSeconds;
    PendingRequestsLock lock;
    PendingDisguiseRequestMap::iterator existing =
        PendingRequests().find(user->GetUID());
    if (existing != PendingRequests().end()) {
        if (now <= existing->second.expires_at) return false;
        PendingRequests().erase(existing);
    }
    PendingRequests().insert(std::make_pair(user->GetUID(), pending));
    return true;
}

bool Consume(CUser* user, uint8_t kind, uint16_t disguise_id) {
    if (!user) return false;
    uint32_t item_id = 0u;
    {
        PendingRequestsLock lock;
        PendingDisguiseRequestMap::iterator found =
            PendingRequests().find(user->GetUID());
        if (found == PendingRequests().end()) return false;
        const int32_t now = GlobalData::s_systemTime_.getCurSec();
        item_id = found->second.item_id;
        const bool alive = now <= found->second.expires_at;
        PendingRequests().erase(found);
        if (!alive) return false;
    }
    return disguise_pvf::IsRegisteredDisguiseChoiceForItem(
        item_id, kind, disguise_id);
}

void Clear(CUser* user) {
    if (!user) return;
    PendingRequestsLock lock;
    PendingRequests().erase(user->GetUID());
}

}  // namespace disguise_request_state

Dispatcher_DisguiseRequest::Dispatcher_DisguiseRequest() {}

Dispatcher_DisguiseRequest::~Dispatcher_DisguiseRequest() {}

int Dispatcher_DisguiseRequest::dispatch_sig(CUser* user, PacketBuf& packet) {
    if (!user || user->get_state() != 3) {
        return 0;
    }
    if (private_store::GetInstancePrivateStoreMgr()->IsBusyPrivateStore(user) ||
        static_cast<unsigned char>(user->IsCurCharacGhost()) == 1u ||
        user->GetAssaultPlace() != 0) {
        return 0;
    }

    uint8_t kind = 0;
    uint16_t disguise_id = 0;
    if (packet.get_byte(kind) != 1) {
        return LineFunc(52992, kDispatchSignature, 0, 0);
    }
    if (packet.get_short(disguise_id) != 1) {
        return LineFunc(52994, kDispatchSignature, 0, 0);
    }
    if (!packet.is_business_read_complete()) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISGUISE_REQUEST, 17);
        return 0;
    }

    // Preserve the original error contract once a structurally valid request
    // reaches an already-disguised character.
    if (static_cast<unsigned char>(user->isDisguiseCharac()) == 1u) {
        disguise_request_state::Clear(user);
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISGUISE_REQUEST, 18);
        return 0;
    }

    if (!disguise_request_state::Consume(user, kind, disguise_id)) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISGUISE_REQUEST, 17);
        return 0;
    }

    user->setDisguiseCharac(true, kind, disguise_id);

    // The u32 template is deliberately absent from USERINFO: the 0828 sender
    // stores it in the current actor before sending CMD211, and the local
    // model lifecycle consumes it to add/remove PVF effects.  Remote actors
    // receive the established kind/id appearance fields only.
    PacketGuard notification;
    notification.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                            ENUM_NOTIPACKET_USERINFO);
    notification.put_byte(0);
    notification.put_short(1);
    user->make_basic_info(notification, 0);
    notification.finalize(true);
    G_GameWorld()->send_all(notification, user);
    return 0;
}

int Dispatcher_DisguiseRequest::read(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_DisguiseRequest::process(CUser* user,
                                        MSG_BASE& message,
                                        ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}
