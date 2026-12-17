#include "old_game/social/guild/guild_monitor_state_dispatchers_a.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>

#include "infra/log/format/trace.h"
#include "infra/concurrent/thread/mutex.h"
#include "common/manager/user_history_log_abi.h"
#include "common/manager/global_data.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/guild/guild_server_proxy_abi.h"
#include "old_game/social/guild/guild_create_transaction.h"
#include "old_game/social/guild/guild_info_create_notification_protocol.h"
#include "old_game/social/guild/guild_authority_response_wire.h"
#include "old_game/social/guild/guild_membership_wire.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/server_dispatch_packets.h"

namespace {

// Every Inter payload starts with the ten-byte server-packet header.  This
// remaining local projection names only the fields consumed by the original
// member-naming handler; set-guild-key uses the shared typed ingress record.
#pragma pack(push, 1)
struct MonitorGuildMemberNamingReplyPayload {
    uint8_t server_packet_header[10];
    uint32_t result;            // +0x0a
    uint32_t reserved_0e;       // +0x0e
    uint32_t charac_no;         // +0x12, recv->m_uCharID
};
#pragma pack(pop)

static_assert(sizeof(MonitorGuildMemberNamingReplyPayload) == 0x16u &&
                  offsetof(MonitorGuildMemberNamingReplyPayload, result) ==
                      0x0au &&
                  offsetof(MonitorGuildMemberNamingReplyPayload, charac_no) ==
                      0x12u,
              "Inter_MonitorGuildMemberNamingReply payload offsets must retain old ABI");

bool GetBoundedStringLength(const char* value,
                            size_t capacity,
                            int& length) {
    if (!value) {
        return false;
    }
    const void* const terminator = std::memchr(value, 0, capacity);
    if (!terminator) {
        return false;
    }
    length = static_cast<int>(
        static_cast<const char*>(terminator) - value);
    return true;
}

struct GuildCreateConfirmationState {
    GuildCreateConfirmationState()
        : user_uid(-1),
          account_id(0),
          charac_no(0),
          guild_key(0),
          notification_delivered(false),
          history_delivered(false) {}

