#include "old_game/activity/schedule/premium_gold_card_event.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/log/format/trace.h"

namespace premium_gold_card {

static_assert(ENUM_NOTIPACKET_PREMIUM_GOLD_CARD == 301,
              "premium gold-card notification id changed");

// CLIENT_IDA_EVIDENCE: HandleNotiPremiumGoldCard @ 0x00B2F0A0 performs no
// Packet_Read operation.  Receipt itself is the complete UI trigger.
bool BuildNotification(PacketGuard& destination) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_PREMIUM_GOLD_CARD) != 1 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace premium_gold_card

// IDA_EA: 0x811C432
// IDA_NAME: _ZN16CPremiumGoldCardC2Ev
// DEMANGLED: CPremiumGoldCard::CPremiumGoldCard(void)
CPremiumGoldCard::CPremiumGoldCard() : CEventBase() {}

// IDA_EA: 0x811C44E
// IDA_NAME: _ZN16CPremiumGoldCardD2Ev
// DEMANGLED: CPremiumGoldCard::~CPremiumGoldCard(void)
// IDA_EA: 0x811C47E
// IDA_NAME: _ZN16CPremiumGoldCardD0Ev
// DEMANGLED: CPremiumGoldCard::~CPremiumGoldCard(void)
CPremiumGoldCard::~CPremiumGoldCard() {}

// IDA_EA: 0x811C49C
// IDA_NAME: _ZN16CPremiumGoldCard10StartEventEv
// DEMANGLED: CPremiumGoldCard::StartEvent(void)
void CPremiumGoldCard::StartEvent() {
    SetEventFlag(true);
    cMyTrace trace("virtual void CPremiumGoldCard::StartEvent()", 16, 0);
    trace("CPremiumGoldCard Event Start!");
}

// IDA_EA: 0x811C4EE
// IDA_NAME: _ZN16CPremiumGoldCard10StartEventE10Word_Param
// DEMANGLED: CPremiumGoldCard::StartEvent(Word_Param)
void CPremiumGoldCard::StartEvent(Word_Param param) {
    (void)param;
    StartEvent();
}

// IDA_EA: 0x811C508
// IDA_NAME: _ZN16CPremiumGoldCard8EndEventEv
// DEMANGLED: CPremiumGoldCard::EndEvent(void)
void CPremiumGoldCard::EndEvent() {
    SetEventFlag(false);
    cMyTrace trace("virtual void CPremiumGoldCard::EndEvent()", 26, 0);
    trace("CPremiumGoldCard Event End!");
}
