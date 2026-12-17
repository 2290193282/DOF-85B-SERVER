#include "event433_policy.h"
#include <cstring>
namespace event433 {
Rule::Rule():job(0),minimum(0),valid(false){std::memset(goals,0,sizeof(goals));}
namespace {
bool Number(const std::vector<Token>&t,size_t&i,uint32_t&n){if(i>=t.size()||t[i].kind!=0||t[i].value<0)return false;n=static_cast<uint32_t>(t[i++].value);return true;}
bool Tag(const std::vector<Token>&t,size_t&i,const char*s){if(i>=t.size()||t[i].kind!=3||t[i].text!=s)return false;++i;return true;}
void Put(std::vector<uint8_t>&b,uint32_t n,unsigned bytes){for(unsigned i=0;i<bytes;++i)b.push_back(static_cast<uint8_t>(n>>(8*i)));}
uint32_t Get(const uint8_t*p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
}
bool Selector(uint32_t g,uint32_t r,uint32_t*out){if(!out||g>1||r>=(g?11u:4u))return false;*out=g?4+r:r;return true;}
bool ParseRule(const std::vector<Token>&t,Rule&out){
 out=Rule();Rule r;size_t i=0;unsigned seen=0,groups=0,mask=0;
 while(i<t.size()){
  if(t[i].kind!=3)return false;const std::string tag=t[i++].text;
  if(tag=="[job type]"){if((seen&1)||i>=t.size()||t[i].kind!=6||t[i++].text!="[priest]")return false;seen|=1;r.job=4;}
  else if(tag=="[base level]"){if((seen&2)||!Number(t,i,r.minimum)||r.minimum>85)return false;seen|=2;}
  else if(tag=="[goal info]"){
   uint32_t g=0,mode=0;if(!Number(t,i,g)||g>1||(groups&(1u<<g))||!Number(t,i,mode)||mode!=(g?0u:1u))return false;groups|=1u<<g;
   unsigned rows=0;
   while(i<t.size()&&t[i].kind==0){Goal v={};v.group=g;uint32_t slot=0;
    if(!Number(t,i,v.row)||!Selector(g,v.row,&slot)||(mask&(1u<<slot))||!Number(t,i,v.threshold)||!v.threshold||v.threshold>(g?85u:32767u)||!Number(t,i,v.item)||!v.item||!Number(t,i,v.count)||v.count!=1)return false;
    mask|=1u<<slot;r.goals[slot]=v;++rows;
   }
   if(rows!=(g?11u:4u)||!Tag(t,i,"[/goal info]"))return false;
  }else return false;
 }
 if(seen!=3||groups!=3||mask!=0x7fff)return false;r.valid=true;out=r;return true;
}
bool Eligible(const Rule&r,uint32_t selector,uint32_t job,uint32_t level,uint32_t clears,uint32_t mask){
 if(!r.valid||selector>=kGoals||job!=r.job||level<r.minimum||level>255||clears>32767||mask>0x7fff||(mask&(1u<<selector)))return false;
 const Goal&g=r.goals[selector];return (g.group?level:clears)>=g.threshold;
}
bool ReadRequestBytes(const uint8_t*b,size_t n,uint32_t*out){
 // Native producer appends all 24 bytes after the outer 13-byte header.
 // Prefix16 is opaque stack data, not a second header or a zero sentinel.
 if(!b||!out||n<24||n>39)return false;
 for(size_t i=24;i<n;++i)if(b[i])return false;
 return Selector(Get(b+16),Get(b+20),out);
}
std::vector<uint8_t> Notification(uint32_t clears,uint32_t mask,bool eligible){
 std::vector<uint8_t>b;if(clears>32767||mask>0x7fff)return b;
 Put(b,clears,2);Put(b,mask&15,4);Put(b,0,2);Put(b,mask>>4,4);Put(b,eligible?1:0,1);return b;
}
std::vector<uint8_t> Reply(uint32_t selector,uint32_t result){
 std::vector<uint8_t>b;if(selector>=kGoals||result>2)return b;
 // Common success byte is separate. The handler always reads this 16B body;
 // status 0 alone changes the native claim mask.
 Put(b,0,4);Put(b,result,4);Put(b,selector<4?0:1,4);Put(b,selector<4?selector:selector-4,4);return b;
}
}
