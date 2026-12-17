#pragma once
#include <cstdint>
#include <string>
namespace dnf { namespace tss {
std::string TranslatePath(const char*);
void* ResolveFileImport(const char*);
void* ResolveThreadImport(const char*);
void* ResolveNetworkImport(const char*);
#pragma pack(push,4)
struct GlibcTimespec{std::int32_t sec,nsec;};
struct GlibcStat32{
    std::uint64_t dev;std::uint16_t pad1;std::uint16_t align1;std::uint32_t ino,mode,nlink,uid,gid;
    std::uint64_t rdev;std::uint16_t pad2;std::uint16_t align2;std::int32_t size,blksize;std::uint32_t blocks;
    GlibcTimespec atime,mtime,ctime;std::uint32_t unused[2];
};
struct GlibcStat64{
    std::uint64_t dev;std::uint32_t pad1,old_ino,mode,nlink,uid,gid;
    std::uint64_t rdev;std::uint32_t pad2;std::int64_t size;std::int32_t blksize;std::int64_t blocks;
    GlibcTimespec atime,mtime,ctime;std::uint64_t ino;
};
struct GlibcDirent64{std::uint64_t ino;std::int64_t offset;std::uint16_t reclen;std::uint8_t type;char name[256];};
struct GlibcTm{std::int32_t sec,min,hour,mday,mon,year,wday,yday,isdst,gmtoff;const char* zone;};
#pragma pack(pop)
static_assert(sizeof(GlibcStat32)==88&&sizeof(GlibcStat64)==96&&sizeof(GlibcDirent64)==276&&sizeof(GlibcTm)==44,"glibc i386 data ABI");
} }
