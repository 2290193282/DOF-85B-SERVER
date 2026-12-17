#include "old_data/Login/packet_dispatch/guild_board_dispatchers.h"

#include <cstring>
#include <limits.h>
#include <vector>

#include "common/config.h"
#include "common/manager/global_data.h"
#include "common/manager/global_tools.h"
#include "old_game/social/guild/guild_board_open_protocol.h"
#include "old_game/social/guild/guild_board_write_protocol.h"
#include "old_game/social/guild/guild_board_write_transaction.h"
#include "old_game/social/guild/guild_server_proxy_abi.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/dispatcher/packet_dispatcher_msg_template.tpp"
#include "infra/network/packet/packet_guard.h"
#include "common/manager/system_time.h"

namespace {

const char kOpenGuildBoardReadSignature[] =
    "virtual int Dispatcher_Open_Guild_Board::read(PacketBuf&, MSG_BASE&)";
const char kWriteGuildBoardReadSignature[] =
    "virtual int Dispatcher_Write_On_The_GuildBoard::read(PacketBuf&, MSG_BASE&)";
const char kDeleteGuildBoardReadSignature[] =
    "virtual int Dispatcher_Delete_GuildBoard_Text::read(PacketBuf&, MSG_BASE&)";

const uint16_t kGuildBoardWriteReplyType = 9006u;
const int kGuildBoardLocalFailure = 1;
const int kGuildBoardGatewaySendCapacity = 100000;

bool ContainsNonSpaceByte(const char* text, size_t capacity) {
    if (!text || capacity == 0u) {
        return false;
    }
    const char* const end = static_cast<const char*>(
        std::memchr(text, 0, capacity));
    if (!end) {
        return false;
    }
    for (const char* current = text; current != end; ++current) {
        if (static_cast<unsigned char>(*current) != 0x20u) {
            return true;
        }
    }
    return false;
}

bool CaptureGuildBoardWriteIdentity(
    CUser* user,
    oldsrv::guild_board_write_transaction::SessionIdentity* identity) {
    if (!user || !identity || user->get_state() < 3) {
        return false;
    }

    oldsrv::guild_board_write_transaction::SessionIdentity local;
    const int account_id = user->get_acc_id();
    const int charac_no = user->getCurCharacNo();
    const int guild_key = user->get_charac_guildkey();
    local.user_instance = reinterpret_cast<uintptr_t>(user);
    local.route_uid = user->GetUID();
    local.unique_id = user->get_unique_id();
    local.server_group = user->GetServerGroup();
    local.login_time = user->GetLoginTime();
    local.login_tick = user->GetLoginTick();
    if (local.route_uid < 0 || local.unique_id < 0 ||
        local.server_group < 0 || account_id <= 0 || charac_no <= 0 ||
        guild_key <= 0 || local.login_time <= 0 ||
        local.login_tick <= 0) {
        return false;
    }
    local.account_id = static_cast<uint32_t>(account_id);
    local.charac_no = static_cast<uint32_t>(charac_no);
    local.guild_key = static_cast<uint32_t>(guild_key);

    *identity = local;
    return true;
}

bool GetGuildBoardTime(uint32_t* now_seconds) {
    CSystemTime* const system_time = GlobalData::system_time();
    if (!now_seconds || !system_time) {
        return false;
    }
    const int current = system_time->getCurSec();
    if (current < 0) {
        return false;
    }
    *now_seconds = static_cast<uint32_t>(current);
    return true;
}

bool IsGuildBoardWriteProxyReady(CGuildServerProxy* proxy) {
    if (!proxy) {
        return false;
    }
    CNetwork100000_100000* const tcp_handler = proxy->GetTcpHandler();
    if (!tcp_handler || tcp_handler->get_socket() < 0) {
        return false;
    }
    const int queued_bytes = tcp_handler->GetRemainSendSize();
    return queued_bytes >= 0 &&
           queued_bytes <=
               kGuildBoardGatewaySendCapacity -
                   static_cast<int>(
                       sizeof(Packet_Guild_Request_Guild_Board_Write));
}

bool IsExactGuildBoardWriteServiceFrame(const GuildBoardReplyPrefix& reply,
                                        int payload_size) {
    if (payload_size < 0 || reply.request_type != kGuildBoardWriteReplyType ||
        reply.error > UCHAR_MAX) {
        return false;
    }
    const size_t entry_count = static_cast<size_t>(reply.entry_count);
    const size_t required_size = sizeof(GuildBoardReplyPrefix) +
        entry_count * sizeof(GuildBoardReplyEntry);
    return required_size == static_cast<size_t>(payload_size) &&
           required_size <= static_cast<size_t>(USHRT_MAX) &&
           reply.header.size == static_cast<uint16_t>(required_size);
}

}  // namespace

