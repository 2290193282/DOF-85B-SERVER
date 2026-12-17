#include "event11_mahjong_runtime.h"
#include "event11_special_mail.h"
#include "event11_schedule_runtime.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include <map>
#include <set>
#include <deque>
#include <chrono>
#include <cstring>
#include <ctime>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <algorithm>
#include <tuple>

namespace event11_mahjong_runtime {
namespace {
using namespace event11_special;
namespace db=event11_mahjong_db;
struct Token {bool tag;std::string text;int value;Token(const std::string&s):tag(true),text(s),value(0){}Token(int n):tag(false),text(),value(n){}};
struct Parser {
    const std::vector<Token>&t;size_t at;
    explicit Parser(const std::vector<Token>&x):t(x),at(0){}
    bool Is(const char*s)const{return at<t.size()&&t[at].tag&&t[at].text==s;}
    bool Tag(const char*s){if(!Is(s))return false;++at;return true;}
    bool Int(int&n){if(at>=t.size()||t[at].tag)return false;n=t[at++].value;return true;}
    bool Pairs(const char*end,std::map<int,int>&out){while(!Is(end)){int a=0,b=0;if(!Int(a)||!Int(b)||!out.insert(std::make_pair(a,b)).second)return false;}return Tag(end);}
    bool Parse(MahjongRules&c){
        if(!Tag("[min level]")||!Int(c.minimum_level)||!Tag("[max join]")||!Int(c.max_join)||
           !Tag("[max round]")||!Int(c.max_round)||!Tag("[clear dungeon]")||!Int(c.clears_per_join)||
           !Tag("[complete set]")||!Pairs("[/complete set]",c.complete_set_raw)||
           !Tag("[exchange]")||!Pairs("[/exchange]",c.exchange_raw)||!Tag("[reward]"))return false;
        while(!Is("[/reward]")){int key=0,item=0,count=0;if(!Int(key)||!Int(item)||!Int(count)||item<=0||count<=0||
            !c.rewards.insert(std::make_pair(key,Reward{static_cast<uint32_t>(item),static_cast<uint32_t>(count)})).second)return false;}
        if(!Tag("[/reward]")||!Tag("[npc mahjong]"))return false;
        std::set<int>groups;
        while(!Is("[/npc mahjong]")){
            MahjongTemplate base={};if(!Tag("[npc]")||!Int(base.group)||!groups.insert(base.group).second)return false;
            for(unsigned i=0;i<14;++i)if(!Int(base.npc[i]))return false;
            if(!Tag("[/npc]")||!Tag("[user]"))return false;
            std::set<int>variants;
            while(!Is("[/user]")){MahjongTemplate row=base;if(!Int(row.variant)||!variants.insert(row.variant).second)return false;
                for(unsigned i=0;i<13;++i)if(!Int(row.user[i]))return false;
                if(!ValidateTemplateMultiplicity(row))return false;c.templates.push_back(row);}
            if(!Tag("[/user]")||variants.size()!=10)return false;
            for(int i=0;i<10;++i)if(!variants.count(i))return false;
        }
        if(!Tag("[/npc mahjong]")||at!=t.size()||groups.size()!=5)return false;
        for(int i=0;i<5;++i)if(!groups.count(i))return false;
        return true;
    }
};
class SecureUniform:public UniformSampler {
    int fd_;
public:
    SecureUniform():fd_(-1){}
    ~SecureUniform(){if(fd_>=0)::close(fd_);}
    bool Open(){if(fd_<0)fd_=::open("/dev/urandom",O_RDONLY|O_CLOEXEC);return fd_>=0;}
    virtual bool Next(uint32_t bound,uint32_t&out){
        if(!bound||fd_<0)return false;const uint32_t minimum=(0U-bound)%bound;
        for(;;){uint32_t n=0;size_t at=0;while(at<sizeof(n)){const ssize_t got=::read(fd_,reinterpret_cast<char*>(&n)+at,sizeof(n)-at);
            if(got<0&&errno==EINTR)continue;if(got<=0)return false;at+=static_cast<size_t>(got);}
            if(n>=minimum){out=n%bound;return true;}}
    }
};
struct Session {
    CUser*owner;uint32_t unique,account,character;int group;uint64_t lease,revision;
    bool loaded,inflight,mail_wait,disconnected,retry,mail_signal,failed;
    uint16_t waiting_command;
    MahjongSnapshot state;db::Message message;
    std::chrono::steady_clock::time_point last;
    Session():owner(0),unique(0),account(0),character(0),group(-1),lease(0),revision(0),
        loaded(false),inflight(false),mail_wait(false),disconnected(false),retry(false),mail_signal(false),failed(false),waiting_command(0),state(),message(),last(std::chrono::steady_clock::now()){}
};
std::map<int,Session> sessions;
typedef std::tuple<int,uint32_t,uint64_t> ClearKey;
struct PendingClear {db::Message message;std::chrono::steady_clock::time_point last;PendingClear():message(),last(std::chrono::steady_clock::now()){} };
// Independent from the CUser/Session lifetime: offline ACKs and UID reuse must
// not erase an accepted clear intent that still needs a durable DB receipt.
std::map<ClearKey,PendingClear> clear_intents;
MahjongRules rules={};bool attempted=false,ready=false;SecureUniform random;
bool Active(){return ready&&cn12_event11::runtime::IsScheduled(458,static_cast<int64_t>(std::time(0)));}
bool Identity(CUser*u,const Session&s){return u&&u==s.owner&&u->get_unique_id()==s.unique&&
    static_cast<uint32_t>(u->get_acc_id())==s.account&&static_cast<uint32_t>(u->getCurCharacNo())==s.character&&u->GetServerGroup()==s.group;}


bool EligibleIdentity(CUser* u) {
  return u && ready && u->GetUID() >= 0 && u->get_unique_id() != 0 &&
         u->get_acc_id() > 0 && u->getCurCharacNo() > 0 &&
         u->GetServerGroup() >= 0 && u->GetServerGroup() < 18 &&
         u->get_charac_level() >= rules.minimum_level;
}


bool EligibleTown(CUser* u) {
  return EligibleIdentity(u) && u->get_state() == 3;
}


bool EligibleClear(CUser* u) {
  return EligibleIdentity(u) && u->get_state() == 5;
}


void Header(db::Message&m,int uid,const Session&s,unsigned op){std::memset(&m,0,sizeof(m));m.magic=db::kMagic;m.version=db::kVersion;m.operation=op;
    m.user_idx=uid;m.server_group=s.group;m.unique_id=s.unique;m.account_id=s.account;m.character_id=s.character;m.session_token=s.lease;m.expected_revision=s.revision;}
bool Submit(Session&s,const db::Message&m,bool read){s.message=m;const bool ok=read?db::QueueRead(m):db::QueueAfterLegacy(m);
    s.inflight=ok;s.retry=!ok;s.last=std::chrono::steady_clock::now();return ok;}
bool Send(CUser*u,int kind,int command,const Bytes&body){if(!u)return false;PacketBuf b;PacketGuard p(&b);
    if(p.put_header(kind,command)!=1||(!body.empty()&&p.put_binary(reinterpret_cast<const char*>(body.data()),static_cast<int>(body.size()))!=1)||
       p.finalize(true)==0||!p.is_finallized()||p.getLastError()!=PacketBuf::PACKETBUF_ERROR_NONE)return false;
    return u->Send(p)!=0;}
void Reject(CUser*u,uint16_t command){if(!u)return;
    if(command==941){MahjongStartReply r;r.status=1;(void)Send(u,1,command,CommandSuccessBody(WriteMahjongStartReply(r)));}
    else if(command==943){MahjongShortReply r;r.status=1;(void)Send(u,1,command,CommandSuccessBody(WriteMahjongShortReply(r)));}
    else u->SendCmdErrorPacket(static_cast<ENUM_CMDPACKET>(command),1);
}
void Count(CUser*u,const Session&s,bool alert){(void)Send(u,0,925,WriteMahjongCount(static_cast<uint8_t>(s.state.account.available_games),alert?0:1));}
void Publish(CUser*u,Session&s,uint16_t command){
    if(!Identity(u,s)||s.disconnected)return;
    // The native consumer stores the snapshot before ACK advances animations.
    if(command&&s.state.game.phase!=RoundPhase::Finished)(void)Send(u,0,926,WriteMahjongPlayNotice(ProjectMahjongRound(s.state.game)));
    if(command==941){MahjongStartReply r;r.round=s.state.game.phase==RoundPhase::Finished?0:static_cast<uint8_t>(s.state.game.round);
        if(r.round)r.opponent=s.state.game.npc;(void)Send(u,1,941,CommandSuccessBody(WriteMahjongStartReply(r)));}
    else if(command==942||command==943){MahjongShortReply r;(void)Send(u,1,command,CommandSuccessBody(WriteMahjongShortReply(r)));}
    Count(u,s,false);
}
bool Refresh(int uid,Session&s,bool login){db::Message m;Header(m,uid,s,login?db::kLoadAtLogin:db::kReconcile);return Submit(s,m,true);}
bool Close(int uid,Session&s,bool window){
    db::Message m;Header(m,uid,s,db::kClose);m.flags=window?1:0;
    SnapshotBytes bytes;
    // A close posted after an in-flight gameplay step crosses the same legacy
    // fence; the proposed identity is the game that DB_Q will observe next.
    if(s.inflight&&s.message.operation==db::kApplyStep)std::memcpy(m.before,s.message.after,sizeof(m.before));
    else{if(!EncodeMahjongSnapshot(s.state,bytes))return false;std::memcpy(m.before,bytes.data(),bytes.size());}
    return Submit(s,m,false);
}


bool EnsureSession(CUser* u) {
  if (!EligibleIdentity(u))
    return false;
  const int uid = u->GetUID();
  auto it = sessions.find(uid);
  if (it != sessions.end() && Identity(u, it->second) &&
      !it->second.disconnected && it->second.lease &&
      (it->second.loaded || it->second.inflight || it->second.failed ||
       it->second.retry))
    return true;

  Session next;
  next.owner = u;
  next.unique = u->get_unique_id();
  next.account = u->get_acc_id();
  next.character = u->getCurCharacNo();
  next.group = u->GetServerGroup();
  uint32_t lo = 0, hi = 0;
  if (!random.Next(UINT32_MAX, lo) || !random.Next(UINT32_MAX, hi))
    return false;
  next.lease = (uint64_t(hi) << 32) | lo;
  if (!next.lease)
    next.lease = 1;
  Session& session = sessions[uid];
  session = next;
  (void)Refresh(uid, session, true);
  return true;
}


void MailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&context,bool success){
    if(!success)return;std::array<uint8_t,16> token;std::memcpy(token.data(),context.delivery_token,16);
    GameKey key;unsigned round=0;int group=0;if(!ReadMahjongMailToken(token,key,round,group))return;
    for(auto&row:sessions){Session&s=row.second;if(s.group==group&&s.account==key.account_id&&s.state.game.game.day_key==key.day_key&&
        s.state.game.game.ordinal==key.ordinal&&s.state.game.round==round)s.mail_signal=true;}
}
}
bool Initialize(){
    if(attempted)return ready;attempted=true;
    if(!loadRDARScriptFile("","event/chn_event/chn_mahjongevent.evt"))return false;
    std::vector<Token> tokens;bool valid=true;
    for(;;){int n=0;float f=0;std::string text;const DNFLEX_TOKEN t=ScanAll(&n,&f,&text);
        if(t==DNF_TOK_EOF)break;if(tokens.size()>8192){valid=false;break;}
        if(t==DNF_TOK_TYPE)tokens.push_back(Token(text));else if(t==DNF_TOK_DECIMAL||t==DNF_TOK_HEXADECIMAL)tokens.push_back(Token(n));else{valid=false;break;}}
    unloadRDARScriptFile();MahjongRules parsed={};Parser parser(tokens);
    if(!valid||!parser.Parse(parsed)||parsed.minimum_level!=20||parsed.max_join!=5||parsed.max_round!=3||parsed.clears_per_join!=3||parsed.templates.size()!=50)return false;
    for(int i=1;i<=3;++i){if(parsed.complete_set_raw[i]!=(i==1?3:4)||parsed.exchange_raw[i]!=(i==1?13:i==2?10:5)||
        parsed.rewards[i].item!=10004875||parsed.rewards[i].count!=static_cast<unsigned>(i))return false;}
    if(!random.Open())return false;rules=parsed;ready=true;event11_special_mail::SetMailResultCallback(MailResult);return true;
}
const MahjongRules* ConfiguredRules(){return ready?&rules:0;}


