#pragma once
#include <string>
namespace dnf { namespace platform {
inline std::string ServicePath(const char* input){
    std::string path=input?input:"";
#ifdef _WIN32
    for(auto& c:path)if(c=='\\')c='/';while(path.compare(0,2,"./")==0)path.erase(0,2);
    if(path.compare(0,9,"ZERGPIPE.")==0&&path.find('/')==std::string::npos)
        return "../shared/security/"+path;
    if(path=="/dev/shm/sec"||path=="/dev/shm/sec/")return "../sec";
    if(path.compare(0,13,"/dev/shm/sec/")==0)return "../sec/"+path.substr(13);
    if(path=="/tmp"||path=="/tmp/")return "../shared/tmp";
    if(path.compare(0,13,"/tmp/tss_sdk_")==0)return "log/vendor-sdk/"+path.substr(5);
    if(path.compare(0,5,"/tmp/")==0)return "../shared/tmp/"+path.substr(5);
    if(path=="sec")return "../sec";
    if(path.compare(0,4,"sec/")==0)return "../sec/"+path.substr(4);
    const char* roles[]={"gunnersvr","secagent","zergsvr"};for(auto role:roles){auto prefix=std::string("/home/neople/secsvr/")+role;if(path==prefix)return std::string("../df_")+role+"_r";if(path.compare(0,prefix.size()+1,prefix+"/")==0)return std::string("../df_")+role+"_r/"+path.substr(prefix.size()+1);}
    struct Mapping{const char* remote;const char* local;};const Mapping services[]={{"game","game"},{"channel","channel"},{"bridge","bridge"},{"monitor","monitor"},{"manager","manager"},{"relay","relay"},{"guild","guild"},{"statics","statics"},{"coserver","coserver"},{"community","community"},{"auction","auction"},{"point","point"},{"stun","stun"},{"dbmw_gld","dbmw_guild"},{"dbmw_mnt","dbmw_mnt"},{"dbmw_stat","dbmw_stat"}};
    for(const auto& service:services){auto prefix=std::string("/home/neople/")+service.remote;if(path==prefix)return std::string("../df_")+service.local+"_r";if(path.compare(0,prefix.size()+1,prefix+"/")==0)return std::string("../df_")+service.local+"_r/"+path.substr(prefix.size()+1);}
#endif
    return path;
}
} }