// IDA_EA: 0x822B83C
// IDA_NAME: _ZN18STGuildBoardDBInfoC2Ev
// DEMANGLED: STGuildBoardDBInfo::STGuildBoardDBInfo(void)
STGuildBoardDBInfo::STGuildBoardDBInfo()
    : author() {
    std::memset(text, 0, sizeof(text));
    created_time = 0;
    board_index = 0;
    author_charac_no = 0;
}

// This is the sole old state-3 template/vtable family for CMD340--342.
// PacketDispatcher owns the concrete formal-enum registrations.
// IDA_EA: 0x8252666
// IDA_NAME: _ZN17IPacketDispatcherI15MSG_GUILD_BOARD17stGuildBoardParamL8ch_state3EE17dispatch_templateEP5CUserR9PacketBuf
// IDA_EA: 0x82527D0
// IDA_NAME: _ZN17IPacketDispatcherI15MSG_GUILD_BOARD17stGuildBoardParamL8ch_state3EE12dispatch_sigEP5CUserR9PacketBuf
// IDA_EA: 0x82527DA
// IDA_NAME: _ZN17IPacketDispatcherI15MSG_GUILD_BOARD17stGuildBoardParamL8ch_state3EE11check_stateEP5CUserR9PacketBuf
// IDA_EA: 0x825286E
// IDA_NAME: _ZN17IPacketDispatcherI15MSG_GUILD_BOARD17stGuildBoardParamL8ch_state3EE4sendEP5CUserR9ParamBase
// IDA_EA: 0x825C77E / 0x825C7AE
// IDA_NAME: _ZN17IPacketDispatcherI15MSG_GUILD_BOARD17stGuildBoardParamL8ch_state3EED2Ev /
//           _ZN17IPacketDispatcherI15MSG_GUILD_BOARD17stGuildBoardParamL8ch_state3EED0Ev
// IDA_EA: 0x85989B2
// IDA_NAME: _ZN17IPacketDispatcherI15MSG_GUILD_BOARD17stGuildBoardParamL8ch_state3EEC2Ev
template class IPacketDispatcher<MSG_GUILD_BOARD,
                                 stGuildBoardParam,
                                 static_cast<ch_state>(3)>;

// IDA_EA: 0x85971D4
// IDA_NAME: _ZN27Dispatcher_Open_Guild_BoardC2Ev
// DEMANGLED: Dispatcher_Open_Guild_Board::Dispatcher_Open_Guild_Board(void)
Dispatcher_Open_Guild_Board::Dispatcher_Open_Guild_Board()
    : IPacketDispatcher<MSG_GUILD_BOARD,
                        stGuildBoardParam,
                        static_cast<ch_state>(3)>() {}

// IDA_EA: 0x8245502
// IDA_NAME: _ZN27Dispatcher_Open_Guild_BoardD2Ev
// DEMANGLED: Dispatcher_Open_Guild_Board::~Dispatcher_Open_Guild_Board()
// IDA_EA: 0x8245532
// IDA_NAME: _ZN27Dispatcher_Open_Guild_BoardD0Ev
// DEMANGLED: Dispatcher_Open_Guild_Board::~Dispatcher_Open_Guild_Board()
Dispatcher_Open_Guild_Board::~Dispatcher_Open_Guild_Board() {}

