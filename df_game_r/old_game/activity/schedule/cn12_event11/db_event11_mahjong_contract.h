#pragma once
#include "mahjong_snapshot.h"
#include <stdint.h>
namespace event11_mahjong_db {
enum { kSignal=808,kFenceKind=10,kMagic=0x314A4D45,kVersion=1 };
enum Operation { kLoadAtLogin=1,kApplyStep=2,kCreditClear=3,kClose=4,kReconcile=5,kRecordClearIntent=6 };
enum Code { kOk=0,kDatabaseError=1,kConflict=2,kUnavailable=3,kPendingMail=4 };
#pragma pack(push,1)
struct Message {
    uint32_t magic,version,operation,code;
    int32_t user_idx,server_group;
    uint32_t unique_id,account_id,character_id;
    uint64_t session_token,expected_revision,revision,run_id;
    uint32_t clear_day_key;
    uint16_t command,flags;
    uint8_t before[event11_special::kMahjongSnapshotBytes];
    uint8_t after[event11_special::kMahjongSnapshotBytes];
};
#pragma pack(pop)
static_assert(sizeof(Message)==1100,"Mahjong DB pointer-free frame");
static_assert(sizeof(Message)+8<2048,"Mahjong fence10 payload bound");
}