    int user_uid;
    uint32_t account_id;
    uint32_t charac_no;
    uint32_t guild_key;
    bool notification_delivered;
    bool history_delivered;
};

Mutex& GuildCreateConfirmationMutex() {
    static Mutex mutex;
    return mutex;
}

std::map<int, GuildCreateConfirmationState>&
GuildCreateConfirmations() {
    // Guild/monitor replies are consumed on DISPATCH_Q.  Keying the last
    // completed token by the routed user UID keeps this state outside the
    // original CUser ABI and bounded by live/recycled user slots.  The
    // embedded account/character identity prevents a recycled slot from
    // inheriting another session's token.
    static std::map<int, GuildCreateConfirmationState> confirmations;
    return confirmations;
}

void GetGuildCreateConfirmationEffects(CUser* user,
                                       uint32_t charac_no,
                                       uint32_t guild_key,
                                       bool& notification_delivered,
                                       bool& history_delivered) {
    notification_delivered = false;
    history_delivered = false;
    oldsrv::guild_create_transaction::GetGuildCreateConfirmationEffects(
        user,
        guild_key,
        &notification_delivered,
        &history_delivered);

    MutexGuard lock(&GuildCreateConfirmationMutex());
    const std::map<int, GuildCreateConfirmationState>& confirmations =
        GuildCreateConfirmations();
    const std::map<int, GuildCreateConfirmationState>::const_iterator found =
        confirmations.find(user->GetUID());
    if (found == confirmations.end()) {
        return;
    }
    const GuildCreateConfirmationState& state = found->second;
    if (state.user_uid == user->GetUID() &&
        state.account_id == static_cast<uint32_t>(user->get_acc_id()) &&
        state.charac_no == charac_no && state.guild_key == guild_key) {
        notification_delivered =
            notification_delivered || state.notification_delivered;
        history_delivered = history_delivered || state.history_delivered;
    }
}

void RememberGuildCreateConfirmationEffect(CUser* user,
                                           uint32_t charac_no,
                                           uint32_t guild_key,
                                           bool notification_effect) {
    MutexGuard lock(&GuildCreateConfirmationMutex());
    GuildCreateConfirmationState& state =
        GuildCreateConfirmations()[user->GetUID()];
    const bool same_identity =
        state.user_uid == user->GetUID() &&
        state.account_id == static_cast<uint32_t>(user->get_acc_id()) &&
        state.charac_no == charac_no && state.guild_key == guild_key;
    if (!same_identity) {
        state = GuildCreateConfirmationState();
    }
    state.user_uid = user->GetUID();
    state.account_id = static_cast<uint32_t>(user->get_acc_id());
    state.charac_no = charac_no;
    state.guild_key = guild_key;
    if (notification_effect) {
        state.notification_delivered = true;
    } else {
        state.history_delivered = true;
    }
}

void ForgetGuildCreateConfirmation(CUser* user) {
    MutexGuard lock(&GuildCreateConfirmationMutex());
    GuildCreateConfirmations().erase(user->GetUID());
}

bool PrepareGuildCreateProjection(PacketGuard& packet,
                                  uint32_t guild_key,
                                  const char* guild_name) {
    int guild_name_length = 0;
    if (!GetBoundedStringLength(guild_name, 23u, guild_name_length) ||
        guild_name_length == 0) {
        return false;
    }
    return guild_notification::BuildGuildCreateNotification(
        packet, guild_key, guild_name,
        static_cast<size_t>(guild_name_length));
}

void RequestCreatedGuildSnapshot(CUser* user, uint32_t guild_key) {
    if (!user || user->get_state() <= 2 || !guild_key ||
        static_cast<uint32_t>(user->get_charac_guildkey()) != guild_key ||
        !GlobalData::s_guild_proxy_mgr) {
        return;
    }
    CGuildServerProxy* const proxy = GlobalData::s_guild_proxy_mgr->GetServerProxy(
        static_cast<ENUM_SERVER_GROUP>(user->GetServerGroup()));
    if (!proxy) {
        return;
    }
    const unsigned int charac_no = user->get_charac_no(-1);
    // CN12 NOTI71 only sets the key and shows a creation message; it does
    // not populate the guild name/master/member UI or request that data.
    // Obtain the authoritative snapshots, just as the normal refresh UI
    // does, instead of inventing a local guild/master record.
    proxy->SendRefreshGuildInfo(charac_no, guild_key);
    proxy->SendPacketCallGuildMembers(charac_no, guild_key);
}

bool PrepareGuildIdentityRefresh(CUser* user, PacketGuard& packet) {
    if (packet.put_header(0, ENUM_NOTIPACKET_USERINFO) == 0 ||
        packet.put_byte(2) == 0) {
        return false;
    }
    user->make_basic_info(packet, 2);
    return oldsrv::guild_membership_wire::Finalize(packet);
}

bool PrepareGuildRemovalRefresh(CUser* user, PacketGuard& packet) {
    if (!user ||
        packet.put_header(0, ENUM_NOTIPACKET_USERINFO) == 0 ||
        packet.put_byte(1) == 0 || packet.put_short(1) == 0) {
        return false;
    }
    user->make_basic_info(packet, 1);
    return oldsrv::guild_membership_wire::Finalize(packet);
}

bool PrepareGuildSecedeProjection(PacketGuard& packet) {
    // DNF12 HandleNotiGuildSecedeToUser @0xB6A2B0 consumes two u8 values
    // before running the legacy guild/UI cleanup.  The old monitor reply has
    // no source fields for the optional BeginnerGuild break presentation, so
    // project the exact 0828-compatible path: no special notice and no
    // follow-up client action.
    return packet.put_header(0, ENUM_NOTIPACKET_GUILD_SECEDE_TO_USER) != 0 &&
           packet.put_byte(0) != 0 &&
           packet.put_byte(0) != 0 &&
           oldsrv::guild_membership_wire::Finalize(packet);
}

}  // namespace

