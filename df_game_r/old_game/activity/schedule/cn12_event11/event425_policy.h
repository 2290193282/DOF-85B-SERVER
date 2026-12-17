#ifndef CN12_EVENT425_POLICY_H
#define CN12_EVENT425_POLICY_H
#include <stddef.h>
#include <stdint.h>

class PacketBuf;
namespace event425 {
enum { kEvent=425,kCommand=934,kNotification=633,kMinLevel=20,kMaxLevel=85,
       kPersonalReward=10004573,kPersonalTiers=3,kAccountTiers=2,kResetHour=6 };
struct Rules {
    int minimum_level,maximum_level,character_mail,account_mail;
    int character_threshold[3],account_threshold[2];
    int character_item[3],account_item[2];
};
struct State {
    uint32_t day;
    uint8_t character_count,character_claim_mask,account_count,account_mail_mask;
};
struct Body { uint8_t bytes[4];uint8_t length;uint8_t packet_class;uint16_t packet_id; };
bool RulesValid(const Rules&);
uint32_t ActivityDay(uint32_t utc_epoch); // Fixed UTC+08, existing fatigue-reset semantics, 06:00.
bool Request(const uint8_t*,size_t,uint8_t* selector);
bool ClaimMask(const Rules&,const State&,uint8_t selector,uint8_t* mask);
unsigned BitCount(uint8_t);
bool Success(Body*);
bool Failure(uint8_t error,uint8_t extra,Body*); // Client consumes extra u8 on EVERY failure.
bool Notification(const State&,uint8_t opaque_state,Body*);
bool ReadRequest(PacketBuf&,uint8_t*);
bool BuildPacket(const Body&,PacketBuf&);
}
#endif
