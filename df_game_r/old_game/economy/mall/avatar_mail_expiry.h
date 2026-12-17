#ifndef OLDSRV_AVATAR_MAIL_EXPIRY_H_
#define OLDSRV_AVATAR_MAIL_EXPIRY_H_
#include <stdint.h>
#include <limits.h>
namespace avatar_mail_expiry {
inline bool Resolve(int period_days, uint32_t now, uint32_t& absolute_expiry) {
    if (period_days < 0 || !now || now > INT_MAX) return false;
    if (period_days == 0 || period_days == 365) {
        absolute_expiry=0;return true;
    }
    const uint64_t value=uint64_t(now)+uint64_t(period_days)*86400u;
    if (value > INT_MAX) return false;
    absolute_expiry=static_cast<uint32_t>(value);return true;
}
}
#endif
