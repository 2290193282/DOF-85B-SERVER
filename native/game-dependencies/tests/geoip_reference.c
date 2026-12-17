#include <stdio.h>
#include <dlfcn.h>
int main(int argc,char** argv){
    if(argc!=3)return 2;void* m=dlopen(argv[1],RTLD_NOW);if(!m){puts(dlerror());return 1;}
    void*(*open_db)(const char*,int)=dlsym(m,"GeoIP_open");const char*(*lookup)(void*,const char*)=dlsym(m,"GeoIP_country_code_by_addr");void(*close_db)(void*)=dlsym(m,"GeoIP_delete");if(!open_db||!lookup||!close_db)return 1;void* db=open_db(argv[2],1);if(!db)return 1;
    const char* addresses[]={"1.1.1.1","8.8.8.8","114.114.114.114","223.5.5.5","127.0.0.1","10.0.0.1","255.255.255.255","192.0.2.1","91.198.174.192","208.80.154.224"};
    for(unsigned i=0;i<sizeof(addresses)/sizeof(addresses[0]);++i){const char* code=lookup(db,addresses[i]);printf("geoip %s %s\n",addresses[i],code?code:"--");}close_db(db);return 0;
}
