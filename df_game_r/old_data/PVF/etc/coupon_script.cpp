#include "old_data/PVF/etc/coupon_script.h"

#include <string>
#include <utility>

#include "old_data/PVF/common/rdar_script.h"

namespace coupon {

Key::Key() : coupon_category(0), source_goods_no(0) {}

Key::Key(int32_t category, int32_t goods_no)
    : coupon_category(category), source_goods_no(goods_no) {}

bool Key::operator<(const Key& other) const {
    return coupon_category < other.coupon_category ||
           (coupon_category == other.coupon_category &&
            source_goods_no < other.source_goods_no);
}

CouponScript::CouponScript() : discounted_goods_() {}

void CouponScript::clear() {
    discounted_goods_.clear();
}

int CouponScript::loadScript(const char* filename) {
    if (!filename || !loadRDARScriptFile("", filename)) {
        return 0;
    }

    std::string tag;
    if (ScanType(tag, true) != 1 || tag != "[coupon]") {
        return 0;
    }

    std::map<Key, int32_t> parsed;
    for (size_t index = 0u; index < 639u; ++index) {
        bool success = false;
        const int category = ScanInt(&success);
        if (!success || category <= 0) {
            return 0;
        }
        const int source_goods_no = ScanInt(&success);
        if (!success || source_goods_no <= 0) {
            return 0;
        }
        const int discounted_goods_no = ScanInt(&success);
        if (!success || discounted_goods_no <= 0 ||
            !parsed.insert(std::make_pair(
                 Key(category, source_goods_no), discounted_goods_no)).second) {
            return 0;
        }
    }

    int token_type = -1;
    int token_value = 0;
    std::string token_text;
    if (ScanAnyData(token_type, token_text, token_value, true) ||
        parsed.size() != 639u) {
        return 0;
    }

    discounted_goods_.swap(parsed);
    return 1;
}

bool CouponScript::resolve(int coupon_category,
                           int source_goods_no,
                           int* discounted_goods_no) const {
    if (!discounted_goods_no) {
        return false;
    }
    const std::map<Key, int32_t>::const_iterator found =
        discounted_goods_.find(Key(coupon_category, source_goods_no));
    if (found == discounted_goods_.end()) {
        return false;
    }
    *discounted_goods_no = found->second;
    return true;
}

size_t CouponScript::size() const {
    return discounted_goods_.size();
}

}  // namespace coupon
