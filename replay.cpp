#include "voice.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
using namespace voice;
struct Replay { std::vector<int16_t> stereo; std::vector<Picks> routes; };
void check(bool ok,const char* message){if(!ok) throw std::runtime_error(message);}
Packet tone(Encoder& encoder,int id,int n){
    Frame pcm{}; int period=240-id*48;
    for(int i=0;i<packet_size;++i){int phase=(n*packet_size+i)%period;pcm[i]=int16_t(6000*std::abs(2*phase-period)/period-3000);}
    return encoder.encode(id,n*packet_size,pcm);
}
Replay simulate(){
    Encoder encoders[3];
    Receiver ears[2]; Picks picks[]={empty_picks(),empty_picks()}; Replay replay;
    std::vector<Player> players={{0,0,0,true},{1,0,0,true},{2,0,0,true}};
    struct Event { int arrival; Packet p; }; std::vector<Event> events;
    for(int n=0;n<500;++n) for(int id=0;id<3;++id){
        auto p=tone(encoders[id],id,n);
        if(id==1 && n>=210 && n<214) continue;
        events.push_back({2*n+1+(id==1 && n>=200 && n<210 ? 6 : 0),p});
    }
    std::stable_sort(events.begin(),events.end(),[](auto& a,auto& b){return a.arrival<b.arrival;});
    size_t next=0;
    for(int t=0;t<1000;++t){
        if(t%5==0){for(auto& p:players) p.x=std::abs((t/5+p.id*60)%200-100);
            for(int k=0;k<2;++k){picks[k]=route({3+k,25+50*k,0,false},players,picks[k]); replay.routes.push_back(picks[k]);}}
        while(next<events.size() && events[next].arrival==t){auto& p=events[next++].p;
            for(int k=0;k<2;++k) if(std::find(picks[k].begin(),picks[k].end(),p.id)!=picks[k].end()) check(ears[k].push(p),"queue overflow");}
        Block b[2]; for(int k=0;k<2;++k) ears[k].render(t*block,picks[k],b[k]);
        for(int i=0;i<block;++i) for(auto& channel:b) replay.stereo.push_back(channel[i]);
    }
    return replay;
}
void fixtures(const std::string& path){
    std::ofstream f(path,std::ios::binary); f.exceptions(std::ios::badbit|std::ios::failbit);
    Encoder encoders[3]; f.write("OPK1",4);
    for(int n=0;n<100;++n) for(int id=0;id<3;++id){auto p=tone(encoders[id],id,n);f.put(p.length&255);f.put(p.length>>8);f.write(reinterpret_cast<const char*>(p.bytes.data()),p.length);}
}
void test(){
    std::vector<Player> ps; for(int i=0;i<9;++i) ps.push_back({i,10,0,true}); Player listener{99,0,0,false};
    auto p=route(listener,ps,empty_picks()); check(p.front()==0 && p.back()==7,"tie break");
    ps[8].x=9;check(route(listener,ps,p)==p,"incumbent retention");ps[8].priority=1;
    auto switched=route(listener,ps,p);check(switched.front()==8,"priority switch");std::reverse(ps.begin(),ps.end());check(route(listener,ps,p)==switched,"insertion order");
    Encoder encoder; Receiver ear; auto packet=tone(encoder,0,0);check(ear.push(packet),"enqueue");Block out;auto picks=empty_picks(); picks[0]=0;
    auto expect=[&](int t,int value){ear.render(t*block,picks,out);check(std::all_of(out.begin(),out.end(),[=](auto x){return x==value;}),"unexpected PCM");};
    for(int t=0;t<4;++t) expect(t,0);
    ear.render(4*block,picks,out); check(std::any_of(out.begin(),out.end(),[](auto v){return std::abs(v)>100;}),"silent Opus decode");picks[0]=1;expect(5,0);expect(6,0);
    auto a=simulate(),b=simulate();check(a.stereo.size()==960000 && a.stereo==b.stereo && a.routes==b.routes,"replay mismatch");
}
int main(int argc,char** argv) try {
    if(argc==3 && std::string(argv[1])=="--fixtures"){fixtures(argv[2]);return 0;}
    if(argc!=2 || std::string(argv[1])!="--test"){std::cerr<<"Usage: voice_replay --test | --fixtures output.opkt\n";return 2;}
    test();std::cout<<"Regression checks passed\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
