#include "common/types/compiler_symbol.h"
#ifndef OLDSRV_OLD_DATA_PVF_EVENT_ACTION_MAIL_SCRIPT_H_
#define OLDSRV_OLD_DATA_PVF_EVENT_ACTION_MAIL_SCRIPT_H_

#include "old_data/PVF/event/action_send_mail.h"

// IDA_EA: 0x897F147
int importActionMailScript(Action_SendMail* mail)
    __asm__(DNF_COMPILER_SYMBOL("_Z22importActionMailScriptP15Action_SendMail"));

// ExchangeRandomItemReward owns a target-only strict mail grammar.  Keep the
// legacy importer available for other event families whose published PVFs use
// [job], [letter only], or intentionally omit [detail].
int importExchangeRandomItemRewardMailScript(Action_SendMail* mail);

#endif  // OLDSRV_OLD_DATA_PVF_EVENT_ACTION_MAIL_SCRIPT_H_
