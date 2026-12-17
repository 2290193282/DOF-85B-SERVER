#pragma once
#include_next <dirent.h>
#ifdef __cplusplus
extern "C" {
#endif
int alphasort(const struct dirent**,const struct dirent**);
int scandir(const char*,struct dirent***,int(*)(const struct dirent*),int(*)(const struct dirent**,const struct dirent**));
int readdir_r(DIR*,struct dirent*,struct dirent**);
#ifdef __cplusplus
}
#endif
