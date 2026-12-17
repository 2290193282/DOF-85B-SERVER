#include "infra/security/dynamic_abi/antibot_adapter.h"
#include "infra/security/policy/antibot_business.h"
#include <array>
#include <vector>
#include <cstdio>
#include <cstring>
// Fixture business callbacks only; the actual Game adapter and vendor SDK are
// linked/loaded below. No substitute SDK is supplied to this test.
IBusiness::IBusiness(){}
struct Business:IBusiness{
    unsigned sent=0,punished=0,protected_messages=0;
    int SendBuffertoClient(int,int,int,unsigned,unsigned char*,short)override{++sent;return 0;}
    int PunishClient(int,int,unsigned,EPUNISHMODE,tagAntibotPunishInfo*,char*)override{++punished;return 0;}
    int ProcessProtectMsg(tagTSafeModePkg*)override{++protected_messages;return 0;}
};
int main(int argc,char** argv){
    if(argc!=2)return 2;
    auto business=new Business;
    auto checker=CreateAntiServerObj(argv[1]);if(!checker)return 1;
    char instance[]="11";if(InitializeAntiBotChecker(checker,business,instance))return 1;
    std::array<uint8_t,76> user{};int index=AntibotCheckerAddClient(checker,11,0,1001,12,user.data());if(index<=0)return 1;
    std::array<uint8_t,64> input{};std::vector<uint8_t> output(65552,0xa5);uint32_t length=65536;int result=-999;
    if(!TryAntibotCheckerRecvBufferForEncrypt(checker,index,input.data(),input.size(),output.data(),&length,&result)||result||length<=input.size()||length>65536)return 1;
    if(std::memcmp(input.data(),output.data(),input.size())==0)return 1;
    for(unsigned i=65536;i<output.size();++i)if(output[i]!=0xa5)return 1;
    uint16_t plain_length=65535;
    if(!TryAntibotCheckerRecvBufferForDecrypt(checker,index,input.data(),input.size(),output.data(),&plain_length,&result)||result!=-1)return 1;
    if(!AntibotCheckerProcessInput(checker)||!AntibotCheckerDeleteClient(checker,11,0,1001))return 1;
    std::printf("Actual Game C++ adapter -> native SDK: init, index=%d, encrypted=%u bytes, malformed decrypt rejected, delete passed\n",index,length);
    return 0;
}
