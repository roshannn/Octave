#include "voice.hpp"
#include <chrono>
#include <cmath>
#include <iostream>

#ifdef CALLBACK_AUDIT
#include <pthread.h>
extern "C" void probe_begin();
extern "C" void probe_end();
extern "C" unsigned probe_count(int);
void check_probe(){
    pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
    int error;
    probe_begin();
    auto decoder=opus_decoder_create(48000,1,&error);
    opus_decoder_destroy(decoder);
    pthread_mutex_lock(&mutex);
    pthread_mutex_unlock(&mutex);
    probe_end();
    pthread_mutex_destroy(&mutex);
    if(error!=OPUS_OK || !probe_count(0) || !probe_count(1) || !probe_count(2))
        throw std::runtime_error("callback probe failed positive control");
}
#endif

using namespace voice;
using Clock = std::chrono::steady_clock;
constexpr int callbacks = 12000;
struct Event { int64_t arrival; int frame, stream; };
using Clips = std::array<std::array<Packet,50>,8>;

void run(const Clips& clips, bool impaired){
    Receiver receiver;
    std::vector<Event> events;
    for(int s=0;s<8;++s) for(int n=0;n<callbacks/2+5;++n){
        if(impaired && (n+11*s)%350<3) continue;
        int64_t arrival=std::llround(n*double(packet_size)/(1+(impaired?(s%2?0.0005:-0.0005):0)));
        if(impaired && n%250<80 && n%2) arrival+=3840;
        events.push_back({arrival,n,s});
    }
    std::stable_sort(events.begin(),events.end(),[](auto a,auto b){return a.arrival<b.arrival;});
    std::vector<double> times; times.reserve(callbacks);
#ifdef CALLBACK_AUDIT
    unsigned baseline[]={probe_count(0),probe_count(1),probe_count(2)};
#endif
    size_t next=0; uint64_t energy=0;
    for(int t=0;t<callbacks;++t){
        int64_t now=int64_t(t)*block;
        Picks picks; for(int s=0;s<8;++s) picks[s]=s;
        if(impaired) picks[7]+=8*((t/500)%2);
        while(next<events.size() && events[next].arrival<=now){
            auto e=events[next++]; auto p=clips[e.stream][e.frame%50];
            p.id=e.stream+(impaired && e.stream==7?8*((e.frame/250)%2):0);
            p.timestamp=int64_t(e.frame)*packet_size; p.arrival=e.arrival;
            if(!receiver.push(p)) throw std::runtime_error("receiver rejected a packet");
        }
        Block out; auto begin=Clock::now();
#ifdef CALLBACK_AUDIT
        probe_begin();
#endif
        receiver.render(now,picks,out);
#ifdef CALLBACK_AUDIT
        probe_end();
#endif
        auto end=Clock::now();
        times.push_back(std::chrono::duration<double,std::milli>(end-begin).count());
        for(int x:out) energy+=std::abs(x);
    }
#ifdef CALLBACK_AUDIT
    unsigned alloc=probe_count(0)-baseline[0], freed=probe_count(1)-baseline[1], locks=probe_count(2)-baseline[2];
    std::cout<<(impaired?"impaired":"clean")<<": allocations="<<alloc<<" frees="<<freed<<" lock_attempts="<<locks<<'\n';
    if(alloc || freed || locks) throw std::runtime_error("render invoked a monitored API");
#endif
    if(!energy) throw std::runtime_error("silent output");
    std::sort(times.begin(),times.end());
    std::cout<<(impaired?"impaired":"clean")<<": callbacks="<<callbacks<<" p99_ms="<<times[callbacks*99/100-1]<<" worst_ms="<<times.back()<<" over_10ms="<<(times.end()-std::upper_bound(times.begin(),times.end(),10.0))<<" absolute_sample_sum="<<energy<<'\n';
}
int main(){
#ifdef CALLBACK_AUDIT
    check_probe();
#endif
    Clips clips;
    for(int s=0;s<8;++s){
        Encoder encoder;
        for(int n=0;n<50;++n){
            Frame frame; for(int i=0;i<packet_size;++i) frame[i]=int16_t(2500*std::sin(6.283185307179586*(110+17*s)*(n*packet_size+i)/48000));
            clips[s][n]=encoder.encode(s,n*packet_size,frame);
        }
    }
    run(clips,false); run(clips,true);
}
