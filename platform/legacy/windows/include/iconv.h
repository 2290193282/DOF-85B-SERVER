#pragma once
#include <stddef.h>
typedef void* iconv_t;
extern "C" iconv_t iconv_open(const char*,const char*);
extern "C" size_t iconv(iconv_t,char**,size_t*,char**,size_t*);
extern "C" int iconv_close(iconv_t);
