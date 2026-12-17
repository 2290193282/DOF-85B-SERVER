#ifndef CN12_GM_WEB_NATIVE_SESSION_AUTHORITY_H_
#define CN12_GM_WEB_NATIVE_SESSION_AUTHORITY_H_

#include <cstddef>
#include <stdint.h>

class CUser;

namespace gm_web_job {

// Parse only the bounded server-authenticated member_info.user_id field.
// Browser account names and CUser::GetUID() (slot/increment routing ID) are
// not accounts.UID. The worker must still confirm the BINARY account join.
bool ParseAuthenticatedAccountUid(const char*, size_t capacity, uint64_t&);
bool ResolveNativeAuthenticatedUid(CUser*, uint64_t&);

}  // namespace gm_web_job
#endif
