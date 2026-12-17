#include "old_game/appearance/avatar/packet_dispatcher_disjoint_avatar.h"

#include <cstring>
#include <limits.h>
#include <map>
#include <new>

#include "common/config.h"
#include "old_game/progression/career/disjoint_abi.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "common/manager/user_history_log_abi.h"
#include "old_game/economy/inventory/item.h"
#include "common/manager/server_utility.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "common/manager/statistic_proxy_abi.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/stackable/stackable_script_types.h"
#include "old_game/appearance/avatar/avatar_emblem_command_protocol.h"
#include "old_game/appearance/avatar/avatar_emblem_mutation_runtime.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/activity/schedule/event_packets.h"
#include "old_game/economy/equipment/avatar_equipment_value_types.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/PacketEnum.h"

namespace {

const char kDispatchSignature[] =
    "virtual int Dispatcher_DisJointAvatar::dispatch_sig(CUser*, PacketBuf&)";
const INVEN_TYPE kDisjointAvatarInventory = static_cast<INVEN_TYPE>(2);
const INVEN_TYPE kDisjointRewardInventory = static_cast<INVEN_TYPE>(1);
const eItemDelReason kDisjointAvatarDeleteReason =
    static_cast<eItemDelReason>(6);
const eItemAddReason kDisjointRewardAddReason =
    static_cast<eItemAddReason>(10);

typedef bool (*AvatarFunctionSlot)(const CItem*, ENUM_AVATAR_FUNC_FILTER);

uint16_t ReadEmblemType(const stAvatarEmblemInfo_t& emblem, int index) {
    return emblem.sockets[index].socket_type;
}

int GetItemType(const CItem* item) {
    return item->vtable_->get_item_type(item);
}

bool IsAvatarDisjointEnabled(const CItem* item) {
    const AvatarFunctionSlot enable =
        reinterpret_cast<AvatarFunctionSlot>(item->vtable_->slots_6_through_9[3]);
    return enable && enable(item, static_cast<ENUM_AVATAR_FUNC_FILTER>(2));
}

struct PreparedDisjointReward {
    Inven_Item item;
    avatar_emblem_command_protocol::DisjointAvatarItemResult response;
    int resulting_count;
};

int SendDisjointAvatarStatistic(const CItem* avatar_item) {
    if (!avatar_item) return 0;
    Packet_Avater_Disjoint_Statistic packet;
    packet.action_0a = 1;
    packet.first_grade_bucket_0e = avatar_item->get_rarity() == 2
                                        ? 2
                                        : avatar_item->get_grade() - 1;
    packet.first_item_type_12 = GetItemType(avatar_item);
    packet.first_succeeded_16 = 1;
    return GlobalData::s_statistic_proxy_mgr
        ->GetServerProxy(SERVER_GROUP_DEFAULT)
        ->SendPacket(reinterpret_cast<char*>(&packet), sizeof(packet));
}

int SendCreateEmblemStatistic(
    const std::vector<std::pair<int, int> >& items) {
    if (items.size() > 5u) return 0;
    Packet_Emblem_Create_Statistic packet;
    int emitted = 0;
    for (std::vector<std::pair<int, int> >::const_iterator item = items.begin();
         item != items.end(); ++item) {
        CItem* const result_item = G_CDataManager()->find_item(item->first);
        if (!result_item) return 0;
        packet.emblem_grades_0e[emitted] = result_item->get_grade();
        packet.emblem_counts_22[emitted] = item->second;
        if (++emitted > 5) break;
    }
    if (emitted != static_cast<int>(items.size())) return 0;
    packet.emblem_count_0a = emitted;
    return GlobalData::s_statistic_proxy_mgr
        ->GetServerProxy(SERVER_GROUP_DEFAULT)
        ->SendPacket(reinterpret_cast<char*>(&packet), sizeof(packet));
}

struct DisjointAvatarCompletionContext {
    Inven_Item avatar;
    int avatar_key;
    uint16_t avatar_slot;
    char ipg_agency_no[0x18];
    const CItem* avatar_item;
    std::vector<PreparedDisjointReward> prepared_rewards;
    std::vector<std::pair<int, int> > result_items;
    std::map<unsigned int, unsigned int> db_log_counts;
    std::map<unsigned int, int> db_log_types;
};

void DestroyDisjointAvatarCompletion(void* raw_context) {
    delete static_cast<DisjointAvatarCompletionContext*>(raw_context);
}

void CompleteDisjointAvatar(CUser* user, void* raw_context) {
    DisjointAvatarCompletionContext* const context =
        static_cast<DisjointAvatarCompletionContext*>(raw_context);
    if (!user || !context) return;
    cUserHistoryLog* const history = CUser_history_log(user);
    if (history) {
        history->AvatarItemDel(
            context->avatar.item_id_,
            context->avatar_key,
            context->ipg_agency_no,
            static_cast<eAvatarItemDelReason>(kDisjointAvatarDeleteReason));
        for (std::vector<PreparedDisjointReward>::const_iterator reward =
                 context->prepared_rewards.begin();
             reward != context->prepared_rewards.end(); ++reward) {
            history->ItemAdd(kDisjointRewardInventory,
                             reward->resulting_count,
                             reward->item.get_add_info(),
                             reward->item,
                             kDisjointRewardAddReason);
        }
    }
    for (std::map<unsigned int, unsigned int>::const_iterator log_item =
             context->db_log_counts.begin();
         log_item != context->db_log_counts.end(); ++log_item) {
        const std::map<unsigned int, int>::const_iterator log_type =
            context->db_log_types.find(log_item->first);
        if (log_type != context->db_log_types.end()) {
            (void)user->AddDBLogItem(
                log_item->first, log_item->second,
                static_cast<ENUM_DBLOG_ITEM_TYPE>(log_type->second));
        }
    }
    (void)SendDisjointAvatarStatistic(context->avatar_item);
    (void)SendCreateEmblemStatistic(context->result_items);
}

}  // namespace

