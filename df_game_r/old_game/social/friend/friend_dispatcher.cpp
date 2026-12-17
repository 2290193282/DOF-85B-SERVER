#include "old_game/social/friend/friend_dispatcher.h"
#include "old_game/social/friend/friend_pending_transaction.h"
#include "old_game/social/friend/friend_wire.h"

#include <algorithm>
#include <cstring>

#include "common/manager/global_data.h"
#include "common/manager/global_tools.h"
#include "common/manager/gm_accounts_abi.h"
#include "common/manager/monitor_server_proxy_abi.h"
#include "infra/log/format/trace.h"
#include "old_data/db/legacy_dispatch/db_check_add_friend.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"

// IDA_EA: 0x8230F8A
// IDA_NAME: _ZN19stRemoveFriendParamC2Ev
// DEMANGLED: stRemoveFriendParam::stRemoveFriendParam(void)
stRemoveFriendParam::stRemoveFriendParam() : ParamBase(), result(0) {}

// IDA_EA: 0x8247C1E
// IDA_NAME: _ZN19stRemoveFriendParamD2Ev
// IDA_EA: 0x8247C4E
// IDA_NAME: _ZN19stRemoveFriendParamD0Ev
// DEMANGLED: stRemoveFriendParam::~stRemoveFriendParam()
stRemoveFriendParam::~stRemoveFriendParam() {}

// IDA_EA: 0x8230F64
// IDA_NAME: _ZN16stAddFriendParamC2Ev
// DEMANGLED: stAddFriendParam::stAddFriendParam(void)
stAddFriendParam::stAddFriendParam() : ParamBase(), result(0) {}

// IDA_EA: 0x8247C6C
// IDA_NAME: _ZN16stAddFriendParamD2Ev
// IDA_EA: 0x8247C9C
// IDA_NAME: _ZN16stAddFriendParamD0Ev
// DEMANGLED: stAddFriendParam::~stAddFriendParam()
stAddFriendParam::~stAddFriendParam() {}

// IDA_EA: 0x822BCB2
// IDA_NAME: _ZN24Packet_Monitor_Del_BuddyC2Ev
// DEMANGLED: Packet_Monitor_Del_Buddy::Packet_Monitor_Del_Buddy(void)
Packet_Monitor_Del_Buddy::Packet_Monitor_Del_Buddy()
    : header(0x674u, 0x30u), character_no(0), uid(0), character_name() {}

// IDA_EA: 0x84E9360
// IDA_NAME: _ZN24Packet_Monitor_Add_BuddyC2Ev
// DEMANGLED: Packet_Monitor_Add_Buddy::Packet_Monitor_Add_Buddy(void)
Packet_Monitor_Add_Buddy::Packet_Monitor_Add_Buddy()
    : header(0x672u, 0x30u), character_no(0), uid(0), character_name() {}

// IDA_EA: 0x84E8A42
// IDA_NAME: _ZN20Inter_CheckAddFriend12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_CheckAddFriend::dispatch_sig(CUser *,char *,int)
int Inter_CheckAddFriend::dispatch_sig(CUser* user,
                                       char* payload,
                                       int payload_size) {
    if (!user) {
        cMyTrace trace(
            "virtual int Inter_CheckAddFriend::dispatch_sig(CUser*, char*, int)",
            28027, 5);
        trace("[%s] pUser or p is null.",
              "virtual int Inter_CheckAddFriend::dispatch_sig(CUser*, char*, int)");
        return 28028;
    }
    if (!payload ||
        payload_size != static_cast<int>(sizeof(SIG_CHECK_ADD_FRIEND))) {
        if (oldsrv::friend_transaction::CancelOwnedStage(
                user,
                oldsrv::friend_transaction::PENDING_ADD_DATABASE) &&
            user->get_state() > 2) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_ADD_FRIEND, 1);
        }
        return 0;
    }

    const SIG_CHECK_ADD_FRIEND& db_reply =
        *reinterpret_cast<const SIG_CHECK_ADD_FRIEND*>(payload);
    const int name_length = friend_wire::BoundedTerminatedStringLength(
        db_reply.character_name, sizeof(db_reply.character_name));
    if (!friend_wire::IsCharacterNameLengthValid(db_reply.character_name,
                                                 name_length)) {
        if (oldsrv::friend_transaction::CancelOwnedStage(
                user,
                oldsrv::friend_transaction::PENDING_ADD_DATABASE) &&
            user->get_state() > 2) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_ADD_FRIEND, 1);
        }
        return 0;
    }

    const oldsrv::friend_transaction::Resolution resolution =
        oldsrv::friend_transaction::ResolveAddDatabase(
            user,
            db_reply.character_name,
            static_cast<size_t>(name_length),
            db_reply.result == 0);
    if (resolution !=
        oldsrv::friend_transaction::RESOLUTION_MATCHED_OWNER) {
        return 0;
    }
    if (db_reply.result != 0) {
        if (user->get_state() > 2) {
            user->SendCmdErrorPacket(
                ENUM_CMDPACKET_ADD_FRIEND,
                static_cast<unsigned char>(db_reply.result));
        }
        return 0;
    }
    if (user->get_state() <= 2) {
        oldsrv::friend_transaction::Cancel(
            user,
            oldsrv::friend_transaction::PENDING_ADD_MONITOR,
            db_reply.character_name,
            static_cast<size_t>(name_length));
        return 0;
    }

    Packet_Monitor_Add_Buddy monitor_packet;
    monitor_packet.character_no = static_cast<uint32_t>(user->getCurCharacNo());
    monitor_packet.uid = static_cast<uint32_t>(user->GetUID());
    std::memcpy(monitor_packet.character_name,
                db_reply.character_name,
                static_cast<size_t>(name_length));

    CMonitorServerProxy* const proxy =
        GlobalData::s_monitor_proxy_mgr
            ? GlobalData::s_monitor_proxy_mgr->GetServerProxy(
                  static_cast<ENUM_SERVER_GROUP>(user->GetServerGroup()))
            : 0;
    if (!proxy ||
        proxy->SendPacket(reinterpret_cast<char*>(&monitor_packet),
                          monitor_packet.header.size) != 1) {
        oldsrv::friend_transaction::Cancel(
            user,
            oldsrv::friend_transaction::PENDING_ADD_MONITOR,
            db_reply.character_name,
            static_cast<size_t>(name_length));
        user->SendCmdErrorPacket(ENUM_CMDPACKET_ADD_FRIEND, 1);
    }
    return 0;
}

