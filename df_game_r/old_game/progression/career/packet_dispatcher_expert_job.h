#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_PACKET_DISPATCHER_EXPERT_JOB_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_PACKET_DISPATCHER_EXPERT_JOB_H_

#include <stdint.h>

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

// DNF12 CMD238 is an exact eight-byte body.  The final signed slot is new
// relative to the 0828 six-byte request and uses -1 for ordinary product
// recipes; non-negative values select the enchanter monster-card slot.
#pragma pack(push, 1)
struct MSG_COMPOUND_ITEM_BY_EXPERT_JOB : public MSG_BASE {
    uint32_t recipe_selector;
    uint16_t compound_count;
    int16_t card_slot;
};

// DNF12 CMD239 has an empty body.  A distinct type prevents it from sharing
// the state-0/raw MSG_BASE dispatcher that previously bypassed state checks.
struct MSG_GIVEUP_EXPERT_JOB : public MSG_BASE {};
#pragma pack(pop)

class stCompoundItemByExpertJobParam : public ParamBase {
public:
    stCompoundItemByExpertJobParam();
    virtual ~stCompoundItemByExpertJobParam();

    int result;
};

class stGiveupExpertJobParam : public ParamBase {
public:
    stGiveupExpertJobParam();
    virtual ~stGiveupExpertJobParam();

    int result;
};

class Dispatcher_CompoundItemByExpertJob
    : public IPacketDispatcher<MSG_COMPOUND_ITEM_BY_EXPERT_JOB,
                               stCompoundItemByExpertJobParam,
                               static_cast<ch_state>(3)> {
public:
    Dispatcher_CompoundItemByExpertJob();
    virtual ~Dispatcher_CompoundItemByExpertJob();
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
    virtual void send(CUser* user, ParamBase& param);
};

class Dispatcher_GiveupExpertJob
    : public IPacketDispatcher<MSG_GIVEUP_EXPERT_JOB,
                               stGiveupExpertJobParam,
                               static_cast<ch_state>(3)> {
public:
    Dispatcher_GiveupExpertJob();
    virtual ~Dispatcher_GiveupExpertJob();
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
    virtual void send(CUser* user, ParamBase& param);
};

#if defined(__i386__) || defined(_M_IX86)
static_assert(sizeof(MSG_COMPOUND_ITEM_BY_EXPERT_JOB) == 0x15u,
              "CMD238 message ABI must be header plus exact eight-byte body");
static_assert(sizeof(MSG_GIVEUP_EXPERT_JOB) == sizeof(MSG_BASE),
              "CMD239 request must remain exactly empty");
#endif

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_PACKET_DISPATCHER_EXPERT_JOB_H_
