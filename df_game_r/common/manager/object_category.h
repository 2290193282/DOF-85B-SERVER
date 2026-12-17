#ifndef OLDSRV_COMMON_MANAGER_OBJECT_CATEGORY_H_
#define OLDSRV_COMMON_MANAGER_OBJECT_CATEGORY_H_

// Shared object-category ABI.  The client category table contains values
// 0..44; lookup failure is represented by the first value past that table.
enum ENUM_OBJECT_CATEGORY {
    OBJECT_CATEGORY_NON_ATTRACTION = 44,
    OBJECT_CATEGORY_COUNT = 45,
    OBJECT_CATEGORY_INVALID = OBJECT_CATEGORY_COUNT
};

#endif  // OLDSRV_COMMON_MANAGER_OBJECT_CATEGORY_H_