bool IsReadyForUser(CUser* u) {
  if (!EligibleTown(u) || !Active())
    return false;
  const auto it = sessions.find(u->GetUID());
  return it != sessions.end() && Identity(u, it->second) && it->second.loaded;
}


bool HasPendingUser(int uid){const auto it=sessions.find(uid);return it!=sessions.end()&&(it->second.inflight||it->second.mail_wait||it->second.retry);}


void OnCharacterReady(CUser* u) {
  if (EligibleTown(u))
    (void)EnsureSession(u);
}


int OnRequest(CUser* u, uint16_t command, PacketBuf& p) {
  if (command != 941 && command != 942 && command != 943)
    return 0;
  const int index = p.get_index();
  uint8_t raw[14];
  MahjongRequest request;
  if (index < 0 || index > PacketBuf::PACKET_MAX_SIZE - 14 ||
      p.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE || p.is_len_end(14) ||
      p.get_binary(reinterpret_cast<char*>(raw), 14) != 1 ||
      !p.is_business_read_complete() || !ReadMahjongRequest(raw, 14, request)) {
    p.set_index(index);
    return 0;
  }
  if (!EligibleTown(u) || !Active()) {
    Reject(u, command);
    return 0;
  }
  auto it = sessions.find(u->GetUID());
  if (it == sessions.end() || !Identity(u, it->second) || !it->second.loaded) {
    OnCharacterReady(u);
    Reject(u, command);
    return 0;
  }
  Session& s = it->second;
  if (command == 941 && request.argument == 0) {
    s.waiting_command = 941;
    if (!Close(u->GetUID(), s, true))
      Reject(u, command);
    return 0;
  }
  if (HasPendingUser(u->GetUID()) || u->isLocked4DataLoad() || u->CheckInTrade()) {
    Reject(u, command);
    return 0;
  }
  int64_t day = 0;
  if (!BusinessDayUtc8At06(std::time(0), day) || day != s.state.account.day_key) {
    (void)Refresh(u->GetUID(), s, false);
    Reject(u, command);
    return 0;
  }
  MahjongSnapshot next = s.state;
  EngineResult result = EngineResult::InvalidRequest;
  RoundRewardIntent reward;
  if (command == 941) {
    if (request.argument == 1 &&
        (next.game.phase == RoundPhase::Idle || next.game.phase == RoundPhase::Finished ||
        next.game.phase == RoundPhase::Lost ||
        (next.game.phase == RoundPhase::Won &&
          next.game.round == static_cast<unsigned>(rules.max_round)))) {
      next.owner_character = s.character;
      result = BeginApprovedMahjongGame(rules, next.account, &random, next.game);
    } else if (request.argument == next.game.round + 1)
      result = ContinueApprovedMahjongRound(rules, next.account, &random, next.game);
  } else if (command == 942 && request.argument == 0)
    result = DrawMahjong(rules, next.game, &reward);
  else if (command == 943)
    result = DiscardMahjong(request.argument, next.game);
  if (result != EngineResult::Ok && result != EngineResult::NeedsAtomicRewardCommit) {
    Reject(u, command);
    return 0;
  }
  SnapshotBytes before, after;
  if (!EncodeMahjongSnapshot(s.state, before) || !EncodeMahjongSnapshot(next, after)) {
    Reject(u, command);
    return 0;
  }
  db::Message m;
  Header(m, u->GetUID(), s, db::kApplyStep);
  m.command = command;
  m.flags = request.argument;
  std::memcpy(m.before, before.data(), before.size());
  std::memcpy(m.after, after.data(), after.size());
  s.waiting_command = command;
  (void)Submit(s, m, false);
  return 0;
}


