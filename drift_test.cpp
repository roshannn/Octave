#include "voice.hpp"
#include <iostream>

int main(){
    using namespace voice;
    Encoder encoder; const auto payload=encoder.encode(0,0,Frame{});
    for(int ppm:{-500,0,100,500}){
        Receiver r; SenderClock clock; Block out; auto picks=empty_picks(); picks[0]=0;picks[1]=1;
        struct Event{int64_t arrival;Packet p;}; std::vector<Event> events;
        for(int id=0;id<2;++id) for(int n=0;n<6100;++n){
            auto p=payload;p.id=id;p.timestamp=int64_t(n)*packet_size;
            p.arrival=std::llround(p.timestamp/(1+(id==0?ppm:0)/1e6));
            if(id==0 && n>=1500 && n<1650 && n%2==0) p.arrival+=3840;
            if(id==0 && n>=2000 && n<2003) continue;
            events.push_back({p.arrival,p});
        }
        std::stable_sort(events.begin(),events.end(),[](const auto& a,const auto& b){return a.arrival<b.arrival;});
        size_t i=0;
        for(int64_t now=0;now<120*48000;now+=block){
            while(i<events.size() && events[i].arrival<=now){auto& p=events[i++].p;if(!r.push(p))return 1;if(!p.id)clock.observe(p.timestamp,p.arrival,now);}
            r.render(now,picks,out);
            if(r.drift_ppm(1)!=0 || r.delay_samples(1,now+block)!=delay)return 2;
            if(now>=60*48000 && (std::abs(r.drift_ppm(0)-ppm)>30 || std::abs(clock.mapped(now)-std::llround(now*(1+ppm/1e6)))>96 || std::abs(r.delay_samples(0,now+block)-delay)>1)) return 3;
        }
        std::cout<<ppm<<" ppm simulated, "<<r.drift_ppm(0)<<" ppm corrected\n";
    }
}
