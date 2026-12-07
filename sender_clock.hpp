#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace voice {
class SenderClock {
    int64_t bucket=-1, bestArrival=0,bestStamp=0, prevArrival=-1,prevStamp=0;
    std::array<double,5> slopes{};
    unsigned index=0;
    double rate=0, offset=0;
    int64_t origin=0, baseline=0;
public:
    int ppm() const noexcept {return int(std::lround(rate*1e6));}
    int64_t mapped(int64_t local) const noexcept {return local+std::llround(offset+(local-origin)*rate);}
    void observe(int64_t stamp,int64_t arrival,int64_t now) noexcept {
        auto b=arrival/48000;
        if(b<bucket) return;
        if(b==bucket){
            // The least delayed packet is the best clock observation in this interval.
            if(stamp-arrival>bestStamp-bestArrival){bestStamp=stamp;bestArrival=arrival;}
            return;
        }
        if(bucket>=0){
            auto dt=bestArrival-prevArrival;
            if(prevArrival>=0 && dt>=24000 && dt<=96000){
                slopes[index++%5]=std::clamp(double((bestStamp-prevStamp)-dt)/dt,-.001,.001);
                auto sorted=slopes;std::sort(sorted.begin(),sorted.end());
                auto phase=(bestStamp-baseline)-mapped(bestArrival);
                double trim=std::abs(phase)<480 ? std::clamp(phase/(48000.*20),-.00005,.00005) : 0;
                offset+=(now-origin)*rate; origin=now; rate=std::clamp(sorted[2]+trim,-.001,.001);
            }
            if(prevArrival<0) baseline=bestStamp-bestArrival;
            prevArrival=bestArrival;prevStamp=bestStamp;
        }
        bucket=b;bestStamp=stamp;bestArrival=arrival;
    }
};
}
