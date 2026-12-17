#ifndef OLDSRV_OLD_GAME_ACTIVITY_MINORITY_MINORITY_EVENT_DISPATCHERS_H_
#define OLDSRV_OLD_GAME_ACTIVITY_MINORITY_MINORITY_EVENT_DISPATCHERS_H_

#include "common/manager/taiwan_interface_inter_dispatcher.h"
#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;

class Dispatcher_MinorityDetailResult
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_MinorityDetailResult();
    virtual ~Dispatcher_MinorityDetailResult();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_MinorityRequestQuestion
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_MinorityRequestQuestion();
    virtual ~Dispatcher_MinorityRequestQuestion();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_MinorityQuestionAnswer
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_MinorityQuestionAnswer();
    virtual ~Dispatcher_MinorityQuestionAnswer();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_MinorityRequireReward
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_MinorityRequireReward();
    virtual ~Dispatcher_MinorityRequireReward();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class InterMinorityEvent : public TaiwanInterfaceInterDispatcher {
public:
    InterMinorityEvent();
    virtual ~InterMinorityEvent();
    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_MinorityDetailResult) == 0x04u,
              "CMD564 dispatcher must remain vptr-only on i386");
static_assert(sizeof(Dispatcher_MinorityRequestQuestion) == 0x04u,
              "CMD565 dispatcher must remain vptr-only on i386");
static_assert(sizeof(Dispatcher_MinorityQuestionAnswer) == 0x04u,
              "CMD566 dispatcher must remain vptr-only on i386");
static_assert(sizeof(Dispatcher_MinorityRequireReward) == 0x04u,
              "CMD567 dispatcher must remain vptr-only on i386");
static_assert(sizeof(InterMinorityEvent) == 0x08u,
              "minority event Inter owner must preserve base ABI");
#endif

#endif  // OLDSRV_OLD_GAME_ACTIVITY_MINORITY_MINORITY_EVENT_DISPATCHERS_H_
