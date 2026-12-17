#pragma once
#include <cerrno>
#include <sys/stat.h>
#include <cstdio>
#ifdef _WIN32
#include <direct.h>
#include "dnf/platform/network.hpp"
#include <windows.h>
#endif
namespace dnf { namespace platform {
inline bool ReplaceFile(const char* source, const char* target) {
#ifdef _WIN32
    if (MoveFileExA(source, target, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    errno = EACCES;
    return false;
#else
    return std::rename(source, target) == 0;
#endif
}
inline bool MakeDirectory(const char* path) {
#ifdef _WIN32
    if (::_mkdir(path) == 0) return true;
#else
    if (::mkdir(path, 0755) == 0) return true;
#endif
    if (errno != EEXIST) return false;
    struct stat info;
    return ::stat(path, &info) == 0 && (info.st_mode & S_IFMT) == S_IFDIR;
}
} }