// IDA_EA: 0x866C04E
// IDA_NAME: _ZN5CUser28set_charac_guildkey_in_loginEjj
// DEMANGLED: CUser::set_charac_guildkey_in_login(unsigned int,unsigned int)
char CUser::set_charac_guildkey_in_login(uint32_t guild_key,
                                         uint32_t charac_no) {
    // The original explicitly gates this persisted-character update on state
    // 2 and walks CUser::characters_, not the selected-character pointer.
    char result = static_cast<char>(get_state() == 2);
    if (!result) {
        return result;
    }

    for (uint32_t index = 0;
         characters_.size() > static_cast<std::size_t>(index);
         ++index) {
        _Charac_info& character = characters_[index];
        if (static_cast<uint32_t>(character.fields_.character_no_) ==
            charac_no) {
            character.fields_.guild_id_ = guild_key;
            // 0x866C0B7 returns EAX directly after vector::operator[].  The
            // legacy declaration is `char`, therefore retain the observed
            // low-byte return value even though this caller ignores it.
            return static_cast<char>(
                reinterpret_cast<uintptr_t>(&character));
        }
    }
    return 0;
}

GuildKeySync::Result GuildKeySync::SynchronizeAuthoritativeNonZero(
    CUser* user,
    uint32_t charac_no,
    uint32_t guild_key,
    GuildKeySync::Policy policy,
    const char* guild_name) {
    if (!user || guild_key == 0 || user->get_state() <= 0) {
        return kRejected;
    }

    // During character selection there is no selected-character object to
    // notify.  Project the authoritative key into the matching character-list
    // row; SELECT_CHARACTER will subsequently serialize that row to 0828.
    if (user->get_state() == 2) {
        user->set_charac_guildkey_in_login(guild_key, charac_no);
        return policy == kConfirmation ? kDeferred : kSynchronized;
    }

    if (user->get_state() <= 2 ||
        static_cast<uint32_t>(user->get_charac_no(-1)) != charac_no) {
        return kRejected;
    }

    const uint32_t cached_key =
        static_cast<uint32_t>(user->get_charac_guildkey());
    if ((policy == kSnapshotRepair || policy == kConfirmation) &&
        cached_key != 0 &&
        cached_key != guild_key) {
        // Preserve the official stale-page guard: a delayed member-list page
        // may repair key 0, but it may not roll back a newer non-zero key.
        return kConflict;
    }

    const bool notify_create = policy == kConfirmation;
    int guild_name_length = 0;
    if (notify_create &&
        (!GetBoundedStringLength(guild_name, 23u, guild_name_length) ||
         guild_name_length == 0)) {
        return kRejected;
    }
    bool notification_delivered = false;
    bool history_delivered = false;
    if (notify_create) {
        GetGuildCreateConfirmationEffects(user,
                                          charac_no,
                                          guild_key,
                                          notification_delivered,
                                          history_delivered);
    }
    const bool send_create_confirmation =
        notify_create && !notification_delivered;
    PacketGuard guild_create_packet;
    if (send_create_confirmation &&
        !PrepareGuildCreateProjection(guild_create_packet,
                                      guild_key,
                                      guild_name)) {
        return kRejected;
    }

    const bool changed = cached_key != guild_key;
    PacketGuard identity_refresh_packet;
    if (changed) {
        user->set_charac_guildkey(guild_key);
        if (!PrepareGuildIdentityRefresh(user, identity_refresh_packet)) {
            user->set_charac_guildkey(cached_key);
            return kRejected;
        }
    }

    if (changed) {
        if (user->Send(identity_refresh_packet) != 1) {
            user->set_charac_guildkey(cached_key);
            return kRejected;
        }
    }

    // NOTI71 is a create confirmation, not a generic key-repair packet.  A
    // delayed member snapshot or signal 97 therefore cannot display a false
    // "guild created" notification.  Signal 98 remains the sole confirmation
    // owner even when signal 97 won the key-transition queue race first;
    // signal 237 owns only the create command result.  Notification and
    // history are separate journal effects: a history retry must never resend
    // an already delivered NOTI71.
    if (send_create_confirmation) {
        if (user->Send(guild_create_packet) != 1) {
            return kRejected;
        }
        RememberGuildCreateConfirmationEffect(user,
                                              charac_no,
                                              guild_key,
                                              true);
        oldsrv::guild_create_transaction::
            MarkGuildCreateNotificationDelivered(user, guild_key);
        notification_delivered = true;
        RequestCreatedGuildSnapshot(user, guild_key);
    }
    if (notify_create && !history_delivered) {
        // GuildCreate returns the local history mutex-unlock result.  Zero
        // proves that the local history call completed; the legacy API has no
        // downstream provider acknowledgement, which remains a live blocker.
        if (CUser_history_log(user)->GuildCreate(
                guild_key, guild_name, charac_no) != 0) {
            return kDeferred;
        }
        RememberGuildCreateConfirmationEffect(user,
                                              charac_no,
                                              guild_key,
                                              false);
        oldsrv::guild_create_transaction::MarkGuildCreateHistoryDelivered(
            user, guild_key);
        history_delivered = true;
    }
    if (notify_create &&
        (!notification_delivered || !history_delivered)) {
        return kDeferred;
    }
    return kSynchronized;
}

