#pragma once
#include "stretch.hpp"
#include "sender_clock.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>
#include <opus.h>
#include <stdexcept>

namespace voice {
constexpr int block = 480, packet_size = 960, delay = 1920;
using Block = std::array<int16_t, block>;
using Frame = std::array<int16_t, packet_size>;
struct Packet { int id; int64_t timestamp; std::array<unsigned char,1275> bytes{}; int length=0; int64_t arrival=-1; };
struct Encoder {
    int error;
    OpusEncoder* state=opus_encoder_create(48000,1,OPUS_APPLICATION_AUDIO,&error);
    Encoder(){if(!state) throw std::runtime_error(opus_strerror(error));}
    Encoder(const Encoder&)=delete;
    ~Encoder(){opus_encoder_destroy(state);}
    Packet encode(int id,int64_t stamp,const Frame& frame){
        Packet p{id,stamp}; p.length=opus_encode(state,frame.data(),packet_size,p.bytes.data(),p.bytes.size());
        if(p.length<1) throw std::runtime_error(opus_strerror(p.length));
        return p;
    }
};
using Picks = std::array<int, 8>;
inline Picks empty_picks() { Picks p; p.fill(-1); return p; }
struct Player { int id, x, priority; bool active; int y = 0; };
inline Picks route(Player listener, const std::vector<Player>& players, Picks previous) {
    struct Candidate { int id, priority; int64_t score; };
    std::vector<Candidate> candidates;
    for (auto p : players) {
        int64_t dx = int64_t(p.x)-listener.x, dy = int64_t(p.y)-listener.y;
        if (!p.active || p.id == listener.id || dx < -50 || dx > 50 || dy < -50 || dy > 50) continue;
        auto d = dx*dx + dy*dy;
        if (d > 2500) continue;
        bool retained = std::find(previous.begin(), previous.end(), p.id) != previous.end();
        candidates.push_back({p.id,p.priority,d - (retained ? 25 : 0)});
    }
    std::sort(candidates.begin(), candidates.end(), [](auto a, auto b){
        if (a.priority != b.priority) return a.priority > b.priority;
        if (a.score != b.score) return a.score < b.score;
        return a.id < b.id;
    });
    auto result = empty_picks();
    for (size_t i=0; i<std::min(result.size(), candidates.size()); ++i) result[i]=candidates[i].id;
    return result;
}
class Receiver {
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    std::array<Packet,32> queue{};
    std::atomic<unsigned> write{0}, read{0};
    struct Slot {
        int id=-1, error;
        int64_t decoded=-1, cursor=0, holdUntil=0;
        int target=delay;
        SenderClock clock;
        Stretch stretch;
        Frame pcm{};
        std::array<Packet,16> cells{};
        OpusDecoder* decoder=opus_decoder_create(48000,1,&error);
        Slot(){if(!decoder) throw std::runtime_error(opus_strerror(error));}
        Slot(const Slot&)=delete;
        ~Slot(){opus_decoder_destroy(decoder);}
    };
    std::array<Slot,8> slots{};
public:
    // One network producer; overflow drops the newest packet.
    bool push(const Packet& p) noexcept {
        if(p.length<=0 || size_t(p.length)>p.bytes.size() || opus_packet_get_nb_samples(p.bytes.data(),p.length,48000)!=packet_size) return false;
        auto w=write.load(std::memory_order_relaxed);
        if (w-read.load(std::memory_order_acquire)==queue.size()) return false;
        queue[w%queue.size()]=p;
        write.store(w+1,std::memory_order_release); return true;
    }
    int drift_ppm(int id) const noexcept {
        for(const auto& s:slots) if(s.id==id) return s.clock.ppm();
        return 0;
    }
    int delay_samples(int id,int64_t next) const noexcept {
        for(const auto& s:slots) if(s.id==id) return int(s.clock.mapped(next)-s.cursor);
        return delay;
    }
    // Picks and sample time are supplied by the render thread.
    void render(int64_t now, const Picks& picks, Block& out) noexcept {
        if (now < 0 || now % block) { out.fill(0); return; }
        auto start=now-delay;
        for (auto& s:slots) if (std::find(picks.begin(),picks.end(),s.id)==picks.end()) s.id=-1;
        for (auto id:picks) {
            if (id<0 || std::any_of(slots.begin(),slots.end(),[id](auto& s){return s.id==id;})) continue;
            auto& s=*std::find_if(slots.begin(),slots.end(),[](auto& slot){return slot.id<0;});
            s.clock={}; s.stretch.reset(); s.cursor=start; s.target=delay; s.holdUntil=now;
            s.id=id; s.decoded=-1; opus_decoder_ctl(s.decoder,OPUS_RESET_STATE); for(auto& c:s.cells) c.length=0;
        }
        auto r=read.load(std::memory_order_relaxed), end=write.load(std::memory_order_acquire);
        for (;r!=end;++r) {
            const auto& p=queue[r%queue.size()];
            if(p.id<0 || p.timestamp<0 || p.timestamp%packet_size) continue;
            for(auto& s:slots) if(s.id==p.id){
                auto arrival=p.arrival<0?now:p.arrival;
                auto transit=s.clock.mapped(arrival)-p.timestamp;
                if(arrival>now || transit>48000 || p.timestamp>s.cursor+15*packet_size) break;
                s.clock.observe(p.timestamp,arrival,now);
                int needed=std::clamp(int(std::max<int64_t>(0,transit))+block,delay,6*packet_size);
                if(needed>delay && needed>=s.target){s.target=needed;s.holdUntil=now+48000;}
                if(p.timestamp>s.decoded) s.cells[(p.timestamp/packet_size)%16]=p;
                break;
            }
        }
        read.store(r,std::memory_order_release);
        std::array<int,block> sum{};
        for(auto& s:slots) if(s.id>=0){
            if(now>=s.holdUntil) s.target=std::max(delay,s.target-4);
            auto mapped=s.clock.mapped(now);
            int hop=block+std::clamp(int(mapped-s.cursor)-s.target,-24,8);
            int count=hop+int(s.clock.mapped(now+block)-mapped-block);
            std::array<int16_t,block+9> window{};
            int filled=0;
            while(filled<count){
                auto pos=s.cursor+filled;
                if(pos<0){filled+=int(std::min<int64_t>(-pos,count-filled));continue;}
                auto base=pos-pos%packet_size; auto& c=s.cells[(base/packet_size)%16];
                if(s.decoded!=base){
                    bool present=c.length>0 && c.timestamp==base;
                    int n=opus_decode(s.decoder,present?c.bytes.data():nullptr,present?c.length:0,s.pcm.data(),packet_size,0);
                    if(n!=packet_size) s.pcm.fill(0);
                    s.decoded=base;
                }
                int offset=int(pos-base),take=std::min(packet_size-offset,count-filled);
                std::copy_n(s.pcm.data()+offset,take,window.data()+filled); filled+=take;
            }
            if(count!=hop){
                std::array<int16_t,block+8> aligned{};
                for(int i=0;i<hop;++i){int phase=i*count,j=phase/hop,f=phase%hop;
                    aligned[i]=(window[j]*(hop-f)+window[std::min(j+1,count-1)]*f)/hop;}
                s.stretch.mix(aligned.data(),hop,sum);
            }else s.stretch.mix(window.data(),hop,sum);
            s.cursor+=count;
        }
        for(int i=0;i<block;++i) out[i]=static_cast<int16_t>(std::clamp(sum[i],-32768,32767));
    }
};
}
