#include "voice.hpp"
#include <iostream>
#include <memory>
struct Playback;
extern "C" Playback* playback_create();
extern "C" void playback_destroy(Playback*);
extern "C" int playback_push(Playback*,unsigned,const unsigned char*,int);
extern "C" const int16_t* playback_render(Playback*);

int main(){
    using namespace voice;
    using Stream=std::unique_ptr<Playback,decltype(&playback_destroy)>;
    Stream clean(playback_create(),playback_destroy), a(playback_create(),playback_destroy), b(playback_create(),playback_destroy);
    Encoder encoder;
    bool differs=false,concealed=false,recovered=false;
    for(int frame=0;frame<30;++frame){
        Frame pcm{};
        for(int i=0;i<packet_size;++i) pcm[i]=int16_t(((frame*packet_size+i)%192-96)*90);
        auto packet=encoder.encode(0,int64_t(frame)*packet_size,pcm);
        for(auto stream:{clean.get(),a.get(),b.get()}){
            if(stream==a.get() && frame>=10 && frame<13) continue;
            if(!playback_push(stream,frame,packet.bytes.data(),packet.length)) return 1;
        }
        for(int half=0;half<2;++half){
            auto ref=playback_render(clean.get()),loss=playback_render(a.get()),other=playback_render(b.get());
            if(!std::equal(ref,ref+block,other)) return 2;
            int playing=frame-delay/packet_size;
            if(playing<10 && !std::equal(ref,ref+block,loss)) return 3;
            if(playing>=10 && playing<13){differs|=!std::equal(ref,ref+block,loss);concealed|=std::any_of(loss,loss+block,[](int v){return std::abs(v)>20;});}
            if(playing>=22){int64_t signal=0,error=0;for(int i=0;i<block;++i){signal+=std::abs(ref[i]);error+=std::abs(ref[i]-loss[i]);}recovered|=signal>100000 && error<signal/10;}
        }
    }
    if(!differs || !concealed || !recovered) return 4;
    std::cout<<"60 ms loss concealed on A; A recovered; B remained sample-identical\n";
}