// IDA_EA: 0x84CBD26
// IDA_NAME: _ZN24Inter_MonitorSetGuildKey12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorSetGuildKey::dispatch_sig(CUser *,char *,int)
int Inter_MonitorSetGuildKey::dispatch_sig(CUser* user,
                                           char* payload,
                                           int payload_size) {
    if (!user || !payload ||
        payload_size != static_cast<int>(sizeof(Packet_Monitor_Set_Guild_Key))) {
        return 0;
    }

    const Packet_Monitor_Set_Guild_Key& reply =
        *reinterpret_cast<const Packet_Monitor_Set_Guild_Key*>(payload);
    if (reply.header.type != 0x040bu ||
        reply.header.size != sizeof(reply)) {
        return 0;
    }
    oldsrv::guild_create_transaction::GuildCreatePublicationGuard
        publication;
    const oldsrv::guild_create_transaction::GuildCreateObservation observation =
        oldsrv::guild_create_transaction::ObserveServerReply(
            97, reply.target_user_uid, payload, payload_size);
    const bool tracked_create_route =
        oldsrv::guild_create_transaction::IsReplyRouteTracked(
            reply.target_user_uid);
    if (observation == oldsrv::guild_create_transaction::
                           GUILD_CREATE_OBSERVATION_STALE_ROUTE ||
        (tracked_create_route &&
         !oldsrv::guild_create_transaction::IsReplyRouteOwnedByUser(
             user, reply.target_user_uid, reply.target_charac_no))) {
        return 0;
    }
    if (reply.target_user_uid != user->GetUID()) {
        return 0;
    }

    if (user->get_state() == 2) {
        if (reply.guild_key != 0) {
            if (GuildKeySync::SynchronizeAuthoritativeNonZero(
                    user,
                    reply.target_charac_no,
                    reply.guild_key,
                    GuildKeySync::kTransition) == GuildKeySync::kSynchronized) {
                oldsrv::guild_create_transaction::MarkGuildKeySynchronized(
                    user, reply.guild_key, reply.target_charac_no);
            }
        } else {
            // Zero retains the official login-list removal semantics.
            ForgetGuildCreateConfirmation(user);
            user->set_charac_guildkey_in_login(0, reply.target_charac_no);
        }
        return 0;
    }

    if (user->get_state() <= 2) {
        return 9940;
    }

    if (static_cast<uint32_t>(user->get_charac_no(-1)) !=
        reply.target_charac_no) {
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "virtual int Inter_MonitorSetGuildKey::dispatch_sig(CUser*, char*, int)",
            0x26a7,
            "Inter_MonitorSetGuildKey::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
            user->get_charac_no(-1),
            reply.target_charac_no);
        return 0;
    }

    if (reply.guild_key != 0) {
        if (GuildKeySync::SynchronizeAuthoritativeNonZero(
                user,
                reply.target_charac_no,
                reply.guild_key,
                GuildKeySync::kTransition) == GuildKeySync::kSynchronized) {
            oldsrv::guild_create_transaction::MarkGuildKeySynchronized(
                user, reply.guild_key, reply.target_charac_no);
        }
        return 0;
    } else {
        ForgetGuildCreateConfirmation(user);
        user->resetGuildDBInfo();

        PacketGuard packet;
        if (!PrepareGuildSecedeProjection(packet) ||
            user->Send(packet) != 1) {
            return 0;
        }
        user->send_skill_info();

        packet.clear();
        if (!PrepareGuildRemovalRefresh(user, packet) ||
            user->Send(packet) != 1) {
            return 0;
        }
    }

    PacketGuard packet;
    if (!PrepareGuildIdentityRefresh(user, packet) ||
        user->Send(packet) != 1) {
        return 0;
    }
    return 0;
}

