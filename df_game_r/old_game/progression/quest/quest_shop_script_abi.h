#ifndef OLDSRV_GLOBAL_QUEST_SHOP_SCRIPT_ABI_H_
#define OLDSRV_GLOBAL_QUEST_SHOP_SCRIPT_ABI_H_


// Declaration-only A/public bridge to the B-owned stQuestShop value.
// IDA_EA: 0x83710D4
// IDA_NAME: _ZN11stQuestShopC2Ev
// IDA_EA: 0x837D07A
// IDA_NAME: _ZN11stQuestShopD2Ev
// CDataManager embeds this object at old offset +0x6398.  The DNF12 value is
// 0x3B0 bytes (legacy 0x39C plus 0x14); the canonical B layout owns the
// resulting cumulative offset update.
struct stQuestShop;


#endif  // OLDSRV_GLOBAL_QUEST_SHOP_SCRIPT_ABI_H_
