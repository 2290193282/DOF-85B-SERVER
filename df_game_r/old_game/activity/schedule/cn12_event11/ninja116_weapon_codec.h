#ifndef NINJA116_WEAPON_CODEC_H
#define NINJA116_WEAPON_CODEC_H
#include <stdint.h>
#include <stddef.h>
#include <cstring>
namespace ninja116_weapon_codec {
enum{kCommand=929,kNotification=908,kKey=431};
struct Body{uint8_t packet_class;uint16_t packet_id;uint8_t bytes[20];uint8_t size;};
inline void Put32(uint8_t*p,uint32_t v){for(unsigned n=0;n<4;++n)p[n]=static_cast<uint8_t>(v>>(n*8));}
inline bool BuildReply(int32_t result,Body*out){if(!out||(result!=0&&result!=1&&result!=204))return false;Body b={};b.packet_class=1;b.packet_id=929;b.size=9;b.bytes[0]=result==0?1:0;Put32(b.bytes+5,static_cast<uint32_t>(result));*out=b;return true;}
inline bool BuildFailureBody(uint8_t error,Body*out){return error&&BuildReply(error,out);}
inline bool BuildClaimedBody(bool disabled,Body*out){if(!out)return false;Body b={};b.packet_id=908;b.size=20;Put32(b.bytes,431);Put32(b.bytes+4,disabled?1:0);*out=b;return true;}
template<class Packet>bool ReadEmptyRequest(Packet&p){return p.getLastError()==0&&p.is_business_read_complete();}
template<class Packet>bool BuildPacket(const Body&b,Packet&out){
 Body canonical;bool valid=false;if(b.packet_class==0)valid=BuildClaimedBody(b.bytes[4]!=0,&canonical);
 else if(b.packet_class==1){uint32_t v=0;for(unsigned i=0;i<4;++i)v|=static_cast<uint32_t>(b.bytes[5+i])<<(i*8);valid=BuildReply(v,&canonical);}
 valid=valid&&canonical.packet_class==b.packet_class&&canonical.packet_id==b.packet_id&&canonical.size==b.size&&!std::memcmp(canonical.bytes,b.bytes,20);
 if(!valid)return false;Packet p;if(!p.clear()||p.put_header(b.packet_class,b.packet_id)!=1)return false;for(unsigned i=0;i<b.size;++i)if(p.put_byte(b.bytes[i])!=1)return false;
 if(p.getLastError()!=0||!p.finalize(true)||!p.is_finallized()||p.getLastError()!=0)return false;out.copy(p);return out.is_finallized()&&out.getLastError()==0;
}
}
#endif