// IDA_EA: 0x81D307E
// IDA_NAME: _ZN27Dispatcher_Open_Guild_Board4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_Open_Guild_Board::read(PacketBuf &,MSG_BASE &)
int Dispatcher_Open_Guild_Board::read(PacketBuf& packet, MSG_BASE& message) {
    MSG_GUILD_BOARD& request = static_cast<MSG_GUILD_BOARD&>(message);
    oldsrv::guild_board::OpenRequestKind request_kind =
        oldsrv::guild_board::OPEN_REQUEST_FIRST_PAGE;
    if (oldsrv::guild_board::ReadOpenRequest(packet, &request_kind)) {
        request.request_kind = static_cast<uint8_t>(request_kind);
        return 0;
    }
    return LineFunc(12458, kOpenGuildBoardReadSignature, 0, 0);
}

// IDA_EA: 0x81D30D0
// IDA_NAME: _ZN27Dispatcher_Open_Guild_Board7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_Open_Guild_Board::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_Open_Guild_Board::process(CUser* user,
                                         MSG_BASE& message,
                                         ParamBase& param) {
    (void)param;
    const MSG_GUILD_BOARD& request = static_cast<const MSG_GUILD_BOARD&>(message);
    CGuildServerProxy* const proxy =
        GlobalData::s_guild_proxy_mgr->GetServerProxy(
            static_cast<ENUM_SERVER_GROUP>(user->GetServerGroup()));
    proxy->SendGuildBoardOpen(user->getCurCharacNo(),
                              user->get_charac_guildkey(),
                              static_cast<char>(request.request_kind));
    return 0;
}

// IDA_EA: 0x85971F0
// IDA_NAME: _ZN34Dispatcher_Write_On_The_GuildBoardC2Ev
// DEMANGLED: Dispatcher_Write_On_The_GuildBoard::Dispatcher_Write_On_The_GuildBoard(void)
Dispatcher_Write_On_The_GuildBoard::Dispatcher_Write_On_The_GuildBoard()
    : IPacketDispatcher<MSG_GUILD_BOARD,
                        stGuildBoardParam,
                        static_cast<ch_state>(3)>() {}

// IDA_EA: 0x82454B4
// IDA_NAME: _ZN34Dispatcher_Write_On_The_GuildBoardD2Ev
// DEMANGLED: Dispatcher_Write_On_The_GuildBoard::~Dispatcher_Write_On_The_GuildBoard()
// IDA_EA: 0x82454E4
// IDA_NAME: _ZN34Dispatcher_Write_On_The_GuildBoardD0Ev
// DEMANGLED: Dispatcher_Write_On_The_GuildBoard::~Dispatcher_Write_On_The_GuildBoard()
Dispatcher_Write_On_The_GuildBoard::~Dispatcher_Write_On_The_GuildBoard() {}

// IDA_EA: 0x81D314A
// IDA_NAME: _ZN34Dispatcher_Write_On_The_GuildBoard4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_Write_On_The_GuildBoard::read(PacketBuf &,MSG_BASE &)
int Dispatcher_Write_On_The_GuildBoard::read(PacketBuf& packet,
                                              MSG_BASE& message) {
    MSG_GUILD_BOARD& request = static_cast<MSG_GUILD_BOARD&>(message);
    uint32_t text_length = 0u;
    if (oldsrv::guild_board::ReadWriteRequest(
            packet,
            request.board.text,
            sizeof(request.board.text),
            &text_length)) {
        return 0;
    }
    return LineFunc(12485, kWriteGuildBoardReadSignature, 0, 0);
}

