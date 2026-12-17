#include "old_game/progression/skill/item_making_skill.h"

#include "common/config.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/user_history_log_abi.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/etc/item_making_skill_script.h"
#include "old_data/db/skill/item_making_skill_payload.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/PacketHeader.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "common/manager/mt_rand.h"

#include <cstring>
#include <ctime>
#include <climits>
#include <new>


namespace {

bool IsFinalizedItemMakingPacket(const PacketBuf* packet) {
    return packet && packet->is_finallized() &&
           packet->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

PreparedItemMakingSkillPoint::PreparedItemMakingSkillPoint()
    : owner(0), skill_owner(0), notification(0), expected_account_id(0),
      expected_character_number(0), expected_unique_id(0),
      expected_user_state(0), expected_character_level(0), type(0), reason(0),
      random_sample(0), initial_point(0), final_point(0), gained_point(0),
      should_alter(false), prepared(false), committed(false), published(false) {}

PreparedItemMakingSkillPoint::~PreparedItemMakingSkillPoint() {
    delete notification;
    notification = 0;
}

void PreparedItemMakingSkillPoint::Reset() {
    delete notification;
    notification = 0;
    owner = 0;
    skill_owner = 0;
    expected_account_id = 0;
    expected_character_number = 0;
    expected_unique_id = 0;
    expected_user_state = 0;
    expected_character_level = 0;
    type = 0;
    reason = 0;
    random_sample = 0;
    initial_point = 0;
    final_point = 0;
    gained_point = 0;
    should_alter = false;
    prepared = false;
    committed = false;
    published = false;
}

// IDA_EA: 0x8545108
// IDA_NAME: _ZN16CItemMakingSkillC2Ev
// DEMANGLED: CItemMakingSkill::CItemMakingSkill(void)
CItemMakingSkill::CItemMakingSkill() {
    const unsigned long seed_value =
        static_cast<unsigned long>(std::time(0));
    random_ = new CMTRand(seed_value);
}

// IDA_EA: 0x8545192
// IDA_NAME: _ZN16CItemMakingSkillD2Ev
// DEMANGLED: CItemMakingSkill::~CItemMakingSkill()
// IDA_EA: 0x85451E4
// IDA_NAME: _ZN16CItemMakingSkillD0Ev
// DEMANGLED: CItemMakingSkill::~CItemMakingSkill()
CItemMakingSkill::~CItemMakingSkill() {
    if (random_) {
        delete random_;
    }
    random_ = 0;
}

// IDA_EA: 0x8545202
// IDA_NAME: _ZN16CItemMakingSkill8loadDataEP5CUserPc
// DEMANGLED: CItemMakingSkill::loadData(CUser *,char *)
bool CItemMakingSkill::loadData(CUser* user, char* data) {
    (void)user;
    _reset();
    const SIG_ITEM_MAKING_SKILL* payload =
        reinterpret_cast<const SIG_ITEM_MAKING_SKILL*>(data);
    const int16_t loaded[11] = {
        payload->weapon,
        payload->cloth,
        payload->leather,
        payload->light_armor,
        payload->heavy_armor,
        payload->plate,
        payload->amulet,
        payload->wrist,
        payload->ring,
        payload->support,
        payload->magic_stone,
    };
    for (int index = 0; index <= 10; ++index) {
        item_making_skill_[index] =
            loaded[index] <= 999 ? loaded[index] : 1000;
    }
    return 1;
}

// IDA_EA: 0x8545276
// IDA_NAME: _ZN16CItemMakingSkill9_saveDataEP5CUser
// DEMANGLED: CItemMakingSkill::_saveData(CUser *)
int CItemMakingSkill::_saveData(CUser* user) {
    Stream* stream =
        GlobalData::stream_pool()->Acquire("ItemMakingSkill.cpp", 51);
    CStreamGuard guard(stream, true);
    guard << 622;
    guard << user->GetUID();
    SIG_ITEM_MAKING_SKILL* payload =
        guard.GetInBuffer<SIG_ITEM_MAKING_SKILL>();
    std::memset(payload, 0, sizeof(*payload));
    payload->charac_no = static_cast<uint32_t>(user->get_charac_no(-1));
    payload->weapon = item_making_skill_[0];
    payload->cloth = item_making_skill_[1];
    payload->leather = item_making_skill_[2];
    payload->light_armor = item_making_skill_[3];
    payload->heavy_armor = item_making_skill_[4];
    payload->plate = item_making_skill_[5];
    payload->amulet = item_making_skill_[6];
    payload->wrist = item_making_skill_[7];
    payload->ring = item_making_skill_[8];
    payload->support = item_making_skill_[9];
    payload->magic_stone = item_making_skill_[10];
    GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q, guard);
    return 1;
}

// IDA_EA: 0x85453BA
// IDA_NAME: _ZN16CItemMakingSkill6_resetEv
// DEMANGLED: CItemMakingSkill::_reset(void)
int CItemMakingSkill::_reset() {
    return reinterpret_cast<int>(
        std::memset(item_making_skill_, 0, sizeof(item_making_skill_)));
}

// IDA_EA: 0x85453E0
// IDA_NAME: _ZN16CItemMakingSkill24GainItemMakingSkillPointEPK14CStackableItemP5CUser
// DEMANGLED: CItemMakingSkill::GainItemMakingSkillPoint(CStackableItem const*,CUser *)
void CItemMakingSkill::GainItemMakingSkillPoint(
    const CStackableItem* item,
    CUser* user) {
    PreparedItemMakingSkillPoint plan;
    if (!PrepareItemMakingSkillPoint(item, user, plan) ||
        !VerifyItemMakingSkillPoint(user, plan) ||
        !CommitItemMakingSkillPoint(user, plan)) {
        return;
    }
    static_cast<void>(PublishItemMakingSkillPoint(user, plan));
}

bool CItemMakingSkill::PrepareItemMakingSkillPoint(
    const CStackableItem* item,
    CUser* user,
    PreparedItemMakingSkillPoint& plan) {
    plan.Reset();
    if (!item || !user || !user->getCurCharacR() || !random_ ||
        !G_CDataManager()) {
        return false;
    }

    const ENUM_ITEM_MAKING_TYPE type =
        static_cast<ENUM_ITEM_MAKING_TYPE>(item->GetUpSkillType());
    const int type_index = static_cast<int>(type);
    if (type_index < 0 || type_index > 10) {
        return false;
    }
    const int need_level = item->GetNeedLevel();
    stItemMakingSkill* script = G_CDataManager()->GetItemMakingSkill();
    if (!script || script->itemmaking_exp_max <= 0 ||
        script->itemmaking_exp_min < 0 ||
        script->itemmaking_exp_min >
            INT_MAX - (script->itemmaking_exp_max - 1) ||
        script->itemmaking_level_limit < 0 ||
        script->exp_limits.empty()) {
        return false;
    }

    int previous_point_limit = -1;
    int previous_level_limit = 0;
    for (unsigned int index = 0; index < script->exp_limits.size(); ++index) {
        const std::pair<int, int>& limit = script->exp_limits[index];
        if (limit.first < 0 || limit.first > 1000 ||
            limit.second <= 0 ||
            limit.second > oldsrv::config::kCharacterLevelMaximum ||
            limit.first < previous_point_limit ||
            limit.second < previous_level_limit) {
            return false;
        }
        previous_point_limit = limit.first;
        previous_level_limit = limit.second;
    }

    const int16_t initial_point = item_making_skill_[type_index];
    const int maximum_gain =
        script->itemmaking_exp_min + (script->itemmaking_exp_max - 1);
    if (maximum_gain > SHRT_MAX ||
        maximum_gain > INT_MAX - static_cast<int>(initial_point)) {
        return false;
    }

    plan.notification = new (std::nothrow) PacketBuf;
    if (!plan.notification) {
        return false;
    }
    PacketGuard packet(plan.notification);
    if (!packet.get() || packet.clear() == 0) {
        plan.Reset();
        return false;
    }

    const int skill_level = GetItemMakingSkillLevel(item, user);
    // This is the only RNG decision in the plan.  Every script/bounds check
    // and the only fallible allocation/clear step completed above it.
    const uint32_t random_sample =
        static_cast<uint32_t>(random_->randInt());
    int gain = static_cast<int>(
                   random_sample %
                   static_cast<uint32_t>(script->itemmaking_exp_max)) +
               script->itemmaking_exp_min;
    int reason = 0;

    if (static_cast<int64_t>(skill_level) -
            static_cast<int64_t>(need_level) >=
        static_cast<int64_t>(script->itemmaking_level_limit)) {
        reason = 13;
        gain = 0;
    }

    if (user->get_charac_level() ==
        oldsrv::config::kCharacterLevelMaximum) {
        if (item_making_skill_[type_index] >=
            script->exp_limits.back().first) {
            reason = 22;
            gain = 0;
        }
    } else {
        for (unsigned int index = 0;
             index < script->exp_limits.size();
             ++index) {
            const std::pair<int, int>& limit = script->exp_limits[index];
            if (user->get_charac_level() < limit.second &&
                item_making_skill_[type_index] >= limit.first) {
                reason = 22;
                gain = 0;
                break;
            }
        }
    }

    if (item_making_skill_[type_index] > 999) {
        reason = 95;
        gain = 0;
    }

    int final_point = initial_point;
    const bool should_alter =
        gain > 0 && script->itemmaking_exp_max >= gain &&
        script->exp_limits.back().first >= gain;
    if (should_alter) {
        final_point += gain;
        if (user->get_charac_level() ==
            oldsrv::config::kCharacterLevelMaximum) {
            if (final_point > script->exp_limits.back().first) {
                final_point = script->exp_limits.back().first;
            }
        } else {
            for (unsigned int index = 0;
                 index < script->exp_limits.size();
                 ++index) {
                const std::pair<int, int>& limit = script->exp_limits[index];
                if (user->get_charac_level() < limit.second &&
                    final_point > limit.first) {
                    final_point = limit.first;
                }
            }
        }
        if (final_point > 1000) {
            final_point = 1000;
        }
    }
    if (packet.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_GAIN_ITEM_MAKING_SKILL_POINT) != 1 ||
        packet.put_byte(reason) != 1 ||
        packet.put_byte(type_index) != 1 ||
        packet.put_short(final_point - initial_point) != 1 ||
        packet.finalize(true) == 0 ||
        !IsFinalizedItemMakingPacket(packet.get())) {
        plan.Reset();
        return false;
    }

