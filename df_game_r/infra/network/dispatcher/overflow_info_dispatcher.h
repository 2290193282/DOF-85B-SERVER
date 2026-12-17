#ifndef OLDSRV_PROTOCOL_OVERFLOW_INFO_DISPATCHER_H_
#define OLDSRV_PROTOCOL_OVERFLOW_INFO_DISPATCHER_H_

#include <stddef.h>
#include <stdint.h>

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"
#include "infra/network/packet/PacketHeader.h"

// Statistic-proxy record constructed from CMD217 / OVERFLOW_INFO.  The client
// copies the first packet-read overflow source into a three-byte diagnostic
// snapshot: packet class (u8), then packet id (u16, little-endian).  These two
// values remain immediately after the 10-byte PacketHeader and the official
// statistic proxy record remains exactly 0x0D bytes.
#pragma pack(push, 1)
struct Packet_Overflow_Statistic_Add {
    PacketHeader header;
    uint8_t overflowed_packet_class;
    uint16_t overflowed_packet_id;

    // IDA_EA: 0x822BDF0
    // IDA_NAME: _ZN29Packet_Overflow_Statistic_AddC2Ev
    // DEMANGLED: Packet_Overflow_Statistic_Add::Packet_Overflow_Statistic_Add(void)
    Packet_Overflow_Statistic_Add();
};
#pragma pack(pop)

static_assert(sizeof(PacketHeader) == 0x0Au,
              "Packet_Overflow_Statistic_Add requires a 10-byte PacketHeader");
static_assert(sizeof(Packet_Overflow_Statistic_Add) == 0x0Du,
              "CMD217 overflow statistic packet must stay 13 bytes");
static_assert(offsetof(Packet_Overflow_Statistic_Add, header) == 0x00u &&
                  offsetof(Packet_Overflow_Statistic_Add,
                           overflowed_packet_class) == 0x0Au &&
                  offsetof(Packet_Overflow_Statistic_Add,
                           overflowed_packet_id) == 0x0Bu,
              "CMD217 overflow statistic packet offsets changed");

// CMD217 / ENUM_CMDPACKET_OVERFLOW_INFO.  This state-0 handler preserves the
// restored official statistic-proxy path; it is telemetry, not a command that
// confirms or commits the packet named by the diagnostic snapshot.
class Dispatcher_Overflow_Info
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
    // IDA_EA: 0x8596AB8
    // IDA_NAME: _ZN24Dispatcher_Overflow_InfoC2Ev
    // DEMANGLED: Dispatcher_Overflow_Info::Dispatcher_Overflow_Info(void)
    Dispatcher_Overflow_Info();

    // IDA_EA: 0x82412E4
    // IDA_NAME: _ZN24Dispatcher_Overflow_InfoD2Ev
    // DEMANGLED: Dispatcher_Overflow_Info::~Dispatcher_Overflow_Info()
    // IDA_EA: 0x8241314
    // IDA_NAME: _ZN24Dispatcher_Overflow_InfoD0Ev
    // DEMANGLED: Dispatcher_Overflow_Info::~Dispatcher_Overflow_Info()
    virtual ~Dispatcher_Overflow_Info();

    // IDA_EA: 0x821E4B6
    // IDA_NAME: _ZN24Dispatcher_Overflow_Info12dispatch_sigEP5CUserR9PacketBuf
    // DEMANGLED: Dispatcher_Overflow_Info::dispatch_sig(CUser *,PacketBuf &)
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);

    // IDA_EA: 0x8233E66
    // IDA_NAME: _ZN24Dispatcher_Overflow_Info4readER9PacketBufR8MSG_BASE
    // DEMANGLED: Dispatcher_Overflow_Info::read(PacketBuf &,MSG_BASE &)
    virtual int read(PacketBuf& packet, MSG_BASE& message);

    // IDA_EA: 0x8233E70
    // IDA_NAME: _ZN24Dispatcher_Overflow_Info7processEP5CUserR8MSG_BASER9ParamBase
    // DEMANGLED: Dispatcher_Overflow_Info::process(CUser *,MSG_BASE &,ParamBase &)
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#endif  // OLDSRV_PROTOCOL_OVERFLOW_INFO_DISPATCHER_H_