void OnDatabaseResult(CUser*u,const db::Message&m){
    if(m.operation==db::kRecordClearIntent){
        const ClearKey key=std::make_tuple(m.server_group,m.account_id,m.run_id);
        auto pending=clear_intents.find(key);if(pending==clear_intents.end())return;
        const db::Message& expected=pending->second.message;
        if(m.magic!=db::kMagic||m.version!=db::kVersion||m.unique_id!=expected.unique_id||
           m.character_id!=expected.character_id||m.session_token!=expected.session_token||m.clear_day_key!=expected.clear_day_key)return;
        if(m.code==db::kDatabaseError){pending->second.last=std::chrono::steady_clock::now()-std::chrono::seconds(2);return;}
        clear_intents.erase(pending);
        for(auto&row:sessions)if(row.second.account==m.account_id&&row.second.group==m.server_group)row.second.mail_signal=true;
        return;
    }
    auto it=sessions.find(m.user_idx);if(it==sessions.end())return;Session&s=it->second;
    if(m.magic!=db::kMagic||m.version!=db::kVersion||m.session_token!=s.lease||m.unique_id!=s.unique||m.account_id!=s.account||m.character_id!=s.character||m.server_group!=s.group||
       m.operation!=s.message.operation||m.expected_revision!=s.message.expected_revision||m.run_id!=s.message.run_id)return;
    s.inflight=false;s.last=std::chrono::steady_clock::now();
    if(m.code==db::kDatabaseError){s.retry=true;return;}
    if(m.code!=db::kOk&&m.code!=db::kPendingMail){
        if(m.operation==db::kLoadAtLogin&&m.code==db::kUnavailable){s.retry=true;return;}
        if(Identity(u,s))Reject(u,s.waiting_command);s.waiting_command=0;s.failed=true;s.loaded=false;s.retry=false;return;}
    MahjongSnapshot loaded;if(!DecodeMahjongSnapshot(m.after,sizeof(m.after),loaded)){s.retry=true;return;}
    s.state=loaded;s.revision=m.revision;s.loaded=true;s.mail_wait=loaded.game.phase==RoundPhase::RewardPending;s.retry=false;
    if(s.disconnected){if(m.operation==db::kClose)sessions.erase(it);return;}
    if(!s.mail_wait){const uint16_t command=s.waiting_command;s.waiting_command=0;Publish(u,s,command);if(m.operation==db::kCreditClear&&Identity(u,s))Count(u,s,true);}
}


