#pragma once
#include "socket_api.hpp"
#undef FIONBIO
#undef FIONREAD
#define FIONBIO 0x5421
#define FIONREAD 0x541b
extern "C" int ioctl(int,unsigned long,...) DNF_LINK(ioctl);