    plan.owner = user;
    plan.skill_owner = this;
    plan.expected_account_id = user->get_acc_id();
    plan.expected_character_number = user->getCurCharacNo();
    plan.expected_unique_id = user->get_unique_id();
    plan.expected_user_state = user->get_state();
    plan.expected_character_level = user->get_charac_level();
    plan.type = type_index;
    plan.reason = reason;
    plan.random_sample = random_sample;
    plan.initial_point = initial_point;
    plan.final_point = static_cast<int16_t>(final_point);
    plan.gained_point = static_cast<int16_t>(final_point - initial_point);
    plan.should_alter = should_alter;
    plan.prepared = true;
    return true;
}

bool CItemMakingSkill::VerifyItemMakingSkillPoint(
    CUser* user,
    const PreparedItemMakingSkillPoint& plan) const {
    return plan.prepared && !plan.committed && !plan.published &&
           plan.owner == user &&
           plan.skill_owner == this && user &&
           user->getCurCharacR() &&
           user->get_acc_id() == plan.expected_account_id &&
           user->getCurCharacNo() == plan.expected_character_number &&
           user->get_unique_id() == plan.expected_unique_id &&
           user->get_state() == plan.expected_user_state &&
           user->get_charac_level() == plan.expected_character_level &&
           plan.type >= 0 && plan.type <= 10 &&
           item_making_skill_[plan.type] == plan.initial_point &&
           IsFinalizedItemMakingPacket(plan.notification);
}

