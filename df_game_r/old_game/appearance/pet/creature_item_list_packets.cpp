#include "old_game/appearance/pet/creature.h"
#include "old_game/appearance/pet/creature_packet_wire.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

#include <cstring>

namespace user_creature {

// IDA_EA: 0x83409E0
// IDA_NAME: _ZN13user_creature17CPacketRespondent30MakeNotipacketCreatureItemListEPKSt3mapIiPNS_13CCreatureItemESt4lessIiESaISt4pairIKiS3_EEEi
// DEMANGLED: user_creature::CPacketRespondent::MakeNotipacketCreatureItemList(std::map<int,user_creature::CCreatureItem *,std::less<int>,std::allocator<std::pair<int const,user_creature::CCreatureItem *>>> const*,int)
int CPacketRespondent::MakeNotipacketCreatureItemList(
    const std::map<int, CCreatureItem*>* creature_items,
    int slot) {
    send_on_destroy_ = false;
    if (!creature_items || !get()) {
        return 0;
    }
    clear();

    // Build and finalize in a local packet.  The cleared respondent remains
    // unfinalized (and therefore cannot send a stale draft) until every row,
    // the count backfill and finalization have succeeded.
    PacketGuard draft;
    if (!draft.get() ||
        draft.put_header(0, ENUM_NOTIPACKET_CREATURE_ITEM_LIST) != 1) {
        return 0;
    }
    int count_index = draft.get_index();
    if (draft.put_byte(0) != 1) {
        return 0;
    }

    int count = 0;
    for (std::map<int, CCreatureItem*>::const_iterator it =
             creature_items->begin();
         it != creature_items->end();
         ++it) {
        CCreatureItem* const item = it->second;
        if (!item || item->GetCreatureItemType() != CREATURE_ITME_TYPE_CREATURE ||
            (slot != -1 && item->GetSlotNo() != slot)) {
            continue;
        }

        CCreature* const creature = static_cast<CCreature*>(item);
        if (count == 0xFF) {
            return 0;
        }
        const int exp = creature->GetExp();
        const char* const name = creature->GetName();
        if (!name) {
            return 0;
        }
        const int name_length = static_cast<int>(std::strlen(name));
        if (packet_wire::PutCreatureListRow(
                draft,
                creature->GetUid(),
                creature->GetStomach(),
                exp,
                creature->IsGrowCreature() != 0,
                creature->GetLevel(),
                name,
                name_length,
                creature->IsNoCharge()) != 1) {
            return 0;
        }
        ++count;
    }

    if (draft.put_byte(count_index, count) != 1 ||
        packet_wire::FinalizeCreaturePacket(draft) != 1) {
        return 0;
    }

    get()->copy(*draft.get());
    send_on_destroy_ = true;
    return 1;
}

// IDA_EA: 0x833BDD2
// IDA_NAME: _ZNK13user_creature12CCreatureMgr20SendCreatureItemListEv
// DEMANGLED: user_creature::CCreatureMgr::SendCreatureItemList(void)const
int CCreatureMgr::SendCreatureItemList() const {
    CPacketRespondent respondent(owner_, 0, 0);
    respondent.MakeNotipacketCreatureItemList(&creature_items_, -1);
    return respondent.Send();
}

}  // namespace user_creature
