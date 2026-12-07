#include "voice.hpp"
#include <iostream>

int main(){
    using namespace voice;
    Receiver receiver; Encoder encoder; Frame frame{}; Block output;
    auto picks=empty_picks(); picks[0]=0; picks[1]=1;
    const auto payload=encoder.encode(0,0,frame);
    auto send=[&](int id,int tick){auto p=payload; p.id=id; p.timestamp=int64_t(tick)*block; return receiver.push(p);};
    int peak=0,previous=delay;
    for(int t=0;t<1200;t++){
        if(t%2==0){
            if(!send(1,t)) return 1;
            if((t<20 || t>=320 || t%4!=0) && !send(0,t)) return 2;
            if(t>=28 && t<328 && t%4==0 && !send(0,t-8)) return 3;
        }
        receiver.render(t*block,picks,output);
        auto a=receiver.delay_samples(0,(t+1)*block);
        if(receiver.delay_samples(1,(t+1)*block)!=delay || a<delay || a>6*packet_size || std::abs(a-previous)>24) return 4;
        previous=a; peak=std::max(peak,a);
    }
    std::cout<<"Peak "<<peak/48<<" ms, recovered to "<<previous/48<<" ms\n";
    return peak==4320 && previous==delay ? 0 : 5;
}
