#pragma once
#ifdef _WIN32
// The vendor DLL uses MSVC's structure alignment even when the surrounding
// recovered Game objects deliberately use the Linux i386 C++ layout.
#include "windows_mysql_api.hpp"
#endif
