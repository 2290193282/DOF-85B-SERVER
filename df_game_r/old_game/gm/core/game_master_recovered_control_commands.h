#ifndef OLDSRV_OLD_GAME_GM_RECOVERED_CONTROL_COMMANDS_H_
#define OLDSRV_OLD_GAME_GM_RECOVERED_CONTROL_COMMANDS_H_

#include "old_game/gm/core/game_master_runtime_abi.h"

namespace game_master {

// Donor GmRegister/CGameMasterMgr.inc registers these existing owner controls
// at numeric keys 39, 40, 121, 109 and 119.  They use the current typed
// gameplay owners; the authenticated dispatcher still owns request admission.
class CReselectDailyQuestCmd : public CCommand {
public:
    virtual void execute();  // 0x84AB4F2
};

class CResetTrainingQuestCmd : public CCommand {
public:
    virtual void execute();  // 0x84AB508
};

class CCraneNeedMaterial : public CCommand {
public:
    virtual void execute();  // 0x84B0626
};

class CChoiceItem : public CCommand {
public:
    CChoiceItem();
    virtual void parse();    // 0x84B0A34
    virtual void execute();  // 0x84B0A6E

private:
    unsigned int item_id_;  // +0x08, assigned by every parse
};

class CIndependentDropByForce : public CCommand {
public:
    CIndependentDropByForce();
    virtual void parse();    // 0x84B1F8C
    virtual void execute();  // 0x84B1FDA

private:
    bool force_drop_enabled_;  // +0x08, assigned by every parse
};

#if defined(__i386__)
static_assert(sizeof(CReselectDailyQuestCmd) == 0x08u,
              "CReselectDailyQuestCmd must retain its original object size");
static_assert(sizeof(CResetTrainingQuestCmd) == 0x08u,
              "CResetTrainingQuestCmd must retain its original object size");
static_assert(sizeof(CCraneNeedMaterial) == 0x08u,
              "CCraneNeedMaterial must retain its original object size");
static_assert(sizeof(CChoiceItem) == 0x0cu,
              "CChoiceItem must retain its original object size");
static_assert(sizeof(CIndependentDropByForce) == 0x0cu,
              "CIndependentDropByForce must retain its original object size");
#endif

}  // namespace game_master

#endif  // OLDSRV_OLD_GAME_GM_RECOVERED_CONTROL_COMMANDS_H_