// IDA_EA: 0x8217C06
// IDA_NAME: _ZN25Dispatcher_DisJointAvatar12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: Dispatcher_DisJointAvatar::dispatch_sig(CUser *,PacketBuf &)
int Dispatcher_DisJointAvatar::dispatch_sig(CUser* user, PacketBuf& packet) {
    avatar_emblem_command_protocol::DisjointAvatarRequest request = {};
    if (!avatar_emblem_command_protocol::ReadDisjointAvatarRequest(
            packet, request)) {
        return LineFunc(51880, kDispatchSignature, 0, 0);
    }
    if (!user || user->get_state() != 3 || !user->getCurCharacR()) {
        if (user) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 17);
        }
        return 0;
    }

    const int socket_error = user->isEnableAvatarSocketAction();
    if (socket_error != 0) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR,
                                 static_cast<unsigned char>(socket_error));
        return 0;
    }
    if (ARAD::Singleton<ServiceRestrictManager>::Get()->isRestricted(
            user, RestrictCategory::AuthMobile, 20)) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 209);
        return 0;
    }

    CInventory* const inventory = user->getCurCharacInvenW();
    if (!inventory ||
        !inventory->is_avatar_inventory_slot_open(
            static_cast<int>(request.avatar_slot))) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 17);
        return 0;
    }
    if (user->CheckItemLock(kDisjointAvatarInventory,
                            static_cast<int>(request.avatar_slot))) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 213);
        return 0;
    }

    const Inven_Item avatar = inventory->GetInvenSlot(
        kDisjointAvatarInventory, request.avatar_slot);
    if (avatar.isEmpty() ||
        static_cast<uint32_t>(avatar.item_id_) != request.avatar_item_id) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 17);
        return 0;
    }

    CItem* const avatar_item = G_CDataManager()->find_item(avatar.item_id_);
    if (!avatar_item) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 17);
        return 0;
    }
    if (avatar_item->get_grade() == 0 || avatar_item->get_grade() > 3) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 19);
        return 0;
    }
    if (!IsAvatarDisjointEnabled(avatar_item)) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 23);
        return 0;
    }

    const int avatar_key = avatar.get_add_info();
    const WongWork::CAvatarItemMgr* const avatar_manager =
        inventory->GetAvatarItemMgrR();
    if (!avatar_manager || avatar_manager->GetExpireDate(avatar_key) != 0) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 23);
        return 0;
    }
    if (avatar.upgrade_separate_.IsTradeRestriction()) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 23);
        return 0;
    }

    const stAvatarEmblemInfo_t* const emblem =
        avatar_manager->getJewelSocketData(avatar_key);
    const int jewel_type_index = GetItemType(avatar_item) == 9
                                     ? -1
                                     : _selectJewelTypeIndex(emblem);

    std::vector<std::pair<int, int> > result_items;
    const int result =
        _getResultItems(user, avatar_item, jewel_type_index, result_items);
    if (result != 0) {
        user->SendCmdErrorPacket(
            ENUM_CMDPACKET_DISJOINT_AVATAR,
            static_cast<unsigned char>(result));
        return 0;
    }
    if (inventory->check_empty_count(static_cast<Inven_Item::ITEM_TYPE>(9),
                                     static_cast<int>(result_items.size())) !=
        1) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 4);
        return 0;
    }

    char ipg_agency_no[0x18] = {};
    const char* const source_ipg_agency_no =
        avatar_manager->GetIPGAgencyNo(avatar_key);
    if (source_ipg_agency_no) {
        std::strncpy(ipg_agency_no,
                     source_ipg_agency_no,
                     sizeof(ipg_agency_no) - 1);
    }

    InventoryMemory expected_memory;
    InventoryMemory desired_memory;
    CInventory expected;
    CInventory desired;
    if (!expected.SetInventoryMemory(&expected_memory) ||
        !desired.SetInventoryMemory(&desired_memory) ||
        !expected.copy_transaction_state(*inventory) ||
        !desired.copy_transaction_state(expected)) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 22);
        return 0;
    }
    if (desired.delete_item(kDisjointAvatarInventory,
                            static_cast<int>(request.avatar_slot),
                            1,
                            kDisjointAvatarDeleteReason,
                            false) != 1) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 22);
        return 0;
    }
    WongWork::CAvatarItemMgr* const desired_avatar_manager =
        desired.GetAvatarItemMgrW();
    if (!desired_avatar_manager ||
        desired_avatar_manager->UnRegistItem(avatar_key) != 1) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 22);
        return 0;
    }

    std::vector<PreparedDisjointReward> prepared_rewards;
    std::vector<avatar_emblem_command_protocol::DisjointAvatarItemResult>
        response_items;
    std::map<unsigned int, unsigned int> db_log_counts;
    std::map<unsigned int, int> db_log_types;
    prepared_rewards.reserve(result_items.size());
    response_items.reserve(result_items.size());
    for (std::vector<std::pair<int, int> >::const_iterator result_item =
             result_items.begin();
         result_item != result_items.end();
         ++result_item) {
        if (result_item->first <= 0 || result_item->second <= 0) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 22);
            return 0;
        }
        CItem* const reward_prototype =
            G_CDataManager()->find_item(result_item->first);
        if (!reward_prototype || reward_prototype->is_stackable() != 1) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 22);
            return 0;
        }

        PreparedDisjointReward reward = {};
        reward.item.reset();
        reward.item.item_id_ = result_item->first;
        reward.item.set_add_info(result_item->second);
        reward_prototype->vtable_->make_item(reward_prototype, reward.item);
        const int inserted_slot = desired.insertPreparedStackableItem(
            reward.item, kDisjointRewardAddReason);
        if (inserted_slot < 0) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 4);
            return 0;
        }
        const Inven_Item inserted_item = desired.GetInvenSlot(
            kDisjointRewardInventory, inserted_slot);
        if (inserted_item.item_id_ != reward.item.item_id_ ||
            inserted_item.get_add_info() <= 0) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 22);
            return 0;
        }
        reward.response.inventory_slot =
            static_cast<uint16_t>(inserted_slot);
        reward.response.item_id =
            static_cast<uint32_t>(reward.item.item_id_);
        reward.response.count =
            static_cast<uint32_t>(reward.item.get_add_info());
        reward.resulting_count = inserted_item.get_add_info();
        response_items.push_back(reward.response);
        prepared_rewards.push_back(reward);

        const unsigned int item_id = reward.response.item_id;
        const int db_log_type = G_CDataManager()->IsDBLogItem(item_id);
        if (db_log_type != -1) {
            const unsigned int count = reward.response.count;
            const unsigned int accumulated = db_log_counts[item_id];
            if (count > UINT_MAX - accumulated) {
                user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 22);
                return 0;
            }
            db_log_counts[item_id] = accumulated + count;
            db_log_types[item_id] = db_log_type;
        }
    }

    if (!user->ReserveDBLogItemCapacity(
            static_cast<unsigned int>(db_log_counts.size()))) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 22);
        return 0;
    }
    for (std::map<unsigned int, unsigned int>::const_iterator log_item =
             db_log_counts.begin();
         log_item != db_log_counts.end();
         ++log_item) {
        if (!user->CanAddDBLogItem(log_item->first, log_item->second)) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 22);
            return 0;
        }
    }

    PacketBuf* const prepared_response = new (std::nothrow) PacketBuf;
    if (!prepared_response ||
        !avatar_emblem_command_protocol::BuildDisjointAvatarSuccess(
            *prepared_response,
            request.avatar_slot,
            response_items.empty() ? 0 : &response_items[0],
            response_items.size())) {
        delete prepared_response;
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 22);
        return 0;
    }
    DisjointAvatarCompletionContext* const completion =
        new (std::nothrow) DisjointAvatarCompletionContext;
    if (!completion) {
        delete prepared_response;
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 22);
        return 0;
    }
    completion->avatar = avatar;
    completion->avatar_key = avatar_key;
    completion->avatar_slot = request.avatar_slot;
    std::memcpy(completion->ipg_agency_no, ipg_agency_no,
                sizeof(completion->ipg_agency_no));
    completion->avatar_item = avatar_item;
    try {
        completion->prepared_rewards = prepared_rewards;
        completion->result_items = result_items;
        completion->db_log_counts = db_log_counts;
        completion->db_log_types = db_log_types;
    } catch (...) {
        delete completion;
        delete prepared_response;
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 22);
        return 0;
    }
    avatar_emblem_mutation::DatabaseProjection projection;
    projection.avatar_mutation_kind =
        avatar_emblem_mutation::kDatabaseMutationDisjointHistory;
    projection.avatar_ui_id = static_cast<uint32_t>(avatar_key);
    std::memcpy(projection.expected_ipg_agency_no, ipg_agency_no,
                sizeof(projection.expected_ipg_agency_no));
    std::memcpy(projection.desired_ipg_agency_no, ipg_agency_no,
                sizeof(projection.desired_ipg_agency_no));
    projection.expected_avatar_slot = static_cast<uint16_t>(
        request.avatar_slot + oldsrv::config::kAvatarInventorySlotBase);
    projection.desired_avatar_slot = projection.expected_avatar_slot;
    projection.expected_avatar_stat = 0u;
    projection.desired_avatar_stat = 5u;
    if (!avatar_emblem_mutation::QueuePreparedMutation(
            user, ENUM_CMDPACKET_DISJOINT_AVATAR, 22, expected, desired,
            prepared_response, projection, CompleteDisjointAvatar,
            DestroyDisjointAvatarCompletion, completion)) {
        delete completion;
        delete prepared_response;
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DISJOINT_AVATAR, 22);
    }
    return 0;
}

