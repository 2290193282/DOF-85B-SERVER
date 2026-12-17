#include "old_game/dungeon/instance/sending_apc_info_runtime.h"

#include "common/config.h"
#include <climits>
#include <cstdio>
#include <cstring>

#include "old_game/dungeon/instance/tod_layer.h"
#include "old_game/dungeon/tower/tower_of_despair_mgr_runtime.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_guard.h"

namespace {

static_assert(oldsrv::config::kCharacterEquipmentTypeCount == 23 &&
                  oldsrv::config::kEquipmentTypeWeaponAvatar == 10 &&
                  oldsrv::config::kEquipmentTypeWeapon == 11 &&
                  oldsrv::config::kEquipmentTypeSupportWeapon == 23,
              "TOD internal equipment projection must retain current CN slots");

bool APCStringLength(const char* text, std::size_t capacity, int* length) {
    const char* const end = static_cast<const char*>(
        std::memchr(text, 0, capacity));
    if (!end) {
        return false;
    }
    *length = static_cast<int>(end - text);
    return true;
}

}  // namespace


bool tower_of_despair::IsValidAPCProfile(const _APCInfo& info) {
    int name_length = 0;
    int guild_length = 0;
    int creature_length = 0;
    if (info.user_charac_no == 0u || info.user_charac_no > INT_MAX ||
        info.level < oldsrv::config::kCharacterLevelMinimum ||
        info.level > oldsrv::config::kCharacterLevelMaximum ||
        !oldsrv::config::IsPlayableCharacterJob(info.job) ||
        info.grow_type < 0 || info.grow_type > 255 || info.creature_id < 0 ||
        !APCStringLength(info.user_charac_name, sizeof(info.user_charac_name),
                         &name_length) || name_length == 0 ||
        !APCStringLength(info.guild_name, sizeof(info.guild_name),
                         &guild_length) ||
        !APCStringLength(info.creature_name, sizeof(info.creature_name),
                         &creature_length)) {
        return false;
    }
    for (int slot = 0; slot < oldsrv::config::kCharacterEquipmentTypeCount;
         ++slot) {
        if (info.equipment_item_ids[slot] > INT_MAX) return false;
    }
    return true;
}


// IDA_EA: 0x85FE860
// IDA_NAME: _ZN15SendingAPC_InfoC2Ev
// DEMANGLED: SendingAPC_Info::SendingAPC_Info(void)
SendingAPC_Info::SendingAPC_Info() : user_charac_no_(0), packet_() {
    packet_.clear();
    memset(&apc_info_, 0, sizeof(apc_info_));
}

// IDA_EA: 0x85FE8CA
// IDA_NAME: _ZN15SendingAPC_InfoD2Ev
// DEMANGLED: SendingAPC_Info::~SendingAPC_Info()
SendingAPC_Info::~SendingAPC_Info() {}

// IDA_EA: 0x85FE8E0
// IDA_NAME: _ZN15SendingAPC_Info8set_dataERK8_APCInfo
// DEMANGLED: SendingAPC_Info::set_data(_APCInfo const&)
int SendingAPC_Info::set_data(const _APCInfo& info) {
    std::memcpy(&apc_info_, &info, sizeof(apc_info_));
    return 47;
}

