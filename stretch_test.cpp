#include "stretch.hpp"
#include <iostream>

int main(){
    for(int pitch : {90,173,330}) for(int count : {456,484,488}) {
        voice::Stretch stretch;
        int pos=0, previous=0,crossings=0;
        for(int t=0;t<210;++t){
            std::array<int16_t,488> input{}; std::array<int,480> output{};
            int n=t<10 ? 480 : count;
            for(int i=0;i<n;++i,++pos) input[i]=int16_t(8000*std::sin(pos*pitch*(6.283185307179586/48000)));
            stretch.mix(input.data(),n,output);
            for(int i=0;i<480;++i){
                if(t<10 && output[i]!=input[i]) return 1;
                if(t>=10 && previous<=0 && output[i]>0) ++crossings;
                previous=output[i];
            }
        }
        std::cout<<pitch<<" Hz, input hop "<<count<<": "<<crossings/2.0<<" Hz\n";
        if(std::abs(crossings/2.0-pitch)>0.6) return 2;
        stretch.reset();std::array<int16_t,488> silence{};std::array<int,480> out{};
        stretch.mix(silence.data(),456,out);if(std::any_of(out.begin(),out.end(),[](int x){return x!=0;})) return 3;
    }
}