// IDA_EA: 0x81D31EE
// IDA_NAME: _ZN34Dispatcher_Write_On_The_GuildBoard7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_Write_On_The_GuildBoard::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_Write_On_The_GuildBoard::process(CUser* user,
                                                 MSG_BASE& message,
                                                 ParamBase& param) {
    MSG_GUILD_BOARD& request = static_cast<MSG_GUILD_BOARD&>(message);
    stGuildBoardParam& result = static_cast<stGuildBoardParam&>(param);
    result.result = kGuildBoardLocalFailure;

    oldsrv::guild_board_write_transaction::SessionIdentity identity;
    if (!CaptureGuildBoardWriteIdentity(user, &identity) ||
        !ContainsNonSpaceByte(request.board.text,
                              sizeof(request.board.text))) {
        return 0;
    }

    CDataManager* const data_manager = G_CDataManager();
    if (!data_manager || data_manager->hasPreventString(request.board.text) ||
        data_manager->hasSpecialCharacterExceptSpace(request.board.text)) {
        return 0;
    }

    if (!GlobalData::s_guild_proxy_mgr) {
        return 0;
    }
    CGuildServerProxy* const proxy =
        GlobalData::s_guild_proxy_mgr->GetServerProxy(
            static_cast<ENUM_SERVER_GROUP>(user->GetServerGroup()));
    const int character_job = static_cast<int>(user->get_charac_job());
    const int grow_type = static_cast<int>(user->getCurCharacGrowType());
    uint32_t now_seconds = 0u;
    if (!IsGuildBoardWriteProxyReady(proxy) ||
        character_job < 0 ||
        character_job >= oldsrv::config::kCharacterJobCount ||
        grow_type < 0 || grow_type > SCHAR_MAX ||
        !GetGuildBoardTime(&now_seconds) ||
        oldsrv::guild_board_write_transaction::Begin(identity, now_seconds) !=
            oldsrv::guild_board_write_transaction::BEGIN_ACCEPTED) {
        return 0;
    }

    // SendGuildBoardWrite's legacy char is not an acknowledgement: zero may
    // mean the complete 0x90 frame is queued behind EAGAIN, while -1 may be
    // returned after append when the immediate flush fails.  The value is
    // still checked and journaled; only the authoritative 9006 service frame
    // may publish the terminal client result.
    const int send_result = static_cast<int>(proxy->SendGuildBoardWrite(
        request.board.text,
        static_cast<unsigned int>(identity.account_id),
        static_cast<unsigned int>(identity.charac_no),
        character_job,
        static_cast<char>(grow_type),
        static_cast<unsigned int>(identity.guild_key)));
    const bool send_result_recorded =
        oldsrv::guild_board_write_transaction::RecordSendResult(identity,
                                                                 send_result);
    cMyTrace trace(
        "virtual int Dispatcher_Write_On_The_GuildBoard::process(CUser*, MSG_BASE&, ParamBase&)",
        12499,
        0);
    trace("GUILD_BOARD_WRITE : UID(%d) CHARAC(%u) GUILD(%u) SEND_RESULT(%d) TRACKED(%d)",
          identity.route_uid,
          identity.charac_no,
          identity.guild_key,
          send_result,
          send_result_recorded ? 1 : 0);

    // The state-3 template interprets a negative result as "asynchronous
    // terminal pending" and therefore does not call send() here.
    return -1;
}

// IDA_EA: 0x81D3320
// IDA_NAME: _ZN34Dispatcher_Write_On_The_GuildBoard4sendEP5CUserR9ParamBase
// DEMANGLED: Dispatcher_Write_On_The_GuildBoard::send(CUser *,ParamBase &)
void Dispatcher_Write_On_The_GuildBoard::send(CUser* user, ParamBase& param) {
    const stGuildBoardParam& result = static_cast<const stGuildBoardParam&>(param);
    if (!user || result.result <= 0 || result.result > UCHAR_MAX) {
        return;
    }
    PacketGuard packet;
    if (oldsrv::guild_board::BuildWriteFailureResponse(
            packet, static_cast<uint16_t>(result.result))) {
        user->Send(packet);
    }
}

