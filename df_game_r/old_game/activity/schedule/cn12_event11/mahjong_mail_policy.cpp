#include "mahjong_mail_policy.h"
#include <cstring>
#include <cstdio>
#include <climits>

namespace event11_special {
namespace {
void Put32(std::uint8_t* p,std::uint32_t n) {
    for(unsigned i=0;i<4;++i)p[i]=static_cast<std::uint8_t>(n>>(i*8));
}
std::uint32_t Get32(const std::uint8_t* p) {
    return std::uint32_t(p[0])|(std::uint32_t(p[1])<<8)|
           (std::uint32_t(p[2])<<16)|(std::uint32_t(p[3])<<24);
}
}
bool BuildMahjongMailToken(const GameKey& key,unsigned round,int group,
                           std::array<std::uint8_t,16>& out) {
    if(!key.account_id || key.day_key<0 || key.day_key>UINT32_MAX ||
       key.ordinal<1 || key.ordinal>5 || round<1 || round>3 || group<0 || group>255)return false;
    std::array<std::uint8_t,16> token{};
    token[0]='M';token[1]='J';token[2]='1';token[3]='1';
    Put32(token.data()+4,key.account_id);Put32(token.data()+8,static_cast<std::uint32_t>(key.day_key));
    token[12]=static_cast<std::uint8_t>(key.ordinal);token[13]=static_cast<std::uint8_t>(round);
    token[14]=static_cast<std::uint8_t>(group);token[15]=0;out=token;return true;
}
bool ReadMahjongMailToken(const std::array<std::uint8_t,16>& token,GameKey& key,
                          unsigned& round,int& group) {
    if(token[0]!='M'||token[1]!='J'||token[2]!='1'||token[3]!='1'||token[15])return false;
    const GameKey candidate(Get32(token.data()+4),Get32(token.data()+8),token[12]);
    std::array<std::uint8_t,16> expected{};
    if(!BuildMahjongMailToken(candidate,token[13],token[14],expected)||expected!=token)return false;
    key=candidate;round=token[13];group=token[14];return true;
}
bool BuildMahjongMailPlan(const RoundRewardIntent& intent,std::uint32_t character,
                          int group,MahjongMailPlan& out) {
    if(!character || character>INT_MAX || intent.reward.item!=10004875 ||
       intent.reward.count!=intent.round)return false;
    MahjongMailPlan plan{};
    if(!BuildMahjongMailToken(intent.game,intent.round,group,plan.token))return false;
    const char title[]="Mahjong Event";
    std::memcpy(plan.request.data(),title,sizeof(title));
    Put32(plan.request.data()+0x22,character);
    Put32(plan.request.data()+0x2B,intent.reward.item);
    Put32(plan.request.data()+0x2F,intent.reward.count);
    char text[256]={0};
    const int count=std::snprintf(text,sizeof(text),
        "Mahjong round %u victory: %u token(s). Mail expires in 15 days.",intent.round,intent.reward.count);
    if(count<0||count>=static_cast<int>(sizeof(text)))return false;
    plan.request[0x59]=static_cast<std::uint8_t>(count);
    plan.request[0x5A]=static_cast<std::uint8_t>(static_cast<unsigned>(count)>>8);
    std::memcpy(plan.request.data()+0x5B,text,static_cast<std::size_t>(count));
    Put32(plan.request.data()+0x15B,15);
    Put32(plan.request.data()+0x15F,static_cast<std::uint32_t>(group));
    out=plan;return true;
}
bool ValidateMahjongMailPlan(const MahjongMailPlan& plan) {
    RoundRewardIntent intent;int group=0;
    if(!ReadMahjongMailToken(plan.token,intent.game,intent.round,group))return false;
    intent.reward.item=Get32(plan.request.data()+0x2B);
    intent.reward.count=Get32(plan.request.data()+0x2F);
    MahjongMailPlan expected;
    return BuildMahjongMailPlan(intent,Get32(plan.request.data()+0x22),group,expected)&&
           expected.token==plan.token&&expected.request==plan.request;
}
} // namespace event11_special
