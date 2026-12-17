#pragma once
#include <stdint.h>
#ifdef _WIN32
extern "C" __declspec(dllimport) int dnf_nx_encode_cash_utf16(const uint16_t*,unsigned,char*,unsigned,uint32_t,uint32_t*);
#endif
