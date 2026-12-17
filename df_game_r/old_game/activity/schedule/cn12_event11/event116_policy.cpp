#include "event116_policy.h"
#include <set>
namespace event116 {
namespace {
struct Reader {
 const std::vector<Token>&v;size_t at;Reader(const std::vector<Token>&x):v(x),at(0){}
 bool tag(const char*s){if(at>=v.size()||v[at].kind!=Token::Tag||v[at].text!=s)return false;++at;return true;}
 bool str(std::string&s){if(at>=v.size()||v[at].kind!=Token::String)return false;s=v[at++].text;return true;}
 bool num(uint32_t&n){if(at>=v.size()||v[at].kind!=Token::Number||v[at].number<0)return false;n=v[at++].number;return true;}
 bool rewards(const char*end,std::vector<Reward>&out){std::set<uint32_t>seen;while(at<v.size()&&v[at].kind==Token::Number){Reward x={};if(!num(x.level)||!num(x.item)||!num(x.count)||!num(x.flag)||!x.level||x.level>85||!x.item||!x.count||x.flag>1||!seen.insert(x.level).second)return false;out.push_back(x);}return tag(end)&&!out.empty();}
};
}
bool ParseRule(const std::vector<Token>&tokens,Rule&out){
 out=Rule();Rule r;Reader p(tokens);std::string type,time;
 if(!p.tag("[decide level]")||!p.num(r.minimum)||!p.num(r.maximum)||
    !p.tag("[Main Reward]")||!p.rewards("[/Main Reward]",r.main)||
    !p.tag("[Main Reward For UI]")||!p.rewards("[/Main Reward For UI]",r.main_ui)||
    !p.tag("[Sub Reward]")||!p.rewards("[/Sub Reward]",r.sub)||
    !p.tag("[Bonus Reward For UI]")||!p.tag("[/Bonus Reward For UI]")||!p.tag("[main reward ingredient]"))return false;
 std::set<uint32_t>ingredient_levels;
 while(p.at<tokens.size()&&tokens[p.at].text=="[item]"){
  uint32_t level=0,choice=0;if(!p.tag("[item]")||!p.tag("[level]")||!p.num(level)||!FindReward(r.main,level)||!ingredient_levels.insert(level).second||!p.tag("[ingredient]"))return false;
  unsigned pairs=0;while(p.at<tokens.size()&&tokens[p.at].kind==Token::Number){uint32_t item=0,count=0;if(!p.num(item)||!p.num(count)||!item||!count||++pairs>32)return false;}
  if(!pairs||!p.tag("[/ingredient]")||!p.tag("[choice count]")||!p.num(choice)||choice!=0||!p.tag("[/choice count]")||!p.tag("[/item]"))return false;
 }
 if(!p.tag("[/main reward ingredient]")||!p.tag("[decide level up type]")||!p.str(type)||type!="kCreateCharacterAfterSuddenChange"||
    !p.tag("[affect Time]")||!p.str(time)||time!="2014-11-24 21:30:00"||!p.tag("[item request]")||!p.num(r.request_item)||!p.num(r.request_count)||p.at!=tokens.size())return false;
 // The current packed date is Chinese local time. Convert once to UTC; do
 // not silently reinterpret it as a new campaign start or process-local TZ.
 r.created_after=1416835800LL;
 static const uint32_t main_levels[]={31,41,51,61,71},sub_levels[]={31,41,51,61,71,81,85};
 if(r.minimum!=31||r.maximum!=71||r.main.size()!=5||r.sub.size()!=7||ingredient_levels.size()!=5||r.request_item!=10004493||r.request_count!=1)return false;
 for(unsigned i=0;i<5;++i){const Reward*x=FindReward(r.main,main_levels[i]);if(!x||x->item!=10004487+i||x->count!=1)return false;}
 for(unsigned i=0;i<7;++i){const Reward*x=FindReward(r.sub,sub_levels[i]);if(!x||x->item!=10911600+i||x->count!=1)return false;}
 r.valid=true;out=r;return true;
}
const Reward* FindReward(const std::vector<Reward>&v,uint32_t level){for(size_t i=0;i<v.size();++i)if(v[i].level==level)return &v[i];return 0;}
bool TargetAllowed(const Rule&r,uint32_t target){return r.valid&&target>=r.minimum&&target<=r.maximum&&FindReward(r.main,target);}
bool RosterEligible(const Rule&r,bool scheduled,uint32_t job,int64_t created,bool normal){return r.valid&&scheduled&&normal&&job==6&&created>=r.created_after;}
bool RewardEligible(const Rule&r,bool scheduled,uint32_t job,uint32_t grow,int64_t created,bool normal){return RosterEligible(r,scheduled,job,created,normal)&&grow==3;}
bool MakeKey(uint32_t account,int group,uint32_t character,ClaimKind kind,uint32_t milestone,ClaimKey&k){
 if(!account||group<0||group>=18||!character||(kind!=Main&&kind!=Sub)||!milestone||milestone>85)return false;
 k.campaign=kCampaign;k.account=account;k.kind=kind;k.scope_group=kind==Main?0:group;k.scope_character=kind==Main?0:character;k.level=kind==Main?0:milestone;return true;
}
bool SameKey(const ClaimKey&a,const ClaimKey&b){return a.campaign==b.campaign&&a.account==b.account&&a.kind==b.kind&&a.scope_group==b.scope_group&&a.scope_character==b.scope_character&&a.level==b.level;}
}
