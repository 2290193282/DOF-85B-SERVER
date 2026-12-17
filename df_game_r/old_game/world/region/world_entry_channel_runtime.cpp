#include "old_game/world/region/game_world.h"
#include "old_game/dungeon/raid/raid_town_runtime.h"
#include "old_game/dungeon/instance/carrier_entry_quota.h"
#include "old_game/dungeon/instance/lost_land_entry.h"
#include "old_game/appearance/fashion/name_tag_runtime.h"

#include "common/config.h"
#include "old_game/world/region/world_area_types.h"
#include "old_data/channel/channel_db_payloads.h"
#include "old_data/channel/channel_script_t.h"
#include "core/config/env/environment.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "common/manager/user.h"
#include "old_game/pvp/battlefield/pvp_assault.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/log/format/trace.h"

#include <map>
#include <stdint.h>
#include <string.h>
#include <string>
#include <utility>


namespace {

typedef std::map<int, int> OccupationCounts;
typedef std::map<CUser*, village_object::ClientObjectOwnerState>
    ClientObjectOwnerStateMap;

ClientObjectOwnerStateMap& ClientObjectOwnerStates() {
    static ClientObjectOwnerStateMap states;
    return states;
}

Village* VillageAt(GameWorld* world, int village_index) {
    if (village_index < 0 || village_index >= MAX_VILLAGE_NUM) {
        return 0;
    }
    return world->villages_ ? &world->villages_[village_index] : 0;
}

bool BeginBasicInfoPacket(PacketGuard& packet, int* count_index) {
    if (!count_index || !packet.get()) {
        return false;
    }
    packet.clear();
    if (packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_USERINFO) != 1 ||
        packet.put_byte(0) != 1) {
        return false;
    }
    *count_index = packet.get_index();
    return packet.put_short(0) == 1 &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool FinalizeBasicInfoPacket(PacketGuard& packet,
                             int count_index,
                             int record_count) {
    return packet.get() &&
           packet.put_short(count_index, record_count) == 1 &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           packet.finalize(true) != 0 && packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool IsFinalizedNotification(PacketGuard& packet,
                             ENUM_NOTIPACKET packet_id) {
    PacketBuf* const raw_packet = packet.get();
    if (!raw_packet || !packet.is_finallized() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        packet.get_len() < PacketBuf::PACKET_HEADER_SIZE) {
        return false;
    }
    const SC_Header* const header =
        reinterpret_cast<const SC_Header*>(raw_packet->get_packet(0));
    return header->cmd == ENUM_PACKETCLASS_NOTIPACKET &&
           header->type == packet_id;
}

bool IsUserInfoModeZeroDraft(PacketGuard& packet) {
    PacketBuf* const raw_packet = packet.get();
    if (!raw_packet || packet.is_finallized() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        packet.get_index() < PacketBuf::PACKET_HEADER_SIZE + 3) {
        return false;
    }
    const SC_Header* const header =
        reinterpret_cast<const SC_Header*>(raw_packet->get_packet(0));
    return header->cmd == ENUM_PACKETCLASS_NOTIPACKET &&
           header->type == ENUM_NOTIPACKET_USERINFO &&
           raw_packet->at(PacketBuf::PACKET_HEADER_SIZE) == 0;
}

}  // namespace


namespace village_object {

void ResetClientObjectOwnerState(CUser* recipient) {
    if (recipient) {
        ClientObjectOwnerStates()[recipient].Reset();
    }
}

void ForgetClientObjectOwnerState(CUser* recipient) {
    if (recipient) {
        ClientObjectOwnerStates().erase(recipient);
    }
}

void EstablishDeliveredClientObjectOwners(CUser* recipient,
                                           const uint16_t* owner_indices,
                                           size_t owner_count,
                                           int delivery_result) {
    if (!recipient || delivery_result != 1 ||
        (!owner_indices && owner_count != 0u)) {
        return;
    }

    ClientObjectOwnerState& state = ClientObjectOwnerStates()[recipient];
    state.RecordDeliveredOwners(
        owner_indices, owner_count, delivery_result);
}

void RemoveDeliveredClientObjectOwner(CUser* recipient,
                                      uint16_t owner_index,
                                      int delivery_result) {
    if (!recipient) {
        return;
    }
    ClientObjectOwnerStateMap::iterator state =
        ClientObjectOwnerStates().find(recipient);
    if (state != ClientObjectOwnerStates().end()) {
        state->second.RecordDeliveredRemoval(
            owner_index, delivery_result);
    }
}

ClientObjectOwnerState SnapshotClientObjectOwnerState(CUser* recipient) {
    if (!recipient) {
        return ClientObjectOwnerState();
    }
    ClientObjectOwnerStateMap::const_iterator state =
        ClientObjectOwnerStates().find(recipient);
    return state == ClientObjectOwnerStates().end()
               ? ClientObjectOwnerState()
               : state->second;
}

}  // namespace village_object


// IDA_EA: 0x86C46BA
// IDA_NAME: _ZN9GameWorld15get_dispositionEiiPN11pvp_assault12CDispositionE
// DEMANGLED: GameWorld::get_disposition(int,int,pvp_assault::CDisposition *)
int GameWorld::get_disposition(int village_index,
                               int area_index,
                               pvp_assault::CDisposition* disposition) {
    if (!check_valid_area(village_index, area_index)) {
        return 0;
    }

    Village* village = VillageAt(this, village_index);
    Area* area = village ? village->getArea(area_index) : 0;
    return area ? disposition->SetVirtualMap(&area->map_areas) : 0;
}

// IDA_EA: 0x86C4B0A
// IDA_NAME: _ZN9GameWorld14make_unique_idEv
// DEMANGLED: GameWorld::make_unique_id(void)
int GameWorld::make_unique_id() {
    do {
        ++next_unique_id_;
        if (next_unique_id_ == 0xffffu) {
            next_unique_id_ = 0;
        }
    } while (users_in_world_.find(next_unique_id_) != users_in_world_.end());

    return next_unique_id_;
}

// IDA_EA: 0x86C4C24
// IDA_NAME: _ZN9GameWorld12find_sessionEj
// DEMANGLED: GameWorld::find_session(unsigned int)
uint16_t GameWorld::find_session(unsigned int account_id) {
    GameWorldSessionMap::const_iterator found =
        sessions_by_account_.find(account_id);
    return found == sessions_by_account_.end() ? 0 : found->second;
}

// IDA_EA: 0x86C4CAA
// IDA_NAME: _ZN9GameWorld33find_user_from_world_byaccid_loopEj
// DEMANGLED: GameWorld::find_user_from_world_byaccid_loop(unsigned int)
CUser* GameWorld::find_user_from_world_byaccid_loop(unsigned int account_id) {
    for (GameWorldUserMap::const_iterator it = users_in_world_.begin();
         it != users_in_world_.end(); ++it) {
        if (it->second &&
            static_cast<unsigned int>(it->second->get_acc_id()) == account_id) {
            return it->second;
        }
    }
    return 0;
}

// IDA_EA: 0x86C4D40
// IDA_NAME: _ZN9GameWorld28find_user_from_world_byaccidEj
// DEMANGLED: GameWorld::find_user_from_world_byaccid(unsigned int)
CUser* GameWorld::find_user_from_world_byaccid(unsigned int account_id) {
    const uint16_t user_uid = find_session(account_id);
    return find_from_world(user_uid);
}

// IDA_EA: 0x86C4E0C
// IDA_NAME: _ZN9GameWorld14CheckUserCountEi
// DEMANGLED: GameWorld::CheckUserCount(int)
bool GameWorld::CheckUserCount(int additional_user_count) {
    return static_cast<int>(users_in_world_.size()) + additional_user_count <=
        G_CEnvironment()->get_max_user_num();
}

// IDA_EA: 0x86C4E50
// IDA_NAME: _ZN9GameWorld16reach_game_worldEP5CUser
// DEMANGLED: GameWorld::reach_game_world(CUser *)
int GameWorld::reach_game_world(CUser* user) {
    if (!user) {
        return 0;
    }

    const uint16_t unique_id = static_cast<uint16_t>(user->get_unique_id());
    if (users_in_world_.find(unique_id) != users_in_world_.end()) {
        return 0;
    }

    const uint32_t account_id = static_cast<uint32_t>(user->get_acc_id());
    if (sessions_by_account_.find(account_id) != sessions_by_account_.end() ||
        !CheckUserCount(1)) {
        return 0;
    }

    const int village_index =
        static_cast<unsigned char>(user->getCurCharacVill());
    Village* const village = getUserVillage(user);
    const int gate_area = village ? village->get_gate_area() : -1;
    if (!village || !check_valid_area(village_index, gate_area)) {
        LogManager::logFormat(
            1,
            "world_entry_channel_runtime.cpp",
            "int GameWorld::reach_game_world(CUser*)",
            0,
            "[WORLD_ENTRY][INVALID_GATE_AREA] uid=%d village=%d area=%d",
            user->GetUID(),
            village_index,
            gate_area);
        return 0;
    }

    users_in_world_.insert(std::make_pair(unique_id, user));
    sessions_by_account_[account_id] = unique_id;
    user->set_area(gate_area);

    user->set_state(3);
    name_tag::BeginSession(user);
    carrier_entry_quota::ResetUser(user); // fresh actor generation on every world entry.
    carrier_entry_quota::Load(user); // identity established; ACK refreshes initial USERINFO1.
    lost_land_entry::ResetUser(user);
    lost_land_entry::Load(user);
    EraseLoginUser(user);
    // A CUser pointer and its 16-bit world id can both be reused by a later
    // character session.  Begin from no client-side owners and rebuild only
    // from mode-0 USERINFO frames delivered in this world session.
    village_object::ResetClientObjectOwnerState(user);
    send_AllBasicInfo(user);

    private_store::CPrivateStoreMgr* store_mgr =
        private_store::GetInstancePrivateStoreMgr();
    if (user->IsPermissionPrivateStore()) {
        store_mgr->Enter(user);
    } else {
        store_mgr->LoadPrivateStore(user);
    }

    if (user->isHangameUser()) {
        ++hangame_user_count_;
    } else {
        ++other_user_count_;
    }
    return 1;
}

// IDA_EA: 0x86C83FC
// IDA_NAME: _ZN9GameWorld17send_AllBasicInfoEP5CUser
// DEMANGLED: GameWorld::send_AllBasicInfo(CUser *)
void GameWorld::send_AllBasicInfo(CUser* user) {
    if (!user) {
        return;
    }
    bool saw_visible_owner = false;
    for (GameWorldUserMap::const_iterator it = users_in_world_.begin();
         it != users_in_world_.end(); ++it) {
        CUser* world_user = it->second;
        if (!world_user) {
            cMyTrace trace("void GameWorld::send_AllBasicInfo(CUser*)",
                           3062,
                           5);
            trace("[%s][%d]",
                  "void GameWorld::send_AllBasicInfo(CUser*)",
                  3062);
            continue;
        }
        if (!world_user->IsCurCharacVisible() || !raid_town::CanSee(world_user, user)) {
            continue;
        }
        saw_visible_owner = true;

        // CLIENT_IDA_EVIDENCE: HandleNotiUserInfo @0x00D844F0 reads the
        // mode-0 u16 count only as an empty/non-empty selector.  Its non-empty
        // path calls ReadBasicUserInfoRecord exactly once at 0x00D84576 and
        // then returns; unlike modes 1, 2 and 3, it has no count loop.  A
        // multi-owner mode-0 frame therefore leaves every row after the first
        // unconsumed and can make the joining client lose its own actor or
        // reject the packet.  Deliver one official count=1 frame per owner.
        PacketGuard packet;
        int basic_info_header = 0;
        if (!BeginBasicInfoPacket(packet, &basic_info_header)) {
            return;
        }
        if (world_user->make_basic_info(packet, 0) != 1 ||
            packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
            !FinalizeBasicInfoPacket(packet, basic_info_header, 1)) {
            cMyTrace trace("void GameWorld::send_AllBasicInfo(CUser*)",
                           3043,
                           5);
            trace("[%s][%d]",
                  "void GameWorld::send_AllBasicInfo(CUser*)",
                  3043);
            continue;
        }

        const uint16_t owner_index =
            static_cast<uint16_t>(world_user->get_unique_id());
        const int delivery_result = user->Send(packet);
        village_object::EstablishDeliveredClientObjectOwners(
            user, &owner_index, 1u, delivery_result);
    }

    // Preserve the client's explicit empty-snapshot path when the world has no
    // visible owner at all.  Do not use count zero as a fallback for a failed
    // non-empty record, because that would hide a server serialization error.
    if (!saw_visible_owner) {
        PacketGuard empty_packet;
        int count_index = 0;
        if (BeginBasicInfoPacket(empty_packet, &count_index) &&
            FinalizeBasicInfoPacket(empty_packet, count_index, 0)) {
            user->Send(empty_packet);
        }
    }
}

int GameWorld::send_basic_user_info(PacketGuard& packet, CUser* owner) {
    // NOTI2 is compressed inside PacketBuf::finalize, so its raw mode byte
    // must be verified while the complete writer output is still a draft.
    // Finalize here, after that proof, and only then expose the packet to any
    // recipient or owner-state transition.
    if (!owner || !IsUserInfoModeZeroDraft(packet) ||
        packet.finalize(true) == 0 || !packet.is_finallized() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        !IsFinalizedNotification(packet, ENUM_NOTIPACKET_USERINFO)) {
        return 0;
    }

    const uint16_t owner_index =
        static_cast<uint16_t>(owner->get_unique_id());
    int delivered_count = 0;
    if (static_cast<unsigned char>(owner->IsCurCharacVisible())) {
        for (GameWorldUserMap::iterator recipient = users_in_world_.begin();
             recipient != users_in_world_.end();
             ++recipient) {
            CUser* const recipient_user = recipient->second;
            if (!recipient_user || recipient_user->get_state() <= 2 ||
                !raid_town::CanSee(owner, recipient_user)) {
                continue;
            }
            const int delivery_result = recipient_user->Send(packet);
            village_object::EstablishDeliveredClientObjectOwners(
                recipient_user, &owner_index, 1u, delivery_result);
            if (delivery_result == 1) {
                ++delivered_count;
            }
        }
        return delivered_count;
    }

    const int delivery_result = owner->Send(packet);
    village_object::EstablishDeliveredClientObjectOwners(
        owner, &owner_index, 1u, delivery_result);
    if (delivery_result == 1) {
        return 1;
    }
    return 0;
}

bool GameWorld::send_user_leave(PacketGuard& packet,
                                uint16_t owner_index) {
    if (!IsFinalizedNotification(packet, ENUM_NOTIPACKET_USER_LEAVE)) {
        return false;
    }
    bool delivered = false;
    for (GameWorldUserMap::iterator recipient = users_in_world_.begin();
         recipient != users_in_world_.end();
         ++recipient) {
        CUser* const recipient_user = recipient->second;
        if (!recipient_user || recipient_user->get_state() <= 2) {
            continue;
        }
        const int delivery_result = recipient_user->Send(packet);
        village_object::RemoveDeliveredClientObjectOwner(
            recipient_user, owner_index, delivery_result);
        if (delivery_result == 1) {
            delivered = true;
        }
    }
    return delivered;
}

// IDA_EA: 0x86CB17C
// IDA_NAME: _ZN9GameWorld30updateDetailChannelServiceInfoEv
// DEMANGLED: GameWorld::updateDetailChannelServiceInfo(void)
int GameWorld::updateDetailChannelServiceInfo() {
    OccupationCounts counts;
    for (GameWorldUserMap::const_iterator it = users_in_world_.begin();
         it != users_in_world_.end(); ++it) {
        CUser* user = it->second;
        if (!user) {
            continue;
        }

        switch (user->get_state()) {
        case 3:
            ++counts[0];
            break;
        case 5:
            ++counts[1];
            break;
        case 6:
        case 7:
            ++counts[(GetChannelType() == 15 || GetChannelType() == 16) ? 9
                                                                          : 2];
            break;
        case 8:
            ++counts[6];
            break;
        case 10:
            ++counts[8];
            break;
        default:
            break;
        }
    }

    const int private_store_count =
        private_store::GetInstancePrivateStoreMgr()->GetPrivateStoreSize();
    if (private_store_count > 0) {
        counts[0] -= private_store_count;
        counts[7] = private_store_count;
    }

    for (OccupationCounts::const_iterator it = counts.begin();
         it != counts.end(); ++it) {
        struct DetailChannelServiceInfo {
            int occupation;
            int reserved;
            int game_channel_no;
            int user_count;
        } payload;
        payload.occupation = it->first;
        payload.reserved = 0;
        payload.game_channel_no = G_CEnvironment()->get_gc_no();
        payload.user_count = it->second;

        CStreamGuard guard(
            GlobalData::stream_pool()->Acquire("world.cpp", 4367), true);
        // LOGDB uses the same DBTask route header: signal and requester are
        // both 32-bit for signal 106.
        *guard << 106;
        *guard << -1;
        guard->put_binary(&payload, sizeof(payload));
        GlobalData::msgq_mgr()->put(MsgQueueMgr::LOGDB_Q, guard);
    }
    return 0;
}

// IDA_EA: 0x86CB61A
// IDA_NAME: _ZN9GameWorld19GetChannelUserCountE17ENUM_SERVER_GROUPR19stOccStatisticByAge
// DEMANGLED: GameWorld::GetChannelUserCount(ENUM_SERVER_GROUP,stOccStatisticByAge &)
int GameWorld::GetChannelUserCount(ENUM_SERVER_GROUP server_group,
                                   stOccStatisticByAge& count_by_age) {
    int user_count = 0;
    for (GameWorldUserMap::const_iterator it = users_in_world_.begin();
         it != users_in_world_.end(); ++it) {
        CUser* user = it->second;
        if (!user || user->GetServerGroup() != server_group) {
            continue;
        }

        ++user_count;
        const unsigned int age = static_cast<unsigned int>(user->GetAge());
        if (age <= 99u) {
            ++count_by_age.count_by_age[age ? age - 1u : 0u];
        } else {
            ++count_by_age.count_by_age[99];
        }
    }
    return user_count;
}

// IDA_EA: 0x86CB72A
// IDA_NAME: _ZN9GameWorld17UpdateChannelUserEv
// DEMANGLED: GameWorld::UpdateChannelUser(void)
void GameWorld::UpdateChannelUser() {
    SIG_UPDATE_CHANNEL payload;
    memset(&payload, 0, sizeof(payload));
    payload.gc_no = G_CEnvironment()->get_gc_no();
    payload.gc_now = static_cast<int16_t>(
        users_in_world_.size());

    for (int job = 0; job < oldsrv::config::kCharacterJobCount; ++job) {
        payload.occupation_counts[job] = occupation_counts_[job];
    }
    payload.hangame_count = hangame_user_count_;
    payload.nexon_count = other_user_count_;

    CStreamGuard guard(
        GlobalData::stream_pool()->Acquire("world.cpp", 4422), true);
    // DBTask::DBProcess extracts the route and requester as two 32-bit
    // integers.  The original 0x86CB72A call sequence invokes
    // CStreamGuard::operator<<(int) for both values; using the char
    // overload shifts SIG_UPDATE_CHANNEL over the payload bytes.
    *guard << 46;
    *guard << -1;
    guard->put_binary(&payload, sizeof(payload));
    GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q, guard);
}