// IDA_EA: 0x84EAACA / 0x84EAAE6 / 0x84EAB16
Inter_MonitorSetGuildKey::Inter_MonitorSetGuildKey() : ISigDispatcher() {}
Inter_MonitorSetGuildKey::~Inter_MonitorSetGuildKey() {}

// IDA_EA: 0x84CBB94
// IDA_NAME: _ZN30Inter_MonitorNoticeGuildCreate12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorNoticeGuildCreate::dispatch_sig(CUser *,char *,int)
int Inter_MonitorNoticeGuildCreate::dispatch_sig(CUser* user,
                                                  char* payload,
                                                  int payload_size) {
    if (!user || !payload ||
        payload_size != static_cast<int>(
                            sizeof(Packet_Monitor_Notice_Guild_Create_ToUser))) {
        return 9852;
    }

    const Packet_Monitor_Notice_Guild_Create_ToUser& reply =
        *reinterpret_cast<
            const Packet_Monitor_Notice_Guild_Create_ToUser*>(payload);
    if (reply.header.type != 0x040Cu ||
        reply.header.size != sizeof(reply)) {
        return 0;
    }
    int guild_name_length = 0;
    if (!GetBoundedStringLength(reply.guild_name,
                                sizeof(reply.guild_name),
                                guild_name_length) ||
        guild_name_length == 0 || guild_name_length >= 23) {
        return 0;
    }

    oldsrv::guild_create_transaction::GuildCreatePublicationGuard
        publication;
    const oldsrv::guild_create_transaction::GuildCreateObservation observation =
        oldsrv::guild_create_transaction::ObserveServerReply(
            98, reply.target_user_uid, payload, payload_size);
    const bool tracked_create_route =
        oldsrv::guild_create_transaction::IsReplyRouteTracked(
            reply.target_user_uid);
    if ((tracked_create_route &&
         (observation != oldsrv::guild_create_transaction::
                             GUILD_CREATE_OBSERVATION_MATCHED ||
          !oldsrv::guild_create_transaction::IsReplyRouteOwnedByUser(
              user, reply.target_user_uid, reply.target_charac_no))) ||
        observation == oldsrv::guild_create_transaction::
                           GUILD_CREATE_OBSERVATION_STALE_ROUTE) {
        return 0;
    }
    if (!user->get_state()) {
        return 9852;
    }
    if (reply.target_user_uid != user->GetUID() ||
        static_cast<uint32_t>(user->get_charac_no(-1)) !=
        reply.target_charac_no) {
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "virtual int Inter_MonitorNoticeGuildCreate::dispatch_sig(CUser*, char*, int)",
            0x2682,
            "Packet_Monitor_Notice_Guild_Create_ToUser::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
            user->get_charac_no(-1),
            reply.target_charac_no);
        return 0;
    }

    oldsrv::guild_create_transaction::GuildCreateTransactionView active_view;
    const bool reply_owns_active_transaction =
        oldsrv::guild_create_transaction::GetTransactionView(
            user, &active_view) &&
        active_view.route_uid == reply.target_user_uid;
    if (observation == oldsrv::guild_create_transaction::
                           GUILD_CREATE_OBSERVATION_MATCHED &&
        !reply_owns_active_transaction && user->get_state() == 2) {
        // The retired effect has no proof that its old key is still current in
        // this newly loaded character list.  Observe already journaled 0x040C;
        // selection/reconcile will finish it only if the selected key matches.
        return 0;
    }
    if (observation == oldsrv::guild_create_transaction::
                           GUILD_CREATE_OBSERVATION_MATCHED &&
        !reply_owns_active_transaction && user->get_state() > 2 &&
        static_cast<uint32_t>(user->get_charac_guildkey()) !=
            reply.guild_key) {
        // A retired effect may finish only against the key that was already
        // synchronized before retirement.  Key zero/different means a later
        // guild lifecycle has won; without provider status it is unsafe to
        // resurrect the old create projection.
        oldsrv::guild_create_transaction::MarkGuildCreateProjectionConflict(
            user, reply.guild_key, reply.target_charac_no);
        return 0;
    }

    const GuildKeySync::Result synchronization =
        GuildKeySync::SynchronizeAuthoritativeNonZero(
            user,
            reply.target_charac_no,
            reply.guild_key,
            GuildKeySync::kConfirmation,
            reply.guild_name);
    if (synchronization == GuildKeySync::kConflict) {
        oldsrv::guild_create_transaction::MarkGuildCreateProjectionConflict(
            user, reply.guild_key, reply.target_charac_no);
        return 0;
    }
    if (synchronization == GuildKeySync::kSynchronized ||
        synchronization == GuildKeySync::kDeferred) {
        oldsrv::guild_create_transaction::MarkGuildKeySynchronized(
            user, reply.guild_key, reply.target_charac_no);
        if (synchronization == GuildKeySync::kSynchronized) {
            oldsrv::guild_create_transaction::
                MarkGuildCreateConfirmationDelivered(user, reply.guild_key);
        }
    }
    return 0;
}

