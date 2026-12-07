#pragma once
#include "voice.hpp"
#include <unordered_map>

namespace voice {
class GridRouter {
    using Routes=std::unordered_map<int,Picks>;
    struct Tier {int priority; std::array<int,100> head; explicit Tier(int p):priority(p){head.fill(-1);} };
    struct Cell {std::vector<Player> speakers; std::vector<Tier> tiers; std::vector<int> link;};
    std::unordered_map<uint64_t,Cell> cells;
    Routes previous,next;
    static int cell(int x){return x/50-(x%50<0);}
    static uint64_t key(int x,int y){return (uint64_t(uint32_t(x))<<32)|uint32_t(y);}
    struct Candidate {int priority,score,id;};
    static bool better(Candidate a,Candidate b){
        if(a.priority!=b.priority)return a.priority>b.priority;
        if(a.score!=b.score)return a.score<b.score;
        return a.id<b.id;
    }
    static void subdivide(Cell& c){
        auto& ps=c.speakers;if(ps.size()<64)return;
        std::sort(ps.begin(),ps.end(),[](auto a,auto b){return a.priority>b.priority;});
        c.link.resize(ps.size());
        for(int i=0;i<int(ps.size());++i){auto p=ps[i];
            if(c.tiers.empty() || c.tiers.back().priority!=p.priority)c.tiers.emplace_back(p.priority);
            auto& h=c.tiers.back().head[((p.y%50+50)%50)/5*10+((p.x%50+50)%50)/5];c.link[i]=h;h=i;
        }
    }
public:
    uint64_t examined=0;
    const Routes& tick(const std::vector<Player>& players){
        cells.clear();next.clear();examined=0;
        for(auto p:players) if(p.active) cells[key(cell(p.x),cell(p.y))].speakers.push_back(p);
        for(auto& entry:cells)subdivide(entry.second);
        for(auto listener:players){
            const auto last=previous.find(listener.id);
            const Picks held=last==previous.end()?empty_picks():last->second;
            std::array<Candidate,8> top{};int used=0;
            auto visit=[&](Player p){
                ++examined;if(p.id==listener.id)return;
                int dx=int(int64_t(p.x)-listener.x),dy=int(int64_t(p.y)-listener.y);
                int d=dx*dx+dy*dy;if(d>2500)return;
                Candidate c{p.priority,d-25*(std::find(held.begin(),held.end(),p.id)!=held.end()),p.id};
                if(used==8 && !better(c,top[7]))return;
                int j=std::min(used,7);while(j && better(c,top[j-1])){top[j]=top[j-1];--j;}
                top[j]=c;if(used<8)++used;
            };
            const int cx=cell(listener.x),cy=cell(listener.y);
            for(int x=cx-1;x<=cx+1;++x)for(int y=cy-1;y<=cy+1;++y){
                auto it=cells.find(key(x,y));if(it==cells.end())continue;
                const auto& c=it->second;
                if(c.tiers.empty()){for(auto p:c.speakers)visit(p);continue;}
                int lx=int(listener.x-int64_t(x)*50),ly=int(listener.y-int64_t(y)*50);
                int bx=std::clamp(lx/5,0,9),by=std::clamp(ly/5,0,9);
                for(const auto& tier:c.tiers){
                    if(used==8 && tier.priority<top[7].priority)break;
                    auto bin=[&](int xx,int yy){for(int i=tier.head[yy*10+xx];i>=0;i=c.link[i])visit(c.speakers[i]);};
                    for(int r=0;r<10;++r){
                        int l=bx-r,h=bx+r,b=by-r,t=by+r;
                        for(int xx=std::max(0,l);xx<=std::min(9,h);++xx){if(b>=0)bin(xx,b);if(r && t<10)bin(xx,t);}
                        for(int yy=std::max(0,b+1);yy<=std::min(9,t-1);++yy){if(l>=0)bin(l,yy);if(r && h<10)bin(h,yy);}
                        int gap=101;
                        if(l>0)gap=std::min(gap,lx-l*5+1);
                        if(h<9)gap=std::min(gap,(h+1)*5-lx);
                        if(b>0)gap=std::min(gap,ly-b*5+1);
                        if(t<9)gap=std::min(gap,(t+1)*5-ly);
                        // Even a retained speaker outside this ring cannot beat the current eighth pick.
                        if(gap>50 || (used==8 && top[7].priority==tier.priority && gap*gap-25>top[7].score))break;
                    }
                }
            }
            auto picks=empty_picks();for(int i=0;i<used;++i)picks[i]=top[i].id;
            next.emplace(listener.id,picks);
        }
        previous.swap(next);return previous;
    }
};
}
