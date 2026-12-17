#include "old_game/world/region/collision_detection_runtime.h"

namespace collision_detection {

// IDA_EA: 0x85CB444
// IDA_NAME: _ZN19collision_detection5PointC2Eii
// DEMANGLED: collision_detection::Point::Point(int,int)
Point::Point(int x_value, int y_value)
    : x(x_value),
      y(y_value) {}

// IDA_EA: 0x85CB45A
// IDA_NAME: _ZN19collision_detection9RectangleC2Ev
// DEMANGLED: collision_detection::Rectangle::Rectangle(void)
Rectangle::Rectangle()
    : Point(0, 0),
      width(0),
      height(0) {}

// IDA_EA: 0x85CB492
// IDA_NAME: _ZNK19collision_detection9Rectangle7includeERKS0_
// DEMANGLED: collision_detection::Rectangle::include(collision_detection::Rectangle const&)const
bool Rectangle::include(const Rectangle& rhs) const {
    if (width < 0 || height < 0 || rhs.width < 0 || rhs.height < 0) {
        return false;
    }

    // Axis overlap is symmetric and also detects complete containment.  The
    // old four-corner test missed a larger rectangle surrounding this one.
    const long long left = x;
    const long long right = left + width;
    const long long top = y;
    const long long bottom = top + height;
    const long long rhs_left = rhs.x;
    const long long rhs_right = rhs_left + rhs.width;
    const long long rhs_top = rhs.y;
    const long long rhs_bottom = rhs_top + rhs.height;
    return left <= rhs_right && rhs_left <= right &&
           top <= rhs_bottom && rhs_top <= bottom;
}

}  // namespace collision_detection
