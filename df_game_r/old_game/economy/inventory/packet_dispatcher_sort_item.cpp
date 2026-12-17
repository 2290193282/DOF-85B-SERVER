#include "old_game/economy/inventory/packet_dispatcher_sort_item.h"

#include "common/manager/global_tools.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item_command_protocol.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/dispatcher/packet_dispatcher_msg_template.tpp"
#include "infra/network/packet/packet_guard.h"

namespace {

const char kSortItemReadSignature[] =
    "virtual int DisPatcher_SortItem::read(PacketBuf&, MSG_BASE&)";
const char kSortItemCheckSignature[] =
    "int DisPatcher_SortItem::check_error(CUser*, MSG_BASE&)";

}  // namespace

// The state-3 specialization is this derived object's sole template/vtable
// provider.  It intentionally remains outside PacketDispatcher's unfinished
// 606-slot root construction table.
// IDA_EA: 0x825819C
// IDA_NAME: _ZN17IPacketDispatcherI13MSG_SORT_ITEM17stOnSortItemParamL8ch_state3EE17dispatch_templateEP5CUserR9PacketBuf
// IDA_EA: 0x82582EC
// IDA_NAME: _ZN17IPacketDispatcherI13MSG_SORT_ITEM17stOnSortItemParamL8ch_state3EE12dispatch_sigEP5CUserR9PacketBuf
// IDA_EA: 0x82582F6
// IDA_NAME: _ZN17IPacketDispatcherI13MSG_SORT_ITEM17stOnSortItemParamL8ch_state3EE11check_stateEP5CUserR9PacketBuf
// IDA_EA: 0x825AD00
// IDA_NAME: _ZN17IPacketDispatcherI13MSG_SORT_ITEM17stOnSortItemParamL8ch_state3EE4sendEP5CUserR9ParamBase
// IDA_EA: 0x82368D0 / 0x8236900
// IDA_NAME: _ZN17IPacketDispatcherI13MSG_SORT_ITEM17stOnSortItemParamL8ch_state3EED2Ev /
//           _ZN17IPacketDispatcherI13MSG_SORT_ITEM17stOnSortItemParamL8ch_state3EED0Ev
// IDA_EA: 0x85981D2
// IDA_NAME: _ZN17IPacketDispatcherI13MSG_SORT_ITEM17stOnSortItemParamL8ch_state3EEC2Ev
template class IPacketDispatcher<MSG_SORT_ITEM,
                                 stOnSortItemParam,
                                 static_cast<ch_state>(3)>;

// IDA_EA: 0x8230E80
// IDA_NAME: _ZN17stOnSortItemParamC2Ev
// DEMANGLED: stOnSortItemParam::stOnSortItemParam(void)
stOnSortItemParam::stOnSortItemParam()
    : ParamBase(), sort_type(0), result(0) {}

// IDA_EA: 0x8247DF2
// IDA_NAME: _ZN17stOnSortItemParamD2Ev
// DEMANGLED: stOnSortItemParam::~stOnSortItemParam()
// IDA_EA: 0x8247E22
// IDA_NAME: _ZN17stOnSortItemParamD0Ev
// DEMANGLED: stOnSortItemParam::~stOnSortItemParam()
stOnSortItemParam::~stOnSortItemParam() {}

// IDA_EA: 0x85952D8
// IDA_NAME: _ZN19DisPatcher_SortItemC2Ev
// DEMANGLED: DisPatcher_SortItem::DisPatcher_SortItem(void)
DisPatcher_SortItem::DisPatcher_SortItem()
    : IPacketDispatcher<MSG_SORT_ITEM,
                        stOnSortItemParam,
                        static_cast<ch_state>(3)>() {}

// IDA_EA: 0x823271C
// IDA_NAME: _ZN19DisPatcher_SortItemD2Ev
// DEMANGLED: DisPatcher_SortItem::~DisPatcher_SortItem()
// IDA_EA: 0x823274C
// IDA_NAME: _ZN19DisPatcher_SortItemD0Ev
// DEMANGLED: DisPatcher_SortItem::~DisPatcher_SortItem()
DisPatcher_SortItem::~DisPatcher_SortItem() {}

