#include "old_game/player/core/cuser.h"
#include "db_max_level_exp_gage.h"

#include <cstddef>
#include <cstring>

#include "old_game/activity/reward/event_manager_abi.h"
#include "common/manager/global_data.h"
#include "infra/log/format/trace.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/dungeon/champion_break/champion_break_runtime.h"
#include "old_game/player/session/client_basic_notification_protocol.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

namespace {

static_assert(offsetof(PvpResultType, values) +
                      22u * sizeof(PvpResultType::values[0]) ==
                  0x58u,
              "SendNotiPacket PVP exp field offset must stay at +0x58");

}  // namespace

// IDA_EA: 0x867BA5C
// IDA_NAME: _ZN5CUser14SendNotiPacketENS_11eSendTargetE15ENUM_NOTIPACKETi
// DEMANGLED: CUser::SendNotiPacket(
//             CUser::eSendTarget,ENUM_NOTIPACKET,int)


int CUser::SendNotiPacket(eSendTarget target, ENUM_NOTIPACKET packet_type, int value) {
  PacketGuard packet;
  packet.put_header(0, packet_type);
  bool consume_exp_bonus = false;
  bool consume_weekend_bonus = false;
  int hunter_exp_bonus = 0;

  if (packet_type == ENUM_NOTIPACKET_USERINFO) {
    packet.put_byte(value);
    packet.put_short(1);
    make_basic_info(packet, static_cast<char>(value));
  } else if (packet_type == ENUM_NOTIPACKET_EXP) {
    packet.put_byte(get_charac_level());
    packet.put_int(get_charac_exp());
    packet.put_int(get_charac_party_bonus_exp());
    packet.put_int(get_charac_member_bonus_exp());

    const SkillSlot* const skill_slot = getCurCharacSkillR();
    packet.put_short(skill_slot->get_remain_sp_at_index(ENUM_SKILL_TREE_0));
    packet.put_short(skill_slot->get_remain_sp_at_index(ENUM_SKILL_TREE_1));
    packet.put_short(skill_slot->get_remain_sfp_at_index(ENUM_SKILL_TREE_SFP_0));
    packet.put_short(skill_slot->get_remain_sfp_at_index(ENUM_SKILL_TREE_SFP_1));

    packet.put_int(getPVPResultR()->values[22]);
    packet.put_int(get_charac_fatigue_buf_bonus_exp());

    // CLIENT_IDA_EVIDENCE: target NOTI37 inserts an enum-like u8 between
    // the first and second legacy bonus fields.  No authoritative server
    // producer is restored, so keep the extension disabled.
    packet.put_byte(0);

    packet.put_int(get_charac_seria_buf_bonus_exp());

    // CN B50560 renders this slot with DSTR80005 (Growth Contract).
    // The old TW sender's weekend/premium labels do not match this client.
    packet.put_int(getPremiumBonusExp());

    CEventBase* const weekend_event = GlobalData::s_event_manager->GetRepeatEvent(87);
    if (weekend_event->IsEventing(0)) {
      packet.put_int(getWeekendBonusExp());
      consume_weekend_bonus = true;
    } else {
      packet.put_int(0);
    }

    // Next is the dedicated fatigue-burning slot (DSTR80007). The
    // existing fatigue owner is already represented in its earlier slot;
    // do not duplicate it or accidentally label growth as fatigue.
    packet.put_int(0);

    // Preserve the two remaining 0828 bonus slots in their original
    // order: an unowned legacy category followed by Hunter EXP.
    packet.put_int(0);
    // CN NOTI37 @0x00B50821 calls 8FDAD0 between that legacy category
    // and Hunter EXP. It reads an independent max-level EXP gage u32.
    // Ordinary cumulative EXP must never be projected into this slot.
    packet.put_int(max_level_exp_gage::Progress(this));
    hunter_exp_bonus = champion_break::PeekHunterExpBonus(this);
    packet.put_int(hunter_exp_bonus);
    consume_exp_bonus = true;

    // Target NOTI37 ends with one further u32 extension.  The client
    // reads it but no server-side semantic owner is proven yet.
    packet.put_int(0);
  } else {
    LogManager::logFormat(1,
                          "user.cpp",
                          "bool CUser::SendNotiPacket(CUser::eSendTarget, "
                          "ENUM_NOTIPACKET, int)",
                          0x76D1,
                          "User %s - NotifyID = %d",
                          getCurCharacName(),
                          static_cast<int>(packet_type));
    return 0;
  }

  packet.finalize(true);
  if (!packet.is_finallized() || packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
    return 0;
  }
  if (consume_exp_bonus) {
    if (!champion_break::CommitHunterExpBonus(this, hunter_exp_bonus)) {
      return 0;
    }
    if (consume_weekend_bonus) {
      resetWeekendBonusExp();
    }
    resetPremiumBonusExp();
  }
  SendPacket(target, packet);
  return 1;
}


// IDA_EA: 0x86886CE
// IDA_NAME: _ZN5CUser21SendNotiPacketMessageEPKc17ENUM_MESSAGE_TYPE
// DEMANGLED: CUser::SendNotiPacketMessage(char const*,ENUM_MESSAGE_TYPE)
void CUser::SendNotiPacketMessage(const char* text, ENUM_MESSAGE_TYPE type) {
    const int message_type = static_cast<int>(type);
    if (!text || message_type < 0 || message_type > 56) {
        return;
    }
    PacketGuard packet;
    const size_t text_length = std::strlen(text);
    if (client_basic_notification_protocol::BuildMessageNotification(
            *packet.get(),
            static_cast<uint8_t>(message_type),
            0u,
            0u,
            text,
            text_length)) {
        Send(packet);
    }
}