// IDA_EA: 0x86CB88A
// IDA_NAME: _ZN9GameWorld13InsertChannelEi17ENUM_SERVER_GROUP
// DEMANGLED: GameWorld::InsertChannel(int,ENUM_SERVER_GROUP)
void GameWorld::InsertChannel(int game_channel_no,
                              ENUM_SERVER_GROUP server_group) {
    SIG_INSERT_CHANNEL payload;
    memset(&payload, 0, sizeof(payload));

    CEnvironment* environment = G_CEnvironment();
    payload.gc_no = game_channel_no;
    strncpy(payload.gc_ip, environment->get_server_ip(),
            sizeof(payload.gc_ip));
    // Original 0x86CB88A stores CEnvironment::get_tcp_port() in gc_port.
    // This is the client-facing game port advertised by game_channel, not
    // the companion UDP port.
    payload.gc_port = static_cast<uint16_t>(environment->get_tcp_port());
    payload.gc_max = static_cast<int16_t>(environment->get_max_user_num());
    // InsertChannel @ 0x86CB88A writes CEnvironment+888 into gc_game.
    // Despite the legacy wire-field name, this is the server-group number.
    payload.gc_game = static_cast<char>(environment->get_server_group());
    // The original copies CEnvironment::get_channel_name() into gc_channel.
    // udp_ip_channel is a separate bridge setting and must not be advertised
    // as the selectable channel name.
    strncpy(payload.gc_channel, environment->get_channel_name(),
            sizeof(payload.gc_channel));
    payload.gc_ch_group = static_cast<int16_t>(environment->get_channel_no());

    const channel_script_t* channel_script =
        G_CDataManager()->GetChannelScript();
    const channel_info_t* channel_info =
        channel_script->getChannelInfo(
            // InsertChannel @ 0x86CB88A reads CEnvironment+888 here:
            // the channel-script outer key is the configured server group.
            static_cast<uint8_t>(environment->get_server_group()),
            static_cast<uint32_t>(environment->get_channel_no()));
    if (channel_info) {
        strncpy(payload.gc_channeltype,
                channel_info->dungeon_group_name.c_str(),
                sizeof(payload.gc_channeltype));
        payload.gc_type = channel_info->channel_type;
    } else if (environment->get_channel_type() == 22 ||
               environment->get_channel_type() == 23) {
        // CN12 public/Raid channels may be absent from the old embedded PVF
        // catalog. Retain their configured kind in the DB advertisement;
        // the Bridge download owns the added channel-number/name rows.
        strncpy(payload.gc_channeltype,
                environment->get_channel_type() == 22 ? "[none]" : "[raid]",
                sizeof(payload.gc_channeltype));
        payload.gc_type = environment->get_channel_type();
    }
    payload.server_group = server_group;

    CStreamGuard guard(
        GlobalData::stream_pool()->Acquire("world.cpp", 4512), true);
    // Match the original CStreamGuard::operator<<(int) route header.
    *guard << 45;
    *guard << -1;
    guard->put_binary(&payload, sizeof(payload));
    GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q, guard);
}