// IDA_EA: 0x84EEED8 / 0x84F57FA / 0x84F582A
Inter_CheckAddFriend::Inter_CheckAddFriend() : ISigDispatcher() {}
Inter_CheckAddFriend::~Inter_CheckAddFriend() {}

// IDA_EA: 0x81CB52E
// IDA_NAME: _ZN23DisPatcher_RemoveFriend4readER9PacketBufR8MSG_BASE
// DEMANGLED: DisPatcher_RemoveFriend::read(PacketBuf &,MSG_BASE &)
int DisPatcher_RemoveFriend::read(PacketBuf& packet, MSG_BASE& message) {
    MSG_REMOVE_FRIEND& request =
        reinterpret_cast<MSG_REMOVE_FRIEND&>(message);
    if (friend_wire::ReadStrictCharacterName(
            packet, request.character_name_length, request.character_name)) {
        return 0;
    }
    return LineFunc(
        9937,
        "virtual int DisPatcher_RemoveFriend::read(PacketBuf&, MSG_BASE&)",
        0,
        0);
}

// IDA_EA: 0x81CB5D8
// IDA_NAME: _ZN23DisPatcher_RemoveFriend11check_errorEP5CUserR8MSG_BASE
// DEMANGLED: DisPatcher_RemoveFriend::check_error(CUser *,MSG_BASE &)
int DisPatcher_RemoveFriend::check_error(CUser* user, MSG_BASE& message) {
    if (user->get_state() <= 2) {
        return 0x7fffffff;
    }

    // The original -O0 i386 code checks the address of the in-place name
    // storage (+0x11) rather than its contents.  Preserve that exact branch
    // contract; a non-null message reference consequently produces zero.
    MSG_REMOVE_FRIEND& request =
        reinterpret_cast<MSG_REMOVE_FRIEND&>(message);
    return request.character_name == 0 ? 1 : 0;
}

