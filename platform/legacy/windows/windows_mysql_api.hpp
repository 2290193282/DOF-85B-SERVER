#pragma once
#include <winsock2.h>
#include <windows.h>
#pragma push_macro("__int64")
#undef __int64
#define __int64 long long __attribute__((aligned(8)))
#pragma pack(push,8)
#pragma ms_struct on
#include DNF_WINDOWS_MYSQL_HEADER
#pragma ms_struct reset
#pragma pack(pop)
#pragma pop_macro("__int64")
#include <cstring>
// The bundled 6.1 client predates the installed server's TLS versions. Only
// numeric loopback connections without an explicit TLS request use plain TCP.
// Other hosts retain the vendor client's TLS policy.
inline MYSQL* dnf_windows_mysql_real_connect(MYSQL* handle,const char* host,
    const char* user,const char* password,const char* database,unsigned int port,
    const char* unix_socket,unsigned long flags){
    if(host&&!(flags&CLIENT_SSL)&&(!std::strcmp(host,"127.0.0.1")||!std::strcmp(host,"::1"))){
        mysql_ssl_mode mode=SSL_MODE_DISABLED;
        if(mysql_options(handle,MYSQL_OPT_SSL_MODE,&mode))return nullptr;
        // Legacy schema uses zero dates as disabled schedules. Preserve strict
        // write checking while permitting those existing DATE values locally.
        if(mysql_options(handle,MYSQL_INIT_COMMAND,
            "SET SESSION sql_mode=REPLACE(REPLACE(@@SESSION.sql_mode,'NO_ZERO_IN_DATE',''),'NO_ZERO_DATE','')"))return nullptr;
    }
    return ::mysql_real_connect(handle,host,user,password,database,port,unix_socket,flags);
}
#define mysql_real_connect dnf_windows_mysql_real_connect