// IDA_EA: 0x84EAB34 / 0x84EAB50 / 0x84EAB80
Inter_MonitorNoticeGuildCreate::Inter_MonitorNoticeGuildCreate()
    : ISigDispatcher() {}
Inter_MonitorNoticeGuildCreate::~Inter_MonitorNoticeGuildCreate() {}

// IDA_EA: 0x84CC23C
// IDA_NAME: _ZN35Inter_MonitorGuildMemberNamingReply12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorGuildMemberNamingReply::dispatch_sig(CUser *,char *,int)
int Inter_MonitorGuildMemberNamingReply::dispatch_sig(CUser* user,
                                                      char* payload,
                                                      int payload_size) {
    if (user && user->get_state() && payload &&
        payload_size ==
            static_cast<int>(sizeof(MonitorGuildMemberNamingReplyPayload))) {
        const MonitorGuildMemberNamingReplyPayload& reply =
            *reinterpret_cast<const MonitorGuildMemberNamingReplyPayload*>(
                payload);
        if (static_cast<uint32_t>(user->get_charac_no(-1)) ==
            reply.charac_no) {
            PacketGuard packet;
            if (!guild_authority_wire::WriteGuildMemberNamingResponse(
                    packet,
                    ENUM_CMDPACKET_GUILDMEMBER_NAMING,
                    reply.result)) {
                return 0;
            }
            user->Send(packet);
        }
    }
    return 0;
}

// IDA_EA: 0x84ED524 / 0x84FA062 / 0x84FA092
Inter_MonitorGuildMemberNamingReply::Inter_MonitorGuildMemberNamingReply()
    : ISigDispatcher() {}
Inter_MonitorGuildMemberNamingReply::~Inter_MonitorGuildMemberNamingReply() {}
