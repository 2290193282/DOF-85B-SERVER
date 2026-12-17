#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_CAREER_DECISION_PACKET_DISPATCHERS_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_CAREER_DECISION_PACKET_DISPATCHERS_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;

// These target-registered commands have exact transport codecs but no
// authoritative gameplay/persistence owner in the restored official tree.
// Their dispatchers therefore validate the complete request and return the
// command's common failure envelope without mutating player state.
class Dispatcher_HelpLevelUp
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_HelpLevelUp();
    virtual ~Dispatcher_HelpLevelUp();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_EventChangeClass
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_EventChangeClass();
    virtual ~Dispatcher_EventChangeClass();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_LevelDecision
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_LevelDecision();
    virtual ~Dispatcher_LevelDecision();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_JobLevelDecisionSelect
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_JobLevelDecisionSelect();
    virtual ~Dispatcher_JobLevelDecisionSelect();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_JobLevelDecisionInfo
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_JobLevelDecisionInfo();
    virtual ~Dispatcher_JobLevelDecisionInfo();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_JobLevelDecisionChange
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_JobLevelDecisionChange();
    virtual ~Dispatcher_JobLevelDecisionChange();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_HelpLevelUp) == 0x04u,
              "CMD823 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_EventChangeClass) == 0x04u,
              "CMD864 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_LevelDecision) == 0x04u,
              "CMD875 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_JobLevelDecisionSelect) == 0x04u,
              "CMD885 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_JobLevelDecisionInfo) == 0x04u,
              "CMD886 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_JobLevelDecisionChange) == 0x04u,
              "CMD887 dispatcher must remain vptr-only on target i386");
#endif

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_CAREER_DECISION_PACKET_DISPATCHERS_H_
