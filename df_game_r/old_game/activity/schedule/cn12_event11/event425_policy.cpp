#include "event425_policy.h"
#include <cstring>
#include <ctime>
#ifndef EVENT425_POLICY_HOST_TEST
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#endif
namespace event425 {
bool RulesValid(const Rules&r){
    const int ct[3]={5,15,30},at[2]={50,99},ai[2]={10004571,10004572};
    if(r.minimum_level!=20||r.maximum_level!=85||r.character_mail!=0||r.account_mail!=1)return false;
    for(unsigned i=0;i<3;++i)if(r.character_threshold[i]!=ct[i]||r.character_item[i]!=10004573)return false;
    for(unsigned i=0;i<2;++i)if(r.account_threshold[i]!=at[i]||r.account_item[i]!=ai[i])return false;
    return true;
}
uint32_t ActivityDay(uint32_t epoch){
    // Equivalent to existing ActivityDayStamp(epoch,6) on the configured
    // Beijing host, but independent of the process/DB session timezone.
    const uint64_t shifted=static_cast<uint64_t>(epoch)+2u*3600u;
    if(!epoch||shifted>2147483647u)return 0;
    const time_t t=static_cast<time_t>(shifted);tm utc;
#ifdef _WIN32
    if(gmtime_s(&utc,&t))return 0;
#else
    if(!gmtime_r(&t,&utc))return 0;
#endif
    return static_cast<uint32_t>((utc.tm_year+1900)*10000+(utc.tm_mon+1)*100+utc.tm_mday);
}
unsigned BitCount(uint8_t value){unsigned n=0;for(;value;value>>=1)n+=value&1u;return n;}
bool Request(const uint8_t*body,size_t bytes,uint8_t*out){if(!body||!out||bytes!=1||body[0]>3)return false;*out=body[0];return true;}
bool ClaimMask(const Rules&r,const State&s,uint8_t selector,uint8_t*out){
    if(!out||!RulesValid(r)||!s.day||selector>3||s.character_claim_mask>7||s.account_mail_mask>3)return false;
    uint8_t available=0;
    for(unsigned i=0;i<3;++i)if(s.character_count>=r.character_threshold[i]&&!(s.character_claim_mask&(1u<<i)))available|=1u<<i;
    const uint8_t selected=selector?static_cast<uint8_t>(1u<<(selector-1)):available;
    if(!selected||(selected&available)!=selected)return false;*out=selected;return true;
}
bool Success(Body*out){if(!out)return false;std::memset(out,0,sizeof(*out));out->packet_class=1;out->packet_id=kCommand;out->bytes[0]=1;out->length=1;return true;}
bool Failure(uint8_t error,uint8_t extra,Body*out){if(!out||(error!=1&&error!=8&&error!=18&&error!=22&&error!=23&&error!=204))return false;std::memset(out,0,sizeof(*out));out->packet_class=1;out->packet_id=kCommand;out->bytes[1]=error;out->bytes[2]=extra;out->length=3;return true;}
bool Notification(const State&s,uint8_t opaque,Body*out){
    if(!out||opaque>1||s.character_claim_mask>7||s.account_mail_mask>3)return false;
    std::memset(out,0,sizeof(*out));out->packet_class=0;out->packet_id=kNotification;out->length=4;
    out->bytes[0]=opaque;out->bytes[1]=s.character_count;out->bytes[2]=s.character_claim_mask;out->bytes[3]=s.account_count;return true;
}
#ifndef EVENT425_POLICY_HOST_TEST
bool ReadRequest(PacketBuf&p,uint8_t*out){
    if(!out||p.getLastError()!=PacketBuf::PACKETBUF_ERROR_NONE)return false;char v=0;
    if(p.get_byte(v)!=1||!p.is_business_read_complete()||p.getLastError()!=PacketBuf::PACKETBUF_ERROR_NONE)return false;
    const uint8_t b=static_cast<uint8_t>(v);return Request(&b,1,out);
}
bool BuildPacket(const Body&body,PacketBuf&destination){
    const bool noti=body.packet_class==0&&body.packet_id==kNotification&&body.length==4&&body.bytes[0]<=1&&body.bytes[2]<=7;
    const bool success=body.packet_class==1&&body.packet_id==kCommand&&body.length==1&&body.bytes[0]==1;
    Body failure;const bool error=body.packet_class==1&&body.packet_id==kCommand&&body.length==3&&body.bytes[0]==0&&Failure(body.bytes[1],body.bytes[2],&failure);
    if(!noti&&!success&&!error)return false;PacketBuf scratch_storage;PacketGuard scratch(&scratch_storage);
    bool ok=scratch.put_header(body.packet_class,body.packet_id)==1;
    for(unsigned i=0;ok&&i<body.length;++i)ok=scratch.put_byte(body.bytes[i])==1;
    if(!ok||scratch.finalize(true)==0||!scratch.is_finallized()||scratch.getLastError()!=PacketBuf::PACKETBUF_ERROR_NONE)return false;
    destination.copy(*scratch.get());return destination.is_finallized()&&destination.getLastError()==PacketBuf::PACKETBUF_ERROR_NONE;
}
#endif
}
