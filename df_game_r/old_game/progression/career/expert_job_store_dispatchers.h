#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_EXPERT_JOB_STORE_DISPATCHERS_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_EXPERT_JOB_STORE_DISPATCHERS_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;

// CN12 type0 uses the existing machine/transaction owner. Type3 remains
// rejected until its two-player enchant transaction has an authoritative owner.
class Dispatcher_CreateExpertJobStore
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_CreateExpertJobStore();
    virtual ~Dispatcher_CreateExpertJobStore();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_EnterExpertJobStore
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_EnterExpertJobStore();
    virtual ~Dispatcher_EnterExpertJobStore();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_UseEnchantStore
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_UseEnchantStore();
    virtual ~Dispatcher_UseEnchantStore();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_CloseExpertJobStore
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_CloseExpertJobStore();
    virtual ~Dispatcher_CloseExpertJobStore();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_RepairExpertJobStore
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_RepairExpertJobStore();
    virtual ~Dispatcher_RepairExpertJobStore();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_CreateExpertJobStore) == 0x04u,
              "CMD599 dispatcher must remain vptr-only");
static_assert(sizeof(Dispatcher_EnterExpertJobStore) == 0x04u,
              "CMD600 dispatcher must remain vptr-only");
static_assert(sizeof(Dispatcher_UseEnchantStore) == 0x04u,
              "CMD602 dispatcher must remain vptr-only");
static_assert(sizeof(Dispatcher_RepairExpertJobStore) == 0x04u,
              "CMD612 dispatcher must remain vptr-only");
#endif

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_EXPERT_JOB_STORE_DISPATCHERS_H_