// IDA_EA: 0x81CB618
// IDA_NAME: _ZN23DisPatcher_RemoveFriend7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: DisPatcher_RemoveFriend::process(CUser *,MSG_BASE &,ParamBase &)
int DisPatcher_RemoveFriend::process(CUser* user,
                                     MSG_BASE& message,
                                     ParamBase& param) {
    stRemoveFriendParam& result =
        reinterpret_cast<stRemoveFriendParam&>(param);
    result.result = check_error(user, message);
    if (result.result > 0) {
        return 0;
    }
    if (result.result < 0) {
        return LineFunc(
            8513,
            "virtual int DisPatcher_RemoveFriend::process(CUser*, MSG_BASE&, ParamBase&)",
            result.result,
            user->get_acc_id());
    }

    const MSG_REMOVE_FRIEND& request =
        reinterpret_cast<const MSG_REMOVE_FRIEND&>(message);
    if (!oldsrv::friend_transaction::Begin(
            user,
            oldsrv::friend_transaction::PENDING_REMOVE_MONITOR,
            request.character_name,
            static_cast<size_t>(request.character_name_length))) {
        result.result = 1;
        return 0;
    }
    Packet_Monitor_Del_Buddy monitor_packet;
    monitor_packet.character_no = user->getCurCharacNo();
    monitor_packet.uid = user->GetUID();
    std::memcpy(monitor_packet.character_name,
                request.character_name,
                static_cast<size_t>(request.character_name_length));

    CMonitorServerProxy* const proxy =
        GlobalData::s_monitor_proxy_mgr
            ? GlobalData::s_monitor_proxy_mgr->GetServerProxy(
                  static_cast<ENUM_SERVER_GROUP>(user->GetServerGroup()))
            : 0;
    if (!proxy ||
        proxy->SendPacket(reinterpret_cast<char*>(&monitor_packet),
                          monitor_packet.header.size) != 1) {
        oldsrv::friend_transaction::Cancel(
            user,
            oldsrv::friend_transaction::PENDING_REMOVE_MONITOR,
            request.character_name,
            static_cast<size_t>(request.character_name_length));
        result.result = 1;
    }
    return 0;
}

// IDA_EA: 0x81CB738
// IDA_NAME: _ZN23DisPatcher_RemoveFriend4sendEP5CUserR9ParamBase
// DEMANGLED: DisPatcher_RemoveFriend::send(CUser *,ParamBase &)
void DisPatcher_RemoveFriend::send(CUser* user, ParamBase& param) {
    const stRemoveFriendParam& result =
        reinterpret_cast<const stRemoveFriendParam&>(param);
    if (result.result != 0x7fffffff && result.result != 0) {
        user->SendCmdErrorPacket(
            ENUM_CMDPACKET_REMOVE_FRIEND,
            static_cast<unsigned char>(result.result));
    }
}

// IDA_EA: 0x824621C
// IDA_NAME: _ZN23DisPatcher_RemoveFriendD2Ev
// IDA_EA: 0x824624C
// IDA_NAME: _ZN23DisPatcher_RemoveFriendD0Ev
// DEMANGLED: DisPatcher_RemoveFriend::~DisPatcher_RemoveFriend()
DisPatcher_RemoveFriend::~DisPatcher_RemoveFriend() {}

// IDA_EA: 0x8595B14
// IDA_NAME: _ZN23DisPatcher_RemoveFriendC2Ev
// DEMANGLED: DisPatcher_RemoveFriend::DisPatcher_RemoveFriend(void)
DisPatcher_RemoveFriend::DisPatcher_RemoveFriend()
    : IPacketDispatcher<MSG_REMOVE_FRIEND,
                        stRemoveFriendParam,
                        static_cast<ch_state>(3)>() {}

// IDA_EA: 0x81CB1CA
// IDA_NAME: _ZN20DisPatcher_AddFriend4readER9PacketBufR8MSG_BASE
// DEMANGLED: DisPatcher_AddFriend::read(PacketBuf &,MSG_BASE &)
int DisPatcher_AddFriend::read(PacketBuf& packet, MSG_BASE& message) {
    MSG_ADD_FRIEND& request = reinterpret_cast<MSG_ADD_FRIEND&>(message);
    if (friend_wire::ReadStrictCharacterName(
            packet, request.character_name_length, request.character_name)) {
        return 0;
    }
    return LineFunc(
        8322,
        "virtual int DisPatcher_AddFriend::read(PacketBuf&, MSG_BASE&)",
        0,
        0);
}

// IDA_EA: 0x81CB274
// IDA_NAME: _ZN20DisPatcher_AddFriend11check_errorEP5CUserR8MSG_BASE
// DEMANGLED: DisPatcher_AddFriend::check_error(CUser *,MSG_BASE &)
int DisPatcher_AddFriend::check_error(CUser* user, MSG_BASE& message) {
    if (user->get_state() <= 2) {
        return 0x7fffffff;
    }

    MSG_ADD_FRIEND& request = reinterpret_cast<MSG_ADD_FRIEND&>(message);
    // IDA 0x81CB5FA--0x81CB611 checks the address of the in-place request
    // name storage.  This is an observed ABI branch, not a validation of the
    // character string itself.
    if (request.character_name == 0) {
        return 1;
    }
    return std::strcmp(request.character_name, user->getCurCharacName()) == 0;
}

// IDA_EA: 0x81CB2E2
// IDA_NAME: _ZN20DisPatcher_AddFriend7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: DisPatcher_AddFriend::process(CUser *,MSG_BASE &,ParamBase &)
int DisPatcher_AddFriend::process(CUser* user,
                                  MSG_BASE& message,
                                  ParamBase& param) {
    return process_packet_jpn(user, message, param);
}

