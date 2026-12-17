#ifndef OLDSRV_OLD_GAME_QUEST_SKILL_ITEM_MAKING_SKILL_H_
#define OLDSRV_OLD_GAME_QUEST_SKILL_ITEM_MAKING_SKILL_H_

#include "old_game/player/core/charac_expand_cdata.h"

#include <stdint.h>


class CMTRand;
class CStackableItem;
class CUser;
class PacketBuf;
class CItemMakingSkill;
enum ENUM_ITEM_MAKING_TYPE : int;

// A detached, single-use projection for NOTI_GAIN_ITEM_MAKING_SKILL_POINT.
// It deliberately lives outside CItemMakingSkill so the persisted 0x20 object
// keeps its recovered ABI while compound-item owners can compose this change
// with their inventory transaction.
struct PreparedItemMakingSkillPoint {
    PreparedItemMakingSkillPoint();
    ~PreparedItemMakingSkillPoint();

    void Reset();

    CUser* owner;
    CItemMakingSkill* skill_owner;
    PacketBuf* notification;
    int expected_account_id;
    int expected_character_number;
    int expected_unique_id;
    int expected_user_state;
    int expected_character_level;
    int type;
    int reason;
    uint32_t random_sample;
    int16_t initial_point;
    int16_t final_point;
    int16_t gained_point;
    bool should_alter;
    bool prepared;
    bool committed;
    bool published;

private:
    PreparedItemMakingSkillPoint(const PreparedItemMakingSkillPoint&);
    PreparedItemMakingSkillPoint& operator=(
        const PreparedItemMakingSkillPoint&);
};

// IDA unit: 08_quest_skill_growth/CItemMakingSkill.  This is the persisted
// character expansion in slot 10; the derived object reuses CData's tail
// padding exactly as the old i386 ABI does.
class CItemMakingSkill : public charac_expand::CData {
public:
    CItemMakingSkill();
    virtual ~CItemMakingSkill();

    virtual bool loadData(CUser* user, char* data);
    virtual void getData(char* data) const;

    void GainItemMakingSkillPoint(const CStackableItem* item, CUser* user);
    bool PrepareItemMakingSkillPoint(
        const CStackableItem* item,
        CUser* user,
        PreparedItemMakingSkillPoint& plan);
    bool VerifyItemMakingSkillPoint(
        CUser* user,
        const PreparedItemMakingSkillPoint& plan) const;
    bool CommitItemMakingSkillPoint(
        CUser* user,
        PreparedItemMakingSkillPoint& plan);
    bool PublishItemMakingSkillPoint(
        CUser* user,
        PreparedItemMakingSkillPoint& plan) const;
    void UpSkillLevel(ENUM_ITEM_MAKING_TYPE type, int point, CUser* user);
    int Send_ItemMakingSkillList(CUser* user) const;
    int GetPrevExpGap(int level);
    int GetSkillLevel(ENUM_ITEM_MAKING_TYPE type, CUser* user) const;
    int GetItemMakingSkillLevel(const CStackableItem* item, CUser* user);
    int SetItemMakingSkillPoint(int type, int point, CUser* user);

protected:
    virtual int _saveData(CUser* user);
    virtual int _reset();

private:
    int16_t item_making_skill_[11];  // IDA +0x06..+0x1b
    CMTRand* random_;                // IDA +0x1c
};

static_assert(sizeof(CItemMakingSkill) == 0x20u,
              "CItemMakingSkill IDA ABI size must stay 0x20");

#endif  // OLDSRV_OLD_GAME_QUEST_SKILL_ITEM_MAKING_SKILL_H_