// IDA_EA: 0x859720C
// IDA_NAME: _ZN33Dispatcher_Delete_GuildBoard_TextC2Ev
// DEMANGLED: Dispatcher_Delete_GuildBoard_Text::Dispatcher_Delete_GuildBoard_Text(void)
Dispatcher_Delete_GuildBoard_Text::Dispatcher_Delete_GuildBoard_Text()
    : IPacketDispatcher<MSG_GUILD_BOARD,
                        stGuildBoardParam,
                        static_cast<ch_state>(3)>() {}

// IDA_EA: 0x8245466
// IDA_NAME: _ZN33Dispatcher_Delete_GuildBoard_TextD2Ev
// DEMANGLED: Dispatcher_Delete_GuildBoard_Text::~Dispatcher_Delete_GuildBoard_Text()
// IDA_EA: 0x8245496
// IDA_NAME: _ZN33Dispatcher_Delete_GuildBoard_TextD0Ev
// DEMANGLED: Dispatcher_Delete_GuildBoard_Text::~Dispatcher_Delete_GuildBoard_Text()
Dispatcher_Delete_GuildBoard_Text::~Dispatcher_Delete_GuildBoard_Text() {}

// IDA_EA: 0x81D334E
// IDA_NAME: _ZN33Dispatcher_Delete_GuildBoard_Text4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_Delete_GuildBoard_Text::read(PacketBuf &,MSG_BASE &)
int Dispatcher_Delete_GuildBoard_Text::read(PacketBuf& packet,
                                             MSG_BASE& message) {
    MSG_GUILD_BOARD& request = static_cast<MSG_GUILD_BOARD&>(message);
    if (packet.get_int(request.board.board_index) == 1) {
        return 0;
    }
    return LineFunc(12545, kDeleteGuildBoardReadSignature, 0, 0);
}

// IDA_EA: 0x81D33A0
// IDA_NAME: _ZN33Dispatcher_Delete_GuildBoard_Text7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_Delete_GuildBoard_Text::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_Delete_GuildBoard_Text::process(CUser* user,
                                                MSG_BASE& message,
                                                ParamBase& param) {
    (void)param;
    const MSG_GUILD_BOARD& request = static_cast<const MSG_GUILD_BOARD&>(message);
    CGuildServerProxy* const proxy =
        GlobalData::s_guild_proxy_mgr->GetServerProxy(
            static_cast<ENUM_SERVER_GROUP>(user->GetServerGroup()));
    proxy->SendGuildBoardDelete(request.board.board_index,
                                user->getCurCharacNo(),
                                user->get_charac_guildkey());
    return 0;
}