bool CItemMakingSkill::CommitItemMakingSkillPoint(
    CUser* user,
    PreparedItemMakingSkillPoint& plan) {
    if (!VerifyItemMakingSkillPoint(user, plan)) {
        return false;
    }
    item_making_skill_[plan.type] = plan.final_point;
    if (plan.should_alter) {
        alter();
    }
    plan.committed = true;
    return true;
}

bool CItemMakingSkill::PublishItemMakingSkillPoint(
    CUser* user,
    PreparedItemMakingSkillPoint& plan) const {
    if (!plan.prepared || !plan.committed || plan.published ||
        plan.owner != user ||
        plan.skill_owner != this || !user ||
        plan.type < 0 || plan.type > 10 ||
        item_making_skill_[plan.type] != plan.final_point ||
        !IsFinalizedItemMakingPacket(plan.notification)) {
        return false;
    }
    PacketGuard packet(plan.notification);
    const bool sent = user->Send(packet) != 0;
    CUser_history_log(user)->ItemMakingSkillAdd(
        static_cast<ENUM_ITEM_MAKING_TYPE>(plan.type),
        plan.reason,
        plan.gained_point,
        plan.final_point);
    plan.published = true;
    return sent;
}

// IDA_EA: 0x854571C
// IDA_NAME: _ZN16CItemMakingSkill12UpSkillLevelE21ENUM_ITEM_MAKING_TYPEiP5CUser
// DEMANGLED: CItemMakingSkill::UpSkillLevel(ENUM_ITEM_MAKING_TYPE,int,CUser *)
void CItemMakingSkill::UpSkillLevel(ENUM_ITEM_MAKING_TYPE type,
                                    int point,
                                    CUser* user) {
    stItemMakingSkill* script = G_CDataManager()->GetItemMakingSkill();
    const int type_index = static_cast<int>(type);
    if (type_index > 10 || script->exp_limits.empty()) {
        return;
    }
    if (point <= 0 || script->itemmaking_exp_max < point ||
        script->exp_limits.back().first < point) {
        return;
    }

    item_making_skill_[type_index] = static_cast<int16_t>(
        item_making_skill_[type_index] + point);
    if (user->get_charac_level() ==
        oldsrv::config::kCharacterLevelMaximum) {
        if (item_making_skill_[type_index] >
            script->exp_limits.back().first) {
            cMyTrace trace(__PRETTY_FUNCTION__, 181, 0);
            trace("CHARACTER_LEVEL_CURRENT_MAX :item_making_skill_[%d] = %d",
                  type_index,
                  item_making_skill_[type_index]);
            item_making_skill_[type_index] = static_cast<int16_t>(
                script->exp_limits.back().first);
        }
    } else {
        for (unsigned int index = 0;
             index < script->exp_limits.size();
             ++index) {
            const std::pair<int, int>& limit = script->exp_limits[index];
            if (user->get_charac_level() < limit.second &&
                item_making_skill_[type_index] > limit.first) {
                cMyTrace trace(__PRETTY_FUNCTION__, 197, 0);
                trace("NO CHARACTER_LEVEL_CURRENT_MAX : item_making_skill_[%d] = %d",
                      type_index,
                      item_making_skill_[type_index]);
                item_making_skill_[type_index] =
                    static_cast<int16_t>(limit.first);
            }
        }
    }

    if (item_making_skill_[type_index] > 1000) {
        cMyTrace trace(__PRETTY_FUNCTION__, 206, 0);
        trace("ITEM_MAKING_SKILL_LEVEL_LIMIT : item_making_skill_[%d] = %d",
              type_index,
              item_making_skill_[type_index]);
        item_making_skill_[type_index] = 1000;
    }
    alter();
}