// IDA_EA: 0x81CB30A
// IDA_NAME: _ZN20DisPatcher_AddFriend18process_packet_jpnEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: DisPatcher_AddFriend::process_packet_jpn(CUser *,MSG_BASE &,ParamBase &)
int DisPatcher_AddFriend::process_packet_jpn(CUser* user,
                                             MSG_BASE& message,
                                             ParamBase& param) {
    stAddFriendParam& result = reinterpret_cast<stAddFriendParam&>(param);
    result.result = check_error(user, message);
    if (result.result > 0) {
        return 0;
    }
    if (result.result < 0) {
        LogManager::logFormat(
            1,
            "PacketDispatcher_Impl_1.cpp",
            "int DisPatcher_AddFriend::process_packet_jpn(CUser*, MSG_BASE&, ParamBase&)",
            8408,
            "Dispatcher_Impl Check_Error No(%d)",
            result.result);
        return 8409;
    }

    const MSG_ADD_FRIEND& request =
        reinterpret_cast<const MSG_ADD_FRIEND&>(message);
    if (!oldsrv::friend_transaction::Begin(
            user,
            oldsrv::friend_transaction::PENDING_ADD_DATABASE,
            request.character_name,
            static_cast<size_t>(request.character_name_length))) {
        result.result = 1;
        return 0;
    }
    if (!GlobalData::s_stream_pool || !GlobalData::s_msgq_mgr ||
        !GlobalData::s_pGMAccounts_) {
        oldsrv::friend_transaction::Cancel(
            user,
            oldsrv::friend_transaction::PENDING_ADD_DATABASE,
            request.character_name,
            static_cast<size_t>(request.character_name_length));
        result.result = 1;
        return 0;
    }

    Stream* const stream = GlobalData::s_stream_pool->Acquire(
        "PacketDispatcher_Impl_1.cpp", 8429);
    CStreamGuard guard(stream, true);
    if (!guard.Get()) {
        oldsrv::friend_transaction::Cancel(
            user,
            oldsrv::friend_transaction::PENDING_ADD_DATABASE,
            request.character_name,
            static_cast<size_t>(request.character_name_length));
        result.result = 1;
        return 0;
    }
    *guard << 0x33e;
    *guard << user->GetUID();
    SIG_CHECK_ADD_FRIEND* const db_request =
        guard->GetInBuffer<SIG_CHECK_ADD_FRIEND>();
    if (!db_request) {
        oldsrv::friend_transaction::Cancel(
            user,
            oldsrv::friend_transaction::PENDING_ADD_DATABASE,
            request.character_name,
            static_cast<size_t>(request.character_name_length));
        result.result = 1;
        return 0;
    }

    std::memset(db_request, 0, sizeof(*db_request));
    db_request->check_name =
        !GlobalData::s_pGMAccounts_->isGM(user->get_acc_id());
    std::memcpy(db_request->character_name,
                request.character_name,
                static_cast<size_t>(request.character_name_length));
    if (GlobalData::s_msgq_mgr->put(MsgQueueMgr::DB_Q, guard) != 1) {
        oldsrv::friend_transaction::Cancel(
            user,
            oldsrv::friend_transaction::PENDING_ADD_DATABASE,
            request.character_name,
            static_cast<size_t>(request.character_name_length));
        result.result = 1;
    }
    return 0;
}

// IDA_EA: 0x81CB4E6
// IDA_NAME: _ZN20DisPatcher_AddFriend4sendEP5CUserR9ParamBase
// DEMANGLED: DisPatcher_AddFriend::send(CUser *,ParamBase &)
void DisPatcher_AddFriend::send(CUser* user, ParamBase& param) {
    const stAddFriendParam& result =
        reinterpret_cast<const stAddFriendParam&>(param);
    if (result.result != 0x7fffffff && result.result != 0) {
        user->SendCmdErrorPacket(
            ENUM_CMDPACKET_ADD_FRIEND,
            static_cast<unsigned char>(result.result));
    }
}

// IDA_EA: 0x824626A
// IDA_NAME: _ZN20DisPatcher_AddFriendD2Ev
// IDA_EA: 0x824629A
// IDA_NAME: _ZN20DisPatcher_AddFriendD0Ev
// DEMANGLED: DisPatcher_AddFriend::~DisPatcher_AddFriend()
DisPatcher_AddFriend::~DisPatcher_AddFriend() {}

// IDA_EA: 0x8595AF8
// IDA_NAME: _ZN20DisPatcher_AddFriendC2Ev
// DEMANGLED: DisPatcher_AddFriend::DisPatcher_AddFriend(void)
DisPatcher_AddFriend::DisPatcher_AddFriend()
    : IPacketDispatcher<MSG_ADD_FRIEND,
                        stAddFriendParam,
                        static_cast<ch_state>(3)>() {}
