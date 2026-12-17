#pragma once
#include <cstdint>
#include <cstring>
namespace dnf { namespace tss {
class Random {
    std::uint32_t state_[31];unsigned front_,rear_;
public:
    explicit Random(std::uint32_t value=1){seed(value);}
    void seed(std::uint32_t value){
        if(!value)value=1;state_[0]=value;std::int32_t word;std::memcpy(&word,&value,4);
        for(unsigned i=1;i<31;++i){std::int32_t high=word/127773,low=word%127773;word=16807*low-2836*high;if(word<0)word+=2147483647;state_[i]=static_cast<std::uint32_t>(word);}
        front_=3;rear_=0;for(unsigned i=0;i<310;++i)next();
    }
    int next(){std::uint32_t value=state_[front_]+state_[rear_];state_[front_]=value;if(++front_==31)front_=0;if(++rear_==31)rear_=0;return static_cast<int>((value>>1)&0x7fffffffu);}
};
void SeedRandom(std::uint32_t);
} }
