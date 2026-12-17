#ifndef OLDSRV_OLD_DATA_LOGIN_INTER_RETURNS_INTER_GUILD_NOTIFICATION_RETURN_DISPATCHERS_H_
#define OLDSRV_OLD_DATA_LOGIN_INTER_RETURNS_INTER_GUILD_NOTIFICATION_RETURN_DISPATCHERS_H_

#include "old_data/db/legacy_dispatch/sig_dispatcher.h"

class CUser;

class Inter_ReplyGuildLetter : public ISigDispatcher { public: Inter_ReplyGuildLetter(); virtual ~Inter_ReplyGuildLetter(); virtual int dispatch_sig(CUser*, char*, int); };

#if defined(__i386__)
static_assert(sizeof(Inter_ReplyGuildLetter) == 0x04u, "Inter_ReplyGuildLetter must retain the original base-only ABI");
#endif

#endif  // OLDSRV_OLD_DATA_LOGIN_INTER_RETURNS_INTER_GUILD_NOTIFICATION_RETURN_DISPATCHERS_H_