// IDA_EA: 0x85FE906
// IDA_NAME: _ZN15SendingAPC_Info12Set_APC_InfoERK9TOD_LayerRK8_APCInfo
// DEMANGLED: SendingAPC_Info::Set_APC_Info(TOD_Layer const&,_APCInfo const&)
int SendingAPC_Info::Set_APC_Info(const TOD_Layer& layer,
                                 const _APCInfo& info) {
    packet_.clear();
    user_charac_no_ = info.user_charac_no;
    int character_length = 0;
    int guild_length = 0;
    int creature_length = 0;
    if (layer.GetLayer() > 100u ||
        (layer.GetLayer() != 0u &&
         !tower_of_despair::IsValidAPCProfile(info)) ||
        info.level < 0 || info.level > 255 ||
        info.job < 0 || info.job > 255 ||
        info.grow_type < 0 || info.grow_type > 255 ||
        !APCStringLength(info.user_charac_name,
                         sizeof(info.user_charac_name), &character_length) ||
        !APCStringLength(info.guild_name,
                         sizeof(info.guild_name), &guild_length) ||
        !APCStringLength(info.creature_name,
                         sizeof(info.creature_name), &creature_length)) {
        return 0;
    }

    // DNF12: ctor 0x84C172 dynamically registers NOTI347 -> 0x84B090.
    // Both layer-zero reset and named-APC branches consume 24 equipment
    // dwords followed by creature string/id and a mandatory trailing byte.
    packet_.put_header(0, ENUM_NOTIPACKET_USER_APC_INFO_TOD);
    packet_.put_byte(layer.GetLayer());
    packet_.put_int(character_length);
    packet_.put_str(info.user_charac_name, character_length);
    packet_.put_byte(info.level);
    packet_.put_byte(info.job);
    packet_.put_byte(info.grow_type);
    packet_.put_int(guild_length);
    packet_.put_str(info.guild_name, guild_length);
    packet_.put_int(info.pvp_grade);
    for (int slot = 0;
         slot < oldsrv::config::kCharacterEquipmentTypeCount; ++slot) {
        packet_.put_int(info.equipment_item_ids[slot]);
    }
    // This server's internal 23 slots already use CN indices 0..22:
    // weapon-avatar=10, weapon=11, magic-stone=22.  The client additionally
    // reads support-weapon=23 (e.g. default selector 0x1164270, knight case).
    // _APCInfo owns no support-weapon field; preserve its 0xC0 ABI and append
    // only that missing final slot instead of shifting the existing slots.
    packet_.put_int(0);
    packet_.put_int(creature_length);
    packet_.put_str(info.creature_name, creature_length);
    packet_.put_int(info.creature_id);
    packet_.put_byte(0);
    if (packet_.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        packet_.finalize(true) == 0 || !packet_.is_finallized() ||
        packet_.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return 0;
    }
    return 47;
}

// IDA_EA: 0x85FEBCA
// IDA_NAME: _ZN15SendingAPC_Info13Send_APC_InfoERK9TOD_LayerP5CUser
// DEMANGLED: SendingAPC_Info::Send_APC_Info(TOD_Layer const&,CUser *)
void SendingAPC_Info::Send_APC_Info(const TOD_Layer& layer, CUser* user) {
    (void)TrySend_APC_Info(layer, user);
}


bool SendingAPC_Info::TrySend_APC_Info(const TOD_Layer& layer, CUser* user) {
    if (!user) {
        return false;
    }

    if (Set_APC_Info(layer, apc_info_) != 47) {
        return false;
    }
    PacketGuard packet(&packet_);
    if (user->Send(packet) <= 0) return false;

    char message[256];
    std::snprintf(
        message, sizeof(message),
        "TOD : setting layer:%d, name:%s, lv:%d, job:%d, grow_type:%d, "
        "guild_name:%s, pvp_grade:%d, creature_name:%s, creature_id:%d",
        layer.GetLayer(), apc_info_.user_charac_name, apc_info_.level,
        apc_info_.job, apc_info_.grow_type, apc_info_.guild_name,
        apc_info_.pvp_grade, apc_info_.creature_name, apc_info_.creature_id);
    TowerOfDespairMgr::SendMessageToCUser(user, message);
    return true;
}


bool SendingAPC_Info::HasValidProfile() const {
    return tower_of_despair::IsValidAPCProfile(apc_info_);
}


// IDA_EA: 0x85FF12C / 0x85FF136
uint32_t SendingAPC_Info::get_user_charac_no() const {
    return user_charac_no_;
}

const char* SendingAPC_Info::get_user_charac_name() const {
    return apc_info_.user_charac_name;
}
