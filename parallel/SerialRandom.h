#pragma once
#include <array>
#include <cstdint>

// Thread-private additive generator matching the server's glibc srand/rand
// stream (31-word state, separation 3). Auxiliary donor/C RNGs stay separate.
// Algorithm reference: glibc stdlib/random_r.c; verified against native rand.
class SerialRandom {
    std::array<uint32_t,31> state_{};
    unsigned front_=3,rear_=0;
public:
    void seed(uint32_t value){
        if(!value)value=1;
        state_[0]=value;
        int64_t word=value<=0x7fffffffU?int64_t(value):int64_t(value)-4294967296LL;
        for(unsigned i=1;i<state_.size();++i){
            word=(16807*word)%2147483647LL;if(word<0)word+=2147483647LL;state_[i]=uint32_t(word);
        }
        front_=3;rear_=0;for(unsigned i=0;i<310;++i)(*this)();
    }
    uint32_t operator()(){
        uint32_t value=state_[front_]+state_[rear_];state_[front_]=value;
        if(++front_==state_.size())front_=0;if(++rear_==state_.size())rear_=0;
        return value>>1;
    }
};