// IDA_EA: 0x81C9BFE
// IDA_NAME: _ZN19DisPatcher_SortItem4readER9PacketBufR8MSG_BASE
// DEMANGLED: DisPatcher_SortItem::read(PacketBuf &,MSG_BASE &)
int DisPatcher_SortItem::read(PacketBuf& packet, MSG_BASE& message) {
    MSG_SORT_ITEM& request = static_cast<MSG_SORT_ITEM&>(message);
    item_command_protocol::SortItemRequest fields = {};
    if (!item_command_protocol::ReadSortItemRequest(packet, fields) ||
        (fields.space_category != 0u && fields.space_category != 1u &&
         fields.space_category != 2u && fields.space_category != 7u &&
         fields.space_category != 12u)) {
        return LineFunc(7446, kSortItemReadSignature, 0, 0);
    }
    request.space_category = fields.space_category;
    request.sort_opcode = fields.sort_opcode;
    request.secondary_option = fields.secondary_option;
    return 0;
}

// IDA_EA: 0x81C9C54
// IDA_NAME: _ZN19DisPatcher_SortItem7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: DisPatcher_SortItem::process(CUser *,MSG_BASE &,ParamBase &)
int DisPatcher_SortItem::process(CUser* user,
                                 MSG_BASE& message,
                                 ParamBase& param) {
    const int error = check_error(user, message);
    if (error > 0) return error;
    if (error < 0) return -1;

    const MSG_SORT_ITEM& request = static_cast<const MSG_SORT_ITEM&>(message);
    stOnSortItemParam& result = static_cast<stOnSortItemParam&>(param);
    result.sort_type = request.space_category;
    result.result = 0;

    switch (static_cast<signed char>(result.sort_type)) {
        case 0:
            result.result = user->getCurCharacInvenW()->sort(
                static_cast<INVEN_TYPE>(1));
            break;
        case 1:
            result.result = user->getCurCharacInvenW()->sort(
                static_cast<INVEN_TYPE>(2));
            break;
        case 2:
            user->getCurCharacCargoW()->sort();
            break;
        case 7:
            result.result = user->getCurCharacInvenW()->sort(
                static_cast<INVEN_TYPE>(3));
            break;
        case 12: {
            CAccountCargo* const account_cargo = user->IsExistAccountCargo()
                ? static_cast<CAccountCargo*>(user->GetAccountCargo())
                : 0;
            result.result = account_cargo ? account_cargo->SortItems() : 2;
            break;
        }
        default:
            break;
    }
    return 0;
}

// IDA_EA: 0x81C9D64
// IDA_NAME: _ZN19DisPatcher_SortItem11check_errorEP5CUserR8MSG_BASE
// DEMANGLED: DisPatcher_SortItem::check_error(CUser *,MSG_BASE &)
int DisPatcher_SortItem::check_error(CUser* user, MSG_BASE& message) {
    (void)message;
    if (!user) return LineFunc(7510, kSortItemCheckSignature, 0, 0);
    return user->get_state() > 2 ? 0 : -1;
}

// IDA_EA: 0x81C9DBA
// IDA_NAME: _ZN19DisPatcher_SortItem4sendEP5CUserR9ParamBase
// DEMANGLED: DisPatcher_SortItem::send(CUser *,ParamBase &)
void DisPatcher_SortItem::send(CUser* user, ParamBase& param) {
    const stOnSortItemParam& result =
        static_cast<const stOnSortItemParam&>(param);

    PacketGuard packet;
    if (!item_command_protocol::BuildSortItemResult(
            *packet.get(),
            result.result == 0,
            static_cast<uint8_t>(result.result),
            result.sort_type)) {
        return;
    }
    user->Send(packet);

    if (result.result != 0) return;

    user->send_itemspace(static_cast<char>(result.sort_type));
    switch (static_cast<signed char>(result.sort_type)) {
        case 0:
            user->getCurCharacInvenR()->SendItemLockListInven();
            break;
        case 1:
            user->getCurCharacInvenR()->SendItemLockListAvatar();
            break;
        case 2:
            user->getCurCharacCargoR()->SendItemLockList();
            break;
        case 7:
            user->getCurCharacInvenR()->SendItemLockListCreature();
            break;
        default:
            break;
    }
}