// IDA_EA: 0x86CBABA
// IDA_NAME: _ZN9GameWorld13DeleteChannelEi17ENUM_SERVER_GROUP
// DEMANGLED: GameWorld::DeleteChannel(int,ENUM_SERVER_GROUP)
void GameWorld::DeleteChannel(int game_channel_no,
                              ENUM_SERVER_GROUP server_group) {
    SIG_DELETE_CHANNEL payload;
    memset(&payload, 0, sizeof(payload));
    payload.gc_no = game_channel_no;
    payload.server_group = server_group;

    CStreamGuard guard(
        GlobalData::stream_pool()->Acquire("world.cpp", 4540), true);
    // Match the original CStreamGuard::operator<<(int) route header.
    *guard << 47;
    *guard << -1;
    guard->put_binary(&payload, sizeof(payload));
    GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q, guard);
}

// IDA_EA: 0x86CBBF6
// IDA_NAME: _ZN9GameWorld31is_dungeon_tag_matching_channelEPc
// DEMANGLED: GameWorld::is_dungeon_tag_matching_channel(char *)
int GameWorld::is_dungeon_tag_matching_channel(char* tag) {
    CEnvironment* environment = G_CEnvironment();
    const channel_info_t* channel_info =
        G_CDataManager()->GetChannelScript()->getChannelInfo(
            // is_dungeon_tag_matching_channel @ 0x86CBBF6 uses the same
            // CEnvironment+888 server-group key as InsertChannel.
            static_cast<uint8_t>(environment->get_server_group()),
            static_cast<uint32_t>(environment->get_channel_no()));
    return channel_info &&
        strcmp(tag, channel_info->dungeon_group_name.c_str()) == 0;
}

// IDA_EA: 0x86CF602
// IDA_NAME: _ZN9GameWorld14EraseLoginUserEP5CUser
// DEMANGLED: GameWorld::EraseLoginUser(CUser *)
bool GameWorld::EraseLoginUser(CUser* user) {
    const uint32_t account_id = static_cast<uint32_t>(user->get_acc_id());
    GameWorldLoginUserMap::iterator found = login_users_.find(account_id);
    if (found == login_users_.end()) {
        return false;
    }
    login_users_.erase(found);
    return true;
}