// IDA_EA: 0x821857C
// IDA_NAME: _ZNK25Dispatcher_DisJointAvatar18_getJewelTypeIndexEt
// DEMANGLED: Dispatcher_DisJointAvatar::_getJewelTypeIndex(unsigned short)const
int Dispatcher_DisJointAvatar::_getJewelTypeIndex(uint16_t emblem_type) const {
    return getAvatarEmblemTypeIdx(emblem_type);
}

// IDA_EA: 0x8218598
// IDA_NAME: _ZNK25Dispatcher_DisJointAvatar21_selectJewelTypeIndexEPK20stAvatarEmblemInfo_t
// DEMANGLED: Dispatcher_DisJointAvatar::_selectJewelTypeIndex(stAvatarEmblemInfo_t const*)const
int Dispatcher_DisJointAvatar::_selectJewelTypeIndex(
    const stAvatarEmblemInfo_t* emblem) const {
    if (!emblem) {
        return -1;
    }
    int type_count[5] = {0, 0, 0, 0, 0};
    int cumulative[5] = {0, 0, 0, 0, 0};
    int total = 0;
    int cumulative_total = 0;

    for (int slot = 0; slot <= 4; ++slot) {
        const uint16_t type = ReadEmblemType(*emblem, slot);
        if (type != 0 && type != 0xffefu && type != 0xffffu) {
            const int index = _getJewelTypeIndex(type);
            if (index != -1) {
                ++type_count[index];
                ++total;
            }
        }
    }
    if (!total) {
        return -1;
    }
    for (int index = 0; index <= 4; ++index) {
        const int weight = 10000 / total * type_count[index];
        cumulative[index] = weight + cumulative_total;
        cumulative_total += weight;
    }
    const int random = get_rand_int(cumulative_total);
    for (int index = 0; index <= 4; ++index) {
        if (cumulative[index] > random) {
            return index;
        }
    }
    return -1;
}

