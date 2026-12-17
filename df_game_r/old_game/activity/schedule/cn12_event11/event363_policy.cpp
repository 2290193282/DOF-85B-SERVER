#include "event363_policy.h"
#include <cstring>
namespace event363 {
Rule::Rule():job(0),minimum(0),valid(false){std::memset(threshold,0,sizeof(threshold));std::memset(item,0,sizeof(item));}
namespace {bool Number(const std::vector<Token>&t,size_t&i,uint32_t&v){if(i>=t.size()||t[i].kind!=0||t[i].value<0)return false;v=static_cast<uint32_t>(t[i++].value);return true;}}
bool ParseRule(const std::vector<Token>&t,Rule&out){
 out=Rule();Rule r;unsigned seen=0;size_t i=0;
 while(i<t.size()){
  if(t[i].kind!=3)return false;const std::string tag=t[i++].text;uint32_t n=0;
  if(tag=="[level condition]"){if((seen&1)||!Number(t,i,r.minimum)||!r.minimum||r.minimum>85)return false;seen|=1;}
  else if(tag=="[job type]"){if((seen&2)||!Number(t,i,r.job)||r.job!=5)return false;seen|=2;}
  else if(tag=="[proper dungeon clear n]"){if((seen&4)||!Number(t,i,n)||n!=9)return false;seen|=4;for(unsigned j=0;j<9;++j)if(!Number(t,i,r.threshold[j])||!r.threshold[j]||r.threshold[j]>255||(j&&r.threshold[j]<=r.threshold[j-1]))return false;}
  else if(tag=="[proper dungeon clear reward]"){if((seen&8)||!Number(t,i,n)||n!=5)return false;seen|=8;for(unsigned j=0;j<5;++j)if(!Number(t,i,r.item[j])||!r.item[j])return false;}
  else if(tag=="[proper dungeon clear mail reward]"){if((seen&16)||!Number(t,i,n)||n!=4)return false;seen|=16;for(unsigned j=5;j<9;++j)if(!Number(t,i,r.item[j])||!r.item[j])return false;}
  else return false;
 }
 if(seen!=31)return false;r.valid=true;out=r;return true;
}
uint32_t BusinessDay(uint32_t utc){return utc?static_cast<uint32_t>((static_cast<uint64_t>(utc)+7200u)/86400u):0;}
uint32_t VisibleMask(uint32_t current,uint32_t stored,uint32_t direct,uint32_t mail){if(!current||direct>31||mail>15)return UINT32_MAX;return (current==stored?direct:0)|(mail<<5);}
bool Eligible(const Rule&r,uint32_t selector,uint32_t job,uint32_t level,uint32_t clears,uint32_t mask){return r.valid&&selector<9&&job==r.job&&level>=r.minimum&&level<=255&&clears<=255&&mask<=511&&!(mask&(1u<<selector))&&clears>=r.threshold[selector];}
bool ReadRequestBytes(const uint8_t*b,size_t n,uint32_t*out){if(!b||!out||!n||n>16||b[0]<1||b[0]>5)return false;for(size_t i=1;i<n;++i)if(b[i])return false;*out=b[0]-1;return true;}
std::vector<uint8_t> Notification(uint32_t clears,uint32_t mask){std::vector<uint8_t>b;if(clears>255||mask>511)return b;b.push_back(0);b.push_back(static_cast<uint8_t>(clears));for(unsigned i=0;i<4;++i)b.push_back(static_cast<uint8_t>(mask>>(8*i)));return b;}
}
