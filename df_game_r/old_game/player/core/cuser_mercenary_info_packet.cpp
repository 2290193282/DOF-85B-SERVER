#include "old_game/player/core/cuser.h"

#include "common/manager/global_data.h"
#include "infra/network/packet/packet_guard.h"
#include "common/manager/system_time.h"
#include "old_game/player/core/mercenary_packet_protocol.h"

// IDA_EA: 0x868E704
// IDA_NAME: _ZN5CUser22SetMercenaryInfoPacketER11PacketGuard
// DEMANGLED: CUser::SetMercenaryInfoPacket(PacketGuard &)
bool CUser::SetMercenaryInfoPacket(PacketGuard& packet) {
    if (CalcurateManageLevel()) {
        SendManageLevelUpNoti();
    }

    mercenary_packet_protocol::MercenaryInfoSuccessBody body;
    body.manage_level = static_cast<uint8_t>(GetManageLevel());
    body.manage_point = static_cast<int32_t>(GetManagePoint());
    body.entries.reserve(mercenary_info_.mercenaries_.size());

    for (std::vector<CHARAC_LOAD_MERCENARY>::size_type index = 0;
         index < mercenary_info_.mercenaries_.size(); ++index) {
        CHARAC_LOAD_MERCENARY& mercenary = mercenary_info_.mercenaries_[index];
        const int remaining_time = static_cast<int>(mercenary.end_time) -
                                   GlobalData::s_systemTime_.getCurSec();

        mercenary_packet_protocol::MercenaryInfoEntry entry;
        entry.charac_no = mercenary.charac_no;
        size_t name_length = 0u;
        while (name_length < sizeof(mercenary.name) &&
               mercenary.name[name_length] != '\0') {
            ++name_length;
        }
        entry.name_cp936.assign(mercenary.name, name_length);

        if (remaining_time <= 0) {
            entry.state = mercenary.competition_area == 0xffu ? 0u : 2u;
        } else {
            entry.state = 1u;
        }
        entry.remaining_seconds = static_cast<int32_t>(remaining_time);
        entry.competition_area = mercenary.competition_area;
        entry.competition_period = mercenary.competition_period;
        entry.avatar_bonus_index = mercenary.avatar_bonus_index;
        body.entries.push_back(entry);
    }

    return mercenary_packet_protocol::AppendInfoSuccessBody(packet, body);
}