// IDA_EA: 0x821873C
// IDA_NAME: _ZNK25Dispatcher_DisJointAvatar15_getResultItemsEP5CUserPK5CItemiRSt6vectorISt4pairIiiESaIS7_EE
// DEMANGLED: Dispatcher_DisJointAvatar::_getResultItems(CUser *,CItem const*,int,std::vector<std::pair<int,int>,std::allocator<std::pair<int,int>>> &)const
int Dispatcher_DisJointAvatar::_getResultItems(
    CUser* user,
    const CItem* avatar_item,
    int jewel_type_index,
    std::vector<std::pair<int, int> >& items) const {
    const DisJoint* const disjoint = G_CDataManager()->get_disjoint();
    int result_item_id = 0;
    const int grade = avatar_item->get_grade();

    if (jewel_type_index == -1) {
        result_item_id = disjoint->avatar_parts_disjoint_info[grade]
                                                        [GetItemType(avatar_item)];
    } else {
        int character_job = oldsrv::config::kCharacterJobInvalid;
        for (int job = 0; job < oldsrv::config::kCharacterJobCount; ++job) {
            if (avatar_item->check_job_type(static_cast<char>(job))) {
                character_job = job;
            }
        }
        if (character_job == oldsrv::config::kCharacterJobInvalid) {
            return 22;
        }
        result_item_id = disjoint->avatar_disjoint_info[character_job][grade]
                                                        [jewel_type_index];
    }
    if (!result_item_id) {
        return 22;
    }

    CItem* const result_item = G_CDataManager()->find_item(result_item_id);
    if (!result_item || GetItemType(result_item) != 16) {
        return 22;
    }

    std::vector<stStackableBoosterItemInfo_t> booster_items;
    static_cast<const CStackableItem*>(result_item)
        ->getBoosterItemForCharacter(booster_items,
                                     user->get_charac_job(),
                                     user->get_charac_level());
    for (std::vector<stStackableBoosterItemInfo_t>::const_iterator item =
             booster_items.begin();
         item != booster_items.end();
         ++item) {
        items.push_back(std::make_pair(item->item_index,
                                       static_cast<int>(item->item_count)));
    }
    return 0;
}

