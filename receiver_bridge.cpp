#include "voice.hpp"
#include <cstring>

struct Playback {
    voice::Receiver receiver;
    voice::Picks picks = voice::empty_picks();
    voice::Block output{};
    int64_t now = 0;
    Playback(){ picks[0]=0; }
};

extern "C" {
Playback* playback_create(){return new Playback;}
void playback_destroy(Playback* p){delete p;}
int playback_push_at(Playback* p,unsigned frame,const unsigned char* bytes,int length,int age){
    if(age<0 || age>=voice::block || age>p->now) return 0;
    voice::Packet packet{0,int64_t(frame)*voice::packet_size};
    if(!bytes || length<=0 || size_t(length)>packet.bytes.size()) return 0;
    packet.arrival=p->now-age; packet.length=length; std::memcpy(packet.bytes.data(),bytes,length);
    return p->receiver.push(packet);
}
int playback_push(Playback* p,unsigned frame,const unsigned char* bytes,int length){return playback_push_at(p,frame,bytes,length,0);}
int playback_ppm(Playback* p){return p->receiver.drift_ppm(0);}
int playback_delay_ms(Playback* p){return p->receiver.delay_samples(0,p->now)/48;}
const int16_t* playback_render(Playback* p){
    p->receiver.render(p->now,p->picks,p->output);
    p->now+=voice::block;
    return p->output.data();
}
}
