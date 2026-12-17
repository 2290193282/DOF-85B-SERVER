#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <GeoIP.h>
#include <regex.h>
#include <mysql.h>
#include <zlib.h>

#define GET(module,name,type) type name=(type)GetProcAddress(module,#name);if(!name){fprintf(stderr,"missing %s\n",#name);return 1;}
typedef GeoIP* (__cdecl *GeoOpen)(const char*,int);
typedef const char* (__cdecl *GeoCountry)(GeoIP*,const char*);
typedef void (__cdecl *GeoClose)(GeoIP*);
typedef int (__cdecl *RegCompile)(regex_t*,const char*,int);
typedef int (__cdecl *RegExec)(const regex_t*,const char*,size_t,regmatch_t*,int);
typedef void (__cdecl *RegFree)(regex_t*);
typedef MYSQL* (__stdcall *MysqlInit)(MYSQL*);
typedef void (__stdcall *MysqlClose)(MYSQL*);
typedef unsigned long (__stdcall *MysqlVersion)(void);
typedef int (__stdcall *MysqlOptions)(MYSQL*,enum mysql_option,const void*);
typedef MYSQL* (__stdcall *MysqlConnect)(MYSQL*,const char*,const char*,const char*,const char*,unsigned,const char*,unsigned long);
typedef unsigned (__stdcall *MysqlErrno)(MYSQL*);
typedef int (__cdecl *ZCompress)(Bytef*,uLongf*,const Bytef*,uLong,int);
typedef int (__cdecl *ZUncompress)(Bytef*,uLongf*,const Bytef*,uLong);
static HMODULE load(const char* directory,const char* name){char path[32768];snprintf(path,sizeof(path),"%s/%s",directory,name);HMODULE m=LoadLibraryA(path);if(!m)fprintf(stderr,"load %s error=%lu\n",name,GetLastError());return m;}
int main(int argc,char** argv){
    if(argc!=3)return 2;SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    HMODULE geo=load(argv[1],"GeoIP.dll"),rx=load(argv[1],"libgnurx-0.dll"),mysql=load(argv[1],"libmysql.dll"),z=load(argv[1],"zlib1.dll");if(!geo||!rx||!mysql||!z)return 1;
    GET(geo,GeoIP_open,GeoOpen);GET(geo,GeoIP_country_code_by_addr,GeoCountry);GET(geo,GeoIP_delete,GeoClose);
    GeoIP* database=GeoIP_open(argv[2],GEOIP_MEMORY_CACHE);if(!database)return 1;
    const char* addresses[]={"1.1.1.1","8.8.8.8","114.114.114.114","223.5.5.5","127.0.0.1","10.0.0.1","255.255.255.255","192.0.2.1","91.198.174.192","208.80.154.224"};
    for(unsigned i=0;i<sizeof(addresses)/sizeof(addresses[0]);++i){const char* country=GeoIP_country_code_by_addr(database,addresses[i]);printf("geoip %s %s\n",addresses[i],country?country:"--");}GeoIP_delete(database);
    GET(rx,regcomp,RegCompile);GET(rx,regexec,RegExec);GET(rx,regfree,RegFree);
    regex_t pattern;regmatch_t found[3];if(regcomp(&pattern,"^([a-z]+)-([0-9]+)$",REG_EXTENDED|REG_ICASE))return 1;
    if(regexec(&pattern,"Game-123",3,found,0)||found[1].rm_so!=0||found[1].rm_eo!=4||found[2].rm_so!=5||found[2].rm_eo!=8)return 1;
    if(regexec(&pattern,"!invalid",0,NULL,0)!=REG_NOMATCH)return 1;regfree(&pattern);if(regcomp(&pattern,"[",REG_EXTENDED)==0){regfree(&pattern);return 1;}puts("regex capture/case/rejection passed");
    GET(mysql,mysql_init,MysqlInit);GET(mysql,mysql_close,MysqlClose);GET(mysql,mysql_get_client_version,MysqlVersion);GET(mysql,mysql_options,MysqlOptions);GET(mysql,mysql_real_connect,MysqlConnect);GET(mysql,mysql_errno,MysqlErrno);
    MYSQL* connection=mysql_init(NULL);unsigned timeout=1;if(!connection||mysql_options(connection,MYSQL_OPT_CONNECT_TIMEOUT,&timeout))return 1;
    if(mysql_real_connect(connection,"127.0.0.1","dependency_test","unused",NULL,1,NULL,0)||mysql_errno(connection)==0)return 1;
    printf("mysql native client %lu init/timeout/refusal/close passed (%u)\n",mysql_get_client_version(),mysql_errno(connection));mysql_close(connection);
    GET(z,compress2,ZCompress);GET(z,uncompress,ZUncompress);unsigned char input[65536],compressed[70000],output[65536];for(unsigned i=0;i<sizeof(input);++i)input[i]=(unsigned char)(i*i+3*i);uLongf compressed_size=sizeof(compressed),output_size=sizeof(output);
    if(compress2(compressed,&compressed_size,input,sizeof(input),6)!=Z_OK||uncompress(output,&output_size,compressed,compressed_size)!=Z_OK||output_size!=sizeof(input)||memcmp(input,output,sizeof(input)))return 1;
    compressed[0]^=0xff;output_size=sizeof(output);if(uncompress(output,&output_size,compressed,compressed_size)==Z_OK)return 1;puts("zlib 64KiB roundtrip and corruption rejection passed");
    return 0;
}