// IDA_EA: 0x8218996
// IDA_NAME: _ZN25Dispatcher_DisJointAvatar22SendDisjointAvatarInfoEPK5CItem
// DEMANGLED: Dispatcher_DisJointAvatar::SendDisjointAvatarInfo(CItem const*)
int Dispatcher_DisJointAvatar::SendDisjointAvatarInfo(const CItem* avatar_item) {
    return SendDisjointAvatarStatistic(avatar_item);
}

// IDA_EA: 0x8218A36
// IDA_NAME: _ZN25Dispatcher_DisJointAvatar20SendCreateEmblemInfoERKSt6vectorISt4pairIiiESaIS2_EE
// DEMANGLED: Dispatcher_DisJointAvatar::SendCreateEmblemInfo(std::vector<std::pair<int,int>,std::allocator<std::pair<int,int>>> const&)
int Dispatcher_DisJointAvatar::SendCreateEmblemInfo(
    const std::vector<std::pair<int, int> >& items) {
    return SendCreateEmblemStatistic(items);
}

// IDA_EA: 0x8233D26
// IDA_NAME: _ZN25Dispatcher_DisJointAvatar4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_DisJointAvatar::read(PacketBuf &,MSG_BASE &)
int Dispatcher_DisJointAvatar::read(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

// IDA_EA: 0x8233D30
// IDA_NAME: _ZN25Dispatcher_DisJointAvatar7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_DisJointAvatar::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_DisJointAvatar::process(CUser* user,
                                       MSG_BASE& message,
                                       ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

// IDA_EA: 0x8241860 / 0x8241890
// IDA_NAME: _ZN25Dispatcher_DisJointAvatarD2Ev / _ZN25Dispatcher_DisJointAvatarD0Ev
// DEMANGLED: Dispatcher_DisJointAvatar::~Dispatcher_DisJointAvatar()
Dispatcher_DisJointAvatar::~Dispatcher_DisJointAvatar() {}

// IDA_EA: 0x85968C0
// IDA_NAME: _ZN25Dispatcher_DisJointAvatarC2Ev
// DEMANGLED: Dispatcher_DisJointAvatar::Dispatcher_DisJointAvatar(void)
Dispatcher_DisJointAvatar::Dispatcher_DisJointAvatar()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}
