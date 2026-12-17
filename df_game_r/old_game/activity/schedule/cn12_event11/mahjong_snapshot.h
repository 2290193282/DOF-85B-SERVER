#pragma once
#include "mahjong_engine.h"
namespace event11_special {
enum { kMahjongSnapshotBytes=512 };
struct MahjongSnapshot {
    std::uint32_t owner_character=0;
    MahjongAccountDay account;
    RoundState game;
};
typedef std::array<std::uint8_t,kMahjongSnapshotBytes> SnapshotBytes;
// Canonical pointer-free snapshot with zero reserved tail, exact length, valid
// 108-tile conservation and reward-pending/confirmed phase relationships.
bool ValidateMahjongSnapshot(const MahjongSnapshot&);
bool EncodeMahjongSnapshot(const MahjongSnapshot&,SnapshotBytes&);
bool DecodeMahjongSnapshot(const std::uint8_t*,std::size_t,MahjongSnapshot&);
} // namespace event11_special
