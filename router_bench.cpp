#include "grid_router.hpp"
#include <chrono>
#include <iostream>
#include <random>
#include <string>

using namespace voice;
using Clock=std::chrono::steady_clock;
using Times=std::vector<double>;
void report(const char* name, Times ms,uint64_t examined,double budget){
    std::sort(ms.begin(),ms.end());
    std::cout<<name<<": p99="<<ms[(99*ms.size()+99)/100-1]<<" ms, worst="<<ms.back()<<" ms, over "<<budget<<" ms="<<std::count_if(ms.begin(),ms.end(),[=](double x){return x>budget;})<<'/'<<ms.size()<<", candidates/tick="<<examined/ms.size()<<'\n';
}
bool replay(int width,int ticks,double budget,bool hotspot=false){
    constexpr int n=2000;std::mt19937 rng(42);std::vector<Player> players;
    for(int i=0;i<n;++i)players.push_back({i,int(rng()%width)-width/2,int(rng()%3),false,int(rng()%width)-width/2});
    GridRouter grid;std::vector<Picks> oracle(n,empty_picks());Times indexed,reference;uint64_t examined=0;
    for(int t=0;t<ticks;++t){
        for(auto& p:players){
            p.x+=int(rng()%5)-2;p.y+=int(rng()%5)-2;
            if(hotspot){p.x=(p.x+width)%width;p.y=(p.y+width)%width;}
            p.active=hotspot || (p.id+t/4)%5==0;
        }
        if(t%2)std::reverse(players.begin(),players.end());
        auto a=Clock::now();const auto& routes=grid.tick(players);auto b=Clock::now();
        for(auto p:players)oracle[p.id]=route(p,players,oracle[p.id]);auto c=Clock::now();
        for(auto p:players)if(routes.at(p.id)!=oracle[p.id]){std::cerr<<"Mismatch: width="<<width<<" tick="<<t<<" listener="<<p.id<<'\n';return false;}
        indexed.push_back(std::chrono::duration<double,std::milli>(b-a).count());reference.push_back(std::chrono::duration<double,std::milli>(c-b).count());examined+=grid.examined;
    }
    std::cout<<"2000 listeners, "<<(hotspot?2000:400)<<" active, "<<(hotspot?"single cell ":"initial field ")<<width<<" x "<<width<<", zero mismatches\n";
    report("grid",indexed,examined,budget);report("reference",reference,uint64_t(n)*n*ticks,budget);return true;
}
bool boundaries(){
    GridRouter r;std::vector<Player> ps={{90,-50,0,false,-50}};for(int i=0;i<9;++i)ps.push_back({i,0,0,true,-50});
    Picks previous=empty_picks();for(int t=0;t<5;++t){
        if(t==1)ps.back().x=-1;if(t==2)ps.back().priority=1;if(t==3)ps.back().x=1;if(t==4)ps.erase(ps.begin()+1);
        previous=route(ps[0],ps,previous);if(r.tick(ps).at(90)!=previous)return false;
    }return true;
}
int main(int argc,char** argv){
    int ticks=100;double budget=5;
    try{if(argc>1)ticks=std::stoi(argv[1]);if(argc>2)budget=std::stod(argv[2]);}catch(const std::exception&){return 2;}
    bool hotspot=argc==4 && std::string(argv[3])=="hotspot";
    if((argc>3 && !hotspot) || ticks<1 || ticks>10000 || !std::isfinite(budget) || budget<=0){std::cerr<<"Usage: router_bench [ticks 1..10000] [budget_ms] [hotspot]\n";return 2;}
    if(hotspot)return replay(50,ticks,budget,true)?0:1;
    return boundaries() && replay(4000,ticks,budget) && replay(200,ticks,budget)?0:1;
}