// IDA_EA: 0x84DEE6A
// IDA_NAME: _ZN20Inter_GuildBoardData12dispatch_sigEP5CUserPci
int Inter_GuildBoardData::dispatch_sig(CUser* user,
                                       char* payload,
                                       int payload_size) {
    if (!user || !payload ||
        payload_size < static_cast<int>(sizeof(GuildBoardReplyPrefix))) {
        return 0;
    }
    const GuildBoardReplyPrefix& reply =
        *reinterpret_cast<const GuildBoardReplyPrefix*>(payload);
    if (user->get_state() <= 2 ||
        user->get_charac_no(-1) != static_cast<int>(reply.charac_no)) {
        return 0;
    }

    if (reply.request_type == 9002u) {
        PacketGuard packet;
        bool built = false;
        if (reply.error) {
            built = oldsrv::guild_board::BuildOpenFailureResponse(
                packet, reply.error);
        } else {
            const size_t entry_count = static_cast<size_t>(reply.entry_count);
            const size_t required_size = sizeof(reply) +
                entry_count * sizeof(GuildBoardReplyEntry);
            if (required_size > static_cast<size_t>(payload_size)) {
                return 0;
            }

            const GuildBoardReplyEntry* const entries =
                reinterpret_cast<const GuildBoardReplyEntry*>(
                    payload + sizeof(reply));
            std::vector<oldsrv::guild_board::BoardEntry> response_entries;
            response_entries.reserve(entry_count);
            for (size_t index = 0u; index < entry_count; ++index) {
                const GuildBoardReplyEntry& entry = entries[index];
                const char* const author_end = static_cast<const char*>(
                    std::memchr(entry.author_name, 0,
                                sizeof(entry.author_name)));
                const char* const text_end = static_cast<const char*>(
                    std::memchr(entry.text, 0, sizeof(entry.text)));
                if (!author_end || !text_end) {
                    return 0;
                }

                int elapsed = GlobalData::system_time()->getCurSec() -
                              entry.created_time;
                if (elapsed < 0) {
                    elapsed = 0;
                }

                oldsrv::guild_board::BoardEntry response_entry;
                response_entry.can_delete = entry.can_delete == 1u;
                response_entry.author_job = entry.author_job;
                response_entry.is_self =
                    user->get_charac_no(-1) ==
                    static_cast<int>(entry.author_charac_no);
                response_entry.author_name_cp936 = entry.author_name;
                response_entry.author_name_length =
                    static_cast<size_t>(author_end - entry.author_name);
                response_entry.board_index = entry.board_index;
                response_entry.elapsed_seconds =
                    static_cast<uint32_t>(elapsed);
                response_entry.text_cp936 = entry.text;
                response_entry.text_length =
                    static_cast<size_t>(text_end - entry.text);
                response_entries.push_back(response_entry);
            }
            built = oldsrv::guild_board::BuildOpenSuccessResponse(
                packet, reply.total_count,
                response_entries.empty() ? 0 : &response_entries[0],
                response_entries.size());
        }
        if (!built) {
            return 0;
        }
        if (!reply.error) {
            cMyTrace trace(
                "virtual int Inter_GuildBoardData::dispatch_sig(CUser*, char*, int)",
                19281,
                0);
            trace("GUILD_BOARD : CHARAC NO : %u, CODE : %u, TOTAL CNT : %u, CNT : %u : BOARD DATA SEND!!",
                  user->get_charac_no(-1),
                  reply.request_type,
                  reply.total_count,
                  reply.entry_count);
        }
        user->Send(packet);
        return 0;
    }

    if (!IsExactGuildBoardWriteServiceFrame(reply, payload_size)) {
        return 0;
    }

    oldsrv::guild_board_write_transaction::SessionIdentity identity;
    uint32_t now_seconds = 0u;
    if (!CaptureGuildBoardWriteIdentity(user, &identity) ||
        !GetGuildBoardTime(&now_seconds)) {
        return 0;
    }

    PacketGuard packet;
    bool built = false;
    if (reply.error != 0u) {
        built = oldsrv::guild_board::BuildWriteFailureResponse(packet,
                                                                reply.error);
    } else {
        const size_t entry_count = static_cast<size_t>(reply.entry_count);
        const GuildBoardReplyEntry* const entries =
            reinterpret_cast<const GuildBoardReplyEntry*>(
                payload + sizeof(GuildBoardReplyPrefix));
        std::vector<oldsrv::guild_board::BoardEntry> response_entries;
        response_entries.reserve(entry_count);
        for (size_t index = 0u; index < entry_count; ++index) {
            const GuildBoardReplyEntry& entry = entries[index];
            if (entry.can_delete > 1u ||
                entry.author_job >= oldsrv::config::kCharacterJobCount ||
                entry.author_charac_no == 0u) {
                return 0;
            }
            const char* const author_end = static_cast<const char*>(
                std::memchr(entry.author_name, 0, sizeof(entry.author_name)));
            const char* const text_end = static_cast<const char*>(
                std::memchr(entry.text, 0, sizeof(entry.text)));
            if (!author_end || author_end == entry.author_name ||
                !text_end || text_end == entry.text) {
                return 0;
            }

            int64_t elapsed = static_cast<int64_t>(now_seconds) -
                              static_cast<int64_t>(entry.created_time);
            if (elapsed < 0) {
                elapsed = 0;
            } else if (elapsed > INT_MAX) {
                elapsed = INT_MAX;
            }
            oldsrv::guild_board::BoardEntry response_entry;
            response_entry.can_delete = entry.can_delete == 1u;
            response_entry.author_job = entry.author_job;
            response_entry.is_self =
                identity.charac_no == entry.author_charac_no;
            response_entry.author_name_cp936 = entry.author_name;
            response_entry.author_name_length =
                static_cast<size_t>(author_end - entry.author_name);
            response_entry.board_index = entry.board_index;
            response_entry.elapsed_seconds = static_cast<uint32_t>(elapsed);
            response_entry.text_cp936 = entry.text;
            response_entry.text_length =
                static_cast<size_t>(text_end - entry.text);
            response_entries.push_back(response_entry);
        }
        built = oldsrv::guild_board::BuildWriteSuccessResponse(
            packet,
            reply.total_count,
            response_entries.empty() ? 0 : &response_entries[0],
            response_entries.size());
    }
    if (!built) {
        return 0;
    }

    oldsrv::guild_board_write_transaction::PendingView consumed;
    if (oldsrv::guild_board_write_transaction::Consume(
            identity, reply.charac_no, now_seconds, &consumed) !=
        oldsrv::guild_board_write_transaction::CONSUME_MATCHED) {
        return 0;
    }

    if (reply.error == 0u) {
        cMyTrace trace(
            "virtual int Inter_GuildBoardData::dispatch_sig(CUser*, char*, int)",
            19281,
            0);
        trace("GUILD_BOARD : CHARAC NO : %u, CODE : %u, TOTAL CNT : %u, CNT : %u : BOARD DATA SEND!!",
              identity.charac_no,
              reply.request_type,
              reply.total_count,
              reply.entry_count);
    }
    user->Send(packet);
    return 0;
}

