#ifndef OLDSRV_COMPOUND_AVATAR_ERROR_BOUNDARY_H_
#define OLDSRV_COMPOUND_AVATAR_ERROR_BOUNDARY_H_

enum ENUM_ERROR : int;

namespace compound_avatar_error_boundary {

// CMD99's business owner reports validation failures by throwing ENUM_ERROR.
// Keep that narrow domain exception inside the command dispatcher; unrelated
// C++ exceptions still propagate instead of being disguised as item errors.
template <typename Operation, typename ErrorHandler>
bool Invoke(Operation operation, ErrorHandler error_handler) {
    try {
        operation();
        return true;
    } catch (ENUM_ERROR error) {
        error_handler(error);
        return false;
    }
}

}  // namespace compound_avatar_error_boundary

#endif  // OLDSRV_COMPOUND_AVATAR_ERROR_BOUNDARY_H_