// IDA_EA: 0x8545A62
// IDA_NAME: _ZNK16CItemMakingSkill24Send_ItemMakingSkillListEP5CUser
// DEMANGLED: CItemMakingSkill::Send_ItemMakingSkillList(CUser *)const
int CItemMakingSkill::Send_ItemMakingSkillList(CUser* user) const {
    PacketGuard packet;
    packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                      ENUM_NOTIPACKET_TOTAL_ITEM_MAKING_SKILL_POINT);
    packet.put_byte(11);
    for (int index = 0; index <= 10; ++index) {
        packet.put_byte(index);
        packet.put_short(item_making_skill_[index]);
    }
    packet.finalize(true);
    user->Send(packet);
    return 1;
}

// IDA_EA: 0x8545B42
// IDA_NAME: _ZNK16CItemMakingSkill7getDataEPc
// DEMANGLED: CItemMakingSkill::getData(char *)const
void CItemMakingSkill::getData(char* data) const {
    SIG_ITEM_MAKING_SKILL* payload =
        reinterpret_cast<SIG_ITEM_MAKING_SKILL*>(data);
    payload->weapon = item_making_skill_[0];
    payload->cloth = item_making_skill_[1];
    payload->leather = item_making_skill_[2];
    payload->light_armor = item_making_skill_[3];
    payload->heavy_armor = item_making_skill_[4];
    payload->plate = item_making_skill_[5];
    payload->amulet = item_making_skill_[6];
    payload->wrist = item_making_skill_[7];
    payload->ring = item_making_skill_[8];
    payload->support = item_making_skill_[9];
    payload->magic_stone = item_making_skill_[10];
}

