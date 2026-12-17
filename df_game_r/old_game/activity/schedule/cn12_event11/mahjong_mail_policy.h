#pragma once
#include "mahjong_engine.h"
namespace event11_special {
enum { kSpecialDbSignal=808, kSpecialFenceKind=10, kSpecialMailConsumer=5,
       kNativeMailRequestBytes=364 };
struct MahjongMailPlan {
    std::array<std::uint8_t,16> token{};
    std::array<std::uint8_t,kNativeMailRequestBytes> request{};
};
// 128-bit collision-free tuple encoding, not a truncated hash:
// "MJ11", account u32le, business-day u32le, game u8, round u8, group u16le.
bool BuildMahjongMailToken(const GameKey&,unsigned round,int server_group,
                           std::array<std::uint8_t,16>&);
bool ReadMahjongMailToken(const std::array<std::uint8_t,16>&,GameKey&,
                          unsigned& round,int& server_group);
// Native SIG_MAILBOX_SEND_NEW_MAIL::Request exact bytes. No time-dependent
// expiration, fresh GUID, character name or random value is generated here.
bool BuildMahjongMailPlan(const RoundRewardIntent&,std::uint32_t receiver_character,
                          int server_group,MahjongMailPlan&);
bool ValidateMahjongMailPlan(const MahjongMailPlan&);
} // namespace event11_special
