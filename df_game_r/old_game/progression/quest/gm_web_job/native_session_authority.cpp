#include "old_game/progression/quest/gm_web_job/native_session_authority.h"
#include "old_game/player/core/cuser.h"

#include <cstring>
#include <limits>

namespace gm_web_job {


bool ParseAuthenticatedAccountUid(const char* value, size_t capacity, uint64_t& output) {
  output = 0;
  if (!value || !capacity || capacity > 21u || value[0] < '1' || value[0] > '9') return false;
  const char* end = static_cast<const char*>(std::memchr(value, 0, capacity));
  if (!end) return false;
  uint64_t parsed = 0;
  for (const char* current = value; current != end; ++current) {
    if (*current < '0' || *current > '9') return false;
    const uint64_t digit = static_cast<uint64_t>(*current - '0');
    if (parsed > (std::numeric_limits<uint64_t>::max() - digit) / 10u) return false;
    parsed = parsed * 10u + digit;
  }
  if (!parsed) return false;
  output = parsed;
  return true;
}


bool ResolveNativeAuthenticatedUid(CUser* user, uint64_t& output) {
  output = 0;
  // The sole set_acc_info caller is Inter_LoginInfo after a successful
  // SIG_LOGIN_DATA, using member_id plus LOGIN_QUERY's member_info.user_id.
  // The current CUser field is 21 bytes; do not strlen an unbounded pointer.
  return user && user->get_state() >= 2 && user->get_acc_id() > 0 &&
      ParseAuthenticatedAccountUid(user->get_acc_name(), 21u, output);
}


}  // namespace gm_web_job
