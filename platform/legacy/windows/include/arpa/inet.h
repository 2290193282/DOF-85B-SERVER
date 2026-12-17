#pragma once
#include "socket_api.hpp"
#include <netinet/in.h>
extern "C" int inet_aton(const char*,struct in_addr*) DNF_LINK(inet_aton);
