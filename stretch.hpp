#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace voice {
// Causal waveform-similarity overlap-add: the read head advances at 48 kHz between splices.
class Stretch {
    static constexpr int hop=480, overlap=120, history=720;
    std::array<int16_t,history+hop+8> samples{};
    int lag=0;
public:
    void reset() noexcept {lag=0; samples.fill(0);}
    void mix(const int16_t* input,int count,std::array<int,hop>& sum) noexcept {
        std::copy_n(input,count,samples.begin()+history);
        int from=history-lag, to=from, latest=history+count-hop;
        if(from>latest || latest-from>=history-32){
            int lo,hi;
            if(from>latest){lo=std::max(0,from-640);hi=std::min(latest,from-48);}
            else {lo=from+48;hi=std::min(latest,from+640);}
            double best=-2;
            for(int j=lo;j<=hi;++j){
                double dot=0,aa=1,bb=1;
                for(int k=0;k<overlap;k+=3){double a=samples[from+k],b=samples[j+k];dot+=a*b;aa+=a*a;bb+=b*b;}
                double score=dot/std::sqrt(aa*bb);
                if(score>best){best=score;to=j;}
            }
        }else if(count==hop){to=history;}
        for(int i=0;i<hop;++i){
            int v=samples[to+i];
            if(to!=from && i<overlap) v=(samples[from+i]*(overlap-i)+v*i)/overlap;
            sum[i]+=v;
        }
        lag=latest-to;
        std::move(samples.begin()+count,samples.begin()+count+history,samples.begin());
    }
};
}
