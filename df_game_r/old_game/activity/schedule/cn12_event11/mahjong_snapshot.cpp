#include "mahjong_snapshot.h"
#include <map>
#include <cstring>
#include <algorithm>

namespace event11_special {
namespace {
bool ValidTile(unsigned t){return (t>=11&&t<=19)||(t>=21&&t<=29)||(t>=31&&t<=39);}
struct Cursor {
    SnapshotBytes bytes;std::size_t at;bool ok;
    Cursor():bytes(),at(0),ok(true){bytes.fill(0);}
    void Put(std::uint64_t n,unsigned count){for(unsigned i=0;i<count;++i){if(at>=bytes.size()){ok=false;return;}bytes[at++]=static_cast<std::uint8_t>(n>>(8*i));}}
    std::uint64_t Get(unsigned count){std::uint64_t n=0;for(unsigned i=0;i<count;++i){if(at>=bytes.size()){ok=false;return 0;}n|=std::uint64_t(bytes[at++])<<(8*i);}return n;}
    void PutVector(const std::vector<std::uint8_t>& v,unsigned capacity){Put(v.size(),4);for(unsigned i=0;i<capacity;++i)Put(i<v.size()?v[i]:0,1);}
    void GetVector(std::vector<std::uint8_t>& v,unsigned capacity){const auto n=Get(4);if(n>capacity){ok=false;return;}v.clear();for(unsigned i=0;i<capacity;++i){const auto x=Get(1);if(i<n)v.push_back(static_cast<std::uint8_t>(x));else if(x)ok=false;}}
};
std::int64_t Signed64(std::uint64_t n){std::int64_t v;std::memcpy(&v,&n,8);return v;}
}
bool ValidateMahjongSnapshot(const MahjongSnapshot& s) {
    const MahjongAccountDay& a=s.account;const RoundState& g=s.game;
    if(!a.account_id||a.day_key<0||a.day_key>UINT32_MAX||a.proper_clears>15||a.earned_games>5||
       a.earned_games!=a.proper_clears/3||a.started_games>a.earned_games||
       a.available_games!=a.earned_games-a.started_games)return false;
    const int phase=static_cast<int>(g.phase),end=static_cast<int>(g.end_reason),deferred=static_cast<int>(g.deferred_end_reason);
    if(phase<0||phase>6||end<0||end>5||deferred<0||deferred>5||
       (g.reward_intent_mask&~7U)||(g.reward_committed_mask&~g.reward_intent_mask))return false;
    if(g.phase==RoundPhase::Idle)return !s.owner_character&&g.round==0&&g.hand.empty()&&
        g.discards.empty()&&g.draw_order.empty()&&g.reward_intent_mask==0&&g.reward_committed_mask==0;
    if(!s.owner_character||g.game.account_id!=a.account_id||g.game.day_key<0||g.game.day_key>a.day_key||
       g.game.ordinal<1||g.game.ordinal>5||g.round<1||g.round>3||g.available_games>5||
       (g.game.day_key==a.day_key&&g.game.ordinal>a.started_games)||g.exchange_left>13||
       g.draw_order.size()!=81||g.draw_cursor>81||g.discards.size()>81||
       (g.hand.size()!=13&&g.hand.size()!=14))return false;
    if(g.game.day_key<a.day_key&&g.phase!=RoundPhase::RewardPending&&g.phase!=RoundPhase::Finished)return false;
    const unsigned bit=1U<<(g.round-1);
    if(g.phase==RoundPhase::RewardPending) {
        if(!(g.reward_intent_mask&bit)||(g.reward_committed_mask&bit)||
           g.reward_intent_mask!=(g.reward_committed_mask|bit))return false;
    } else if(g.reward_intent_mask!=g.reward_committed_mask)return false;
    if(g.phase==RoundPhase::Won&&!(g.reward_committed_mask&bit))return false;
    if((g.phase==RoundPhase::Won||g.phase==RoundPhase::RewardPending)&&
       (g.pending_reward.item!=10004875||g.pending_reward.count!=g.round||g.hand.size()!=14))return false;
    if(g.phase==RoundPhase::AwaitDraw&&g.hand.size()!=13)return false;
    if(g.phase==RoundPhase::AwaitDiscard&&g.hand.size()!=14)return false;
    std::map<unsigned,unsigned> counts;
    for(auto tile:g.npc)if(tile<0||!ValidTile(static_cast<unsigned>(tile))||++counts[static_cast<unsigned>(tile)]>4)return false;
    for(auto tile:g.hand)if(!ValidTile(tile)||++counts[tile]>4)return false;
    for(auto tile:g.discards)if(!ValidTile(tile)||++counts[tile]>4)return false;
    for(unsigned i=0;i<g.draw_order.size();++i) {
        if(!ValidTile(g.draw_order[i]))return false;
        if(i>=g.draw_cursor&&++counts[g.draw_order[i]]>4)return false;
    }
    if(counts.size()!=27)return false;
    for(auto row:counts)if(row.second!=4)return false;
    GroupDecomposition expected;
    return BestEventGroups(g.hand,expected)&&expected.groups==g.decomposition.groups&&
        expected.used_tiles==g.decomposition.used_tiles&&expected.flags==g.decomposition.flags;
}
bool EncodeMahjongSnapshot(const MahjongSnapshot& s,SnapshotBytes& out) {
    if(!ValidateMahjongSnapshot(s))return false;
    Cursor c;const MahjongAccountDay& a=s.account;const RoundState& g=s.game;
    c.Put(1,4);c.Put(s.owner_character,4);c.Put(a.account_id,4);c.Put(static_cast<std::uint64_t>(a.day_key),8);
    c.Put(a.proper_clears,4);c.Put(a.earned_games,4);c.Put(a.available_games,4);c.Put(a.started_games,4);
    c.Put(static_cast<unsigned>(g.phase),4);c.Put(g.round,4);c.Put(g.available_games,4);c.Put(g.exchange_left,4);c.Put(g.draw_cursor,4);
    c.Put(g.game.account_id,4);c.Put(static_cast<std::uint64_t>(g.game.day_key),8);c.Put(g.game.ordinal,4);
    c.Put(g.reward_intent_mask,4);c.Put(g.reward_committed_mask,4);c.Put(g.pending_reward.item,4);c.Put(g.pending_reward.count,4);
    c.Put(static_cast<unsigned>(g.end_reason),4);c.Put(static_cast<unsigned>(g.deferred_end_reason),4);
    for(auto tile:g.npc)c.Put(static_cast<std::uint32_t>(tile),4);
    c.PutVector(g.hand,14);c.PutVector(g.discards,81);c.PutVector(g.draw_order,81);
    c.Put(g.decomposition.groups,4);c.Put(g.decomposition.used_tiles,4);
    for(auto flag:g.decomposition.flags)c.Put(flag,1);
    if(!c.ok)return false;out=c.bytes;return true;
}
bool DecodeMahjongSnapshot(const std::uint8_t* data,std::size_t size,MahjongSnapshot& out) {
    if(!data||size!=kMahjongSnapshotBytes)return false;
    Cursor c;std::copy(data,data+size,c.bytes.begin());MahjongSnapshot s;
    if(c.Get(4)!=1)return false;
    s.owner_character=static_cast<std::uint32_t>(c.Get(4));
    MahjongAccountDay& a=s.account;RoundState& g=s.game;
    a.account_id=static_cast<std::uint32_t>(c.Get(4));a.day_key=Signed64(c.Get(8));
    a.proper_clears=static_cast<unsigned>(c.Get(4));a.earned_games=static_cast<unsigned>(c.Get(4));
    a.available_games=static_cast<unsigned>(c.Get(4));a.started_games=static_cast<unsigned>(c.Get(4));
    g.phase=static_cast<RoundPhase>(c.Get(4));g.round=static_cast<unsigned>(c.Get(4));
    g.available_games=static_cast<unsigned>(c.Get(4));g.exchange_left=static_cast<unsigned>(c.Get(4));g.draw_cursor=static_cast<unsigned>(c.Get(4));
    g.game.account_id=static_cast<std::uint32_t>(c.Get(4));g.game.day_key=Signed64(c.Get(8));g.game.ordinal=static_cast<unsigned>(c.Get(4));
    g.reward_intent_mask=static_cast<unsigned>(c.Get(4));g.reward_committed_mask=static_cast<unsigned>(c.Get(4));
    g.pending_reward.item=static_cast<std::uint32_t>(c.Get(4));g.pending_reward.count=static_cast<std::uint32_t>(c.Get(4));
    g.end_reason=static_cast<EndReason>(c.Get(4));g.deferred_end_reason=static_cast<EndReason>(c.Get(4));
    for(auto& tile:g.npc)tile=static_cast<std::int32_t>(c.Get(4));
    c.GetVector(g.hand,14);c.GetVector(g.discards,81);c.GetVector(g.draw_order,81);
    g.decomposition.groups=static_cast<unsigned>(c.Get(4));g.decomposition.used_tiles=static_cast<unsigned>(c.Get(4));
    for(auto& flag:g.decomposition.flags)flag=static_cast<std::uint8_t>(c.Get(1));
    while(c.at<c.bytes.size())if(c.Get(1)!=0)return false;
    if(!c.ok||!ValidateMahjongSnapshot(s))return false;
    SnapshotBytes canonical;if(!EncodeMahjongSnapshot(s,canonical)||canonical!=c.bytes)return false;
    out=s;return true;
}
} // namespace event11_special
