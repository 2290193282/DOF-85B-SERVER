#pragma once
struct sysinfo{long uptime;unsigned long loads[3];unsigned long totalram,freeram,sharedram,bufferram,totalswap,freeswap;unsigned short procs;unsigned short pad;unsigned long totalhigh,freehigh;unsigned mem_unit;char _f[8];};
extern "C" int sysinfo(struct sysinfo*);