// IDA_EA: 0x84EE4C8
// IDA_NAME: _ZN20Inter_GuildBoardDataC2Ev
Inter_GuildBoardData::Inter_GuildBoardData() {}

// IDA_EA: 0x84F751E / 0x84F754E
// IDA_NAME: _ZN20Inter_GuildBoardDataD2Ev / _ZN20Inter_GuildBoardDataD0Ev
Inter_GuildBoardData::~Inter_GuildBoardData() {}

// IDA_EA: 0x84DF2AC
// IDA_NAME: _ZN22Inter_GuildBoardDelete12dispatch_sigEP5CUserPci
int Inter_GuildBoardDelete::dispatch_sig(CUser* user,
                                         char* payload,
                                         int payload_size) {
    (void)payload_size;
    const GuildBoardReplyPrefix& reply =
        *reinterpret_cast<const GuildBoardReplyPrefix*>(payload);
    if (user->get_state() <= 2 ||
        user->get_charac_no(-1) != static_cast<int>(reply.charac_no)) {
        return 0;
    }
    PacketGuard packet;
    packet.put_header(1, ENUM_CMDPACKET_DELETE_GUILDBOARD_TEXT);
    if (reply.error) {
        packet.put_byte(0);
        packet.put_short(reply.error);
    } else {
        packet.put_byte(1);
    }
    packet.finalize(true);
    user->Send(packet);
    return 0;
}

// IDA_EA: 0x84EE4E4
// IDA_NAME: _ZN22Inter_GuildBoardDeleteC2Ev
Inter_GuildBoardDelete::Inter_GuildBoardDelete() {}

// IDA_EA: 0x84F74D0 / 0x84F7500
// IDA_NAME: _ZN22Inter_GuildBoardDeleteD2Ev / _ZN22Inter_GuildBoardDeleteD0Ev
Inter_GuildBoardDelete::~Inter_GuildBoardDelete() {}
