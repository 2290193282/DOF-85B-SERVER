#include "old_game/player/core/packet_dispatcher_upgrade_guild_cargo.h"

#include "common/manager/global_tools.h"
#include "infra/log/format/trace.h"
#include "old_data/Login/packet_dispatch/guild_cargo_client_protocol.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/etc/guild_parameter_script.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"

namespace {

const char kUpgradeGuildCargoDispatch[] =
    "virtual int Dispatcher_UpgradeGuildCargo::dispatch_sig(CUser*, PacketBuf&)";
const int kGuildCargoMaterialItemId = 3261;

}  // namespace

// IDA_EA: 0x822BFEA
// IDA_NAME: _ZN32Packet_Guild_Guild_Cargo_UpgradeC2Ev
// DEMANGLED: Packet_Guild_Guild_Cargo_Upgrade::Packet_Guild_Guild_Cargo_Upgrade(void)
Packet_Guild_Guild_Cargo_Upgrade::Packet_Guild_Guild_Cargo_Upgrade()
    : PacketHeader(0x0713u, 0x001eu),
      charac_guildkey(0),
      charac_no(0),
      old_capacity(0),
      new_capacity(0),
      guild_fund_cost(0) {}

// IDA_EA: 0x8596E54
// IDA_NAME: _ZN28Dispatcher_UpgradeGuildCargoC2Ev
// DEMANGLED: Dispatcher_UpgradeGuildCargo::Dispatcher_UpgradeGuildCargo(void)
Dispatcher_UpgradeGuildCargo::Dispatcher_UpgradeGuildCargo()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}

// IDA_EA: 0x8240D68
// IDA_NAME: _ZN28Dispatcher_UpgradeGuildCargoD2Ev
// IDA_EA: 0x8240D98
// IDA_NAME: _ZN28Dispatcher_UpgradeGuildCargoD0Ev
// DEMANGLED: Dispatcher_UpgradeGuildCargo::~Dispatcher_UpgradeGuildCargo()
Dispatcher_UpgradeGuildCargo::~Dispatcher_UpgradeGuildCargo() {}

// IDA_EA: 0x8222958
// IDA_NAME: _ZN28Dispatcher_UpgradeGuildCargo12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: Dispatcher_UpgradeGuildCargo::dispatch_sig(CUser *,PacketBuf &)
int Dispatcher_UpgradeGuildCargo::dispatch_sig(CUser* user, PacketBuf& packet) {
    if (!user) {
        return 0;
    }
    // The target CMD265 writer is still unresolved.  The retained official
    // request is empty, so reject every non-empty candidate before any guild,
    // inventory or cost lookup; an unproved tail must never authorize the
    // multi-leg upgrade transaction.
    if (!guild_cargo_client_protocol::ReadEmptyRequest(packet)) {
        cMyTrace trace(kUpgradeGuildCargoDispatch, __LINE__, 0);
        trace("rejected unproved guild cargo upgrade request body");
        return 0;
    }
    if (user->get_state() != 3 || !user->getCurCharacR()) {
        return LineFunc(56444, kUpgradeGuildCargoDispatch, 0, 0);
    }
    if (!user->get_charac_guildkey()) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_UPGRADE_GUILD_CARGO, 100);
        return 0;
    }
    if (!user->IsExistGuildAgit()) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_UPGRADE_GUILD_CARGO, 181);
        return 0;
    }
    if (!user->IsGuildMaster()) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_UPGRADE_GUILD_CARGO, 36);
        return 0;
    }

    const int capacity = user->GetGuildCargoCapacity();
    STGuildStorageUpgradeInfo* const upgrade =
        G_CDataManager()->GetGuildParameterScriptForBuild()
            ->getGuildCargoUpradeInfo(capacity);
    if (!upgrade) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_UPGRADE_GUILD_CARGO, 1);
        return 0;
    }

    const int required_fund_value = upgrade->values[1];
    const int required_power_value = upgrade->values[2];
    const int required_material_count = upgrade->values[3];
    const int capacity_increase = upgrade->values[4];
    if (required_fund_value < 0 || required_power_value < 0 ||
        required_material_count < 0 || capacity_increase <= 0 ||
        capacity < 0 || capacity > 120 - capacity_increase) {
        return LineFunc(56444, kUpgradeGuildCargoDispatch, 0, 0);
    }
    const uint32_t required_fund =
        static_cast<uint32_t>(required_fund_value);
    const uint32_t required_power =
        static_cast<uint32_t>(required_power_value);
    if (required_power > static_cast<uint32_t>(user->GetGuildPowerWarPoint())) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_UPGRADE_GUILD_CARGO, 179);
        return 0;
    }

    Inven_Item material;
    const int material_slot = user->getCurCharacInvenR()->GetInvenData(
        kGuildCargoMaterialItemId, material);
    if (required_material_count &&
        (material_slot == -1 || material.add_info_ < required_material_count)) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_UPGRADE_GUILD_CARGO, 185);
        return 0;
    }
    if (required_fund > user->GetGuildDBInfo()->guild_fund) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_UPGRADE_GUILD_CARGO, 186);
        return 0;
    }

    // The retained 0x713 request has no operation correlation and the return
    // carries no compensating transaction identity.  Until the official
    // guild-service durable prepare/ack/rollback contract is recovered, do
    // not delete materials, deduct war points, or mutate guild funds.
    cMyTrace trace(kUpgradeGuildCargoDispatch, __LINE__, 0);
    trace("blocked unsafe guild cargo upgrade transaction: acc=%d charac=%d guild=%d capacity=%d",
          user->get_acc_id(), user->getCurCharacNo(),
          user->get_charac_guildkey(), capacity);
    return 0;
}

// IDA_EA: 0x8233FE2
// IDA_NAME: _ZN28Dispatcher_UpgradeGuildCargo4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_UpgradeGuildCargo::read(PacketBuf &,MSG_BASE &)
int Dispatcher_UpgradeGuildCargo::read(PacketBuf& packet, MSG_BASE& message) {
    (void)message;
    return guild_cargo_client_protocol::ReadEmptyRequest(packet) ? 0 : -1;
}

// IDA_EA: 0x8233FEC
// IDA_NAME: _ZN28Dispatcher_UpgradeGuildCargo7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_UpgradeGuildCargo::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_UpgradeGuildCargo::process(CUser* user,
                                          MSG_BASE& message,
                                          ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}