void OnProperDungeonClear(CUser* u, uint64_t run, bool eligible) {
  if (!EligibleClear(u) || !Active() || !eligible || !run || !EnsureSession(u))
    return;
  auto it = sessions.find(u->GetUID());
  if (it == sessions.end() || !Identity(u, it->second))
    return;
  int64_t day = 0;
  if (!BusinessDayUtc8At06(std::time(0), day) || day < 0 || day > UINT32_MAX)
    return;
  Session& s = it->second;
  const ClearKey key = std::make_tuple(s.group, s.account, run);
  if (clear_intents.count(key))
    return;
  PendingClear entry;
  Header(entry.message, u->GetUID(), s, db::kRecordClearIntent);
  entry.message.run_id = run;
  entry.message.clear_day_key = static_cast<uint32_t>(day);
  entry.message.flags = 1;
  clear_intents.insert(std::make_pair(key, entry));
  (void)db::QueueClearIntent(entry.message); // No inventory fence or game-step wait.
}


void OnWindowClosed(CUser*u){if(!u)return;auto it=sessions.find(u->GetUID());if(it!=sessions.end()&&Identity(u,it->second)){it->second.waiting_command=941;(void)Close(u->GetUID(),it->second,true);}}
void OnDisconnect(CUser*u){if(!u)return;auto it=sessions.find(u->GetUID());if(it==sessions.end()||!Identity(u,it->second))return;Session&s=it->second;s.disconnected=true;
    if(!s.loaded){sessions.erase(it);return;}if(Close(u->GetUID(),s,false))s.owner=0;else s.retry=true;}
void Tick(){const auto now=std::chrono::steady_clock::now();
    for(auto&row:clear_intents)if(now-row.second.last>=std::chrono::seconds(2)){
        (void)db::QueueClearIntent(row.second.message);row.second.last=now;}
    for(auto&row:sessions){Session&s=row.second;const int uid=row.first;
    if(s.inflight){if(now-s.last>=std::chrono::seconds(2))(void)Submit(s,s.message,s.message.operation==db::kLoadAtLogin||s.message.operation==db::kReconcile);continue;}
    if(s.retry){if(now-s.last>=std::chrono::seconds(2))(void)Submit(s,s.message,s.message.operation==db::kLoadAtLogin||s.message.operation==db::kReconcile);continue;}
    if(!s.loaded)continue;
    int64_t day=0;const bool changed=BusinessDayUtc8At06(std::time(0),day)&&day!=s.state.account.day_key;
    if(s.mail_signal||changed||(s.mail_wait&&now-s.last>=std::chrono::seconds(2))){s.mail_signal=false;(void)Refresh(uid,s,false);}
}}
} // namespace event11_mahjong_runtime
