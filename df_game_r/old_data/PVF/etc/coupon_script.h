#ifndef OLDSRV_OLD_DATA_PVF_ETC_COUPON_SCRIPT_H_
#define OLDSRV_OLD_DATA_PVF_ETC_COUPON_SCRIPT_H_

#include <stddef.h>
#include <stdint.h>

#include <map>

namespace coupon {

struct Key {
    Key();
    Key(int32_t coupon_category, int32_t source_goods_no);

    bool operator<(const Key& other) const;

    int32_t coupon_category;
    int32_t source_goods_no;
};

class CouponScript {
public:
    CouponScript();

    void clear();
    int loadScript(const char* filename);
    bool resolve(int coupon_category,
                 int source_goods_no,
                 int* discounted_goods_no) const;
    size_t size() const;

private:
    std::map<Key, int32_t> discounted_goods_;
};

#if defined(__i386__)
static_assert(sizeof(CouponScript) == 0x18u,
              "coupon script map layout drifted");
#endif

}  // namespace coupon

#endif  // OLDSRV_OLD_DATA_PVF_ETC_COUPON_SCRIPT_H_