// IDA_EA: 0x8545B7E
// IDA_NAME: _ZN16CItemMakingSkill13GetPrevExpGapEi
// DEMANGLED: CItemMakingSkill::GetPrevExpGap(int)
int CItemMakingSkill::GetPrevExpGap(int level) {
    stItemMakingSkill* script = G_CDataManager()->GetItemMakingSkill();
    if (script->exp_limits.size() <=
            static_cast<unsigned int>(level - 1) ||
        level == 1) {
        return 0;
    }
    return script->exp_limits[level - 1].first -
           script->exp_limits[level - 2].first;
}

// IDA_EA: 0x8545C0C
// IDA_NAME: _ZNK16CItemMakingSkill13GetSkillLevelE21ENUM_ITEM_MAKING_TYPEP5CUser
// DEMANGLED: CItemMakingSkill::GetSkillLevel(ENUM_ITEM_MAKING_TYPE,CUser *)const
int CItemMakingSkill::GetSkillLevel(ENUM_ITEM_MAKING_TYPE type,
                                    CUser* user) const {
    stItemMakingSkill* script = G_CDataManager()->GetItemMakingSkill();
    const int type_index = static_cast<int>(type);
    int point_level = 0;
    for (; static_cast<unsigned int>(point_level) <
           script->exp_limits.size();
         ++point_level) {
        if (item_making_skill_[type_index] <
            script->exp_limits[point_level].first) {
            break;
        }
    }

    int character_level = 0;
    for (; static_cast<unsigned int>(character_level) <
           script->exp_limits.size();
         ++character_level) {
        if (user->get_charac_level() <
            script->exp_limits[character_level].second) {
            break;
        }
    }
    return point_level > character_level ? character_level : point_level;
}

// IDA_EA: 0x8545CF4
// IDA_NAME: _ZN16CItemMakingSkill23GetItemMakingSkillLevelEPK14CStackableItemP5CUser
// DEMANGLED: CItemMakingSkill::GetItemMakingSkillLevel(CStackableItem const*,CUser *)
int CItemMakingSkill::GetItemMakingSkillLevel(const CStackableItem* item,
                                              CUser* user) {
    return GetSkillLevel(
        static_cast<ENUM_ITEM_MAKING_TYPE>(item->GetUpSkillType()), user);
}

// IDA_EA: 0x8545D24
// IDA_NAME: _ZN16CItemMakingSkill23SetItemMakingSkillPointEiiP5CUser
// DEMANGLED: CItemMakingSkill::SetItemMakingSkillPoint(int,int,CUser *)
int CItemMakingSkill::SetItemMakingSkillPoint(int type,
                                              int point,
                                              CUser* user) {
    stItemMakingSkill* script = G_CDataManager()->GetItemMakingSkill();
    if (type > 10) {
        return static_cast<int>(reinterpret_cast<intptr_t>(script));
    }
    if (script->exp_limits.empty()) {
        return 1;
    }
    if (point <= 0 || point > 1000 ||
        script->exp_limits.back().first < point) {
        return 1;
    }

    item_making_skill_[type] = static_cast<int16_t>(point);
    if (user->get_charac_level() ==
        oldsrv::config::kCharacterLevelMaximum) {
        if (item_making_skill_[type] > script->exp_limits.back().first) {
            item_making_skill_[type] =
                static_cast<int16_t>(script->exp_limits.back().first);
        }
    } else {
        for (unsigned int index = 0;
             index < script->exp_limits.size();
             ++index) {
            const std::pair<int, int>& limit = script->exp_limits[index];
            if (user->get_charac_level() < limit.second &&
                item_making_skill_[type] > limit.first) {
                item_making_skill_[type] = static_cast<int16_t>(limit.first);
                break;
            }
        }
    }
    if (item_making_skill_[type] > 1000) {
        item_making_skill_[type] = 1000;
    }
    alter();
    return Send_ItemMakingSkillList(user);
}
