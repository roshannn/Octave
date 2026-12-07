#include "voice.hpp"
#include <AudioToolbox/AudioToolbox.h>
#include <climits>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <thread>

using namespace voice;
using Clock=std::chrono::steady_clock;
struct Playback {
    Receiver receiver;
    std::array<std::vector<Packet>,9> clips;
    bool sentences=false,reorder=false;
    int inversions=0;
    uint64_t checksum=14695981039346656037ULL;
    std::array<int,8> next{};
    bool driftSwitch=false;
    int switches=0;
    Picks picks{0,1,2,3,4,5,6,7};
    Block pcm{};
    int offset=block, entered=0, callbacks=0, rejects=0, gaps=0, overruns=0, minFrames=INT_MAX, maxFrames=0;
    int64_t rendered=0, played=0, audible=0;
    double expected=-1, worstMs=0;
    bool impaired=false;
};
static OSStatus output(void* ref,AudioUnitRenderActionFlags*,const AudioTimeStamp* stamp,UInt32,UInt32 frames,AudioBufferList* buffers){
    auto begin=Clock::now(); auto& p=*static_cast<Playback*>(ref);
    ++p.entered;
    if(!buffers || buffers->mNumberBuffers!=1 || !buffers->mBuffers[0].mData || buffers->mBuffers[0].mDataByteSize<frames*sizeof(int16_t)) return kAudio_ParamError;
    auto dst=static_cast<int16_t*>(buffers->mBuffers[0].mData);
    if(stamp->mFlags & kAudioTimeStampSampleTimeValid){
        if(p.expected>=0 && stamp->mSampleTime!=p.expected) ++p.gaps;
        p.expected=stamp->mSampleTime+frames;
    }
    for(UInt32 i=0;i<frames;++i){
        if(p.offset==block){
            int n=int(p.rendered/packet_size);
            if(p.driftSwitch){
                int id=7+((p.rendered/(10*48000))%2);
                if(id!=p.picks[7]){p.picks[7]=id;++p.switches;}
                for(int s=0;s<8;++s){
                    int ppm=s==0?500:s==1?-500:0;
                    for(;;){
                        int64_t stamp=int64_t(p.next[s])*packet_size;
                        int64_t arrival=(stamp*1000000+500000)/(1000000+ppm);
                        if(arrival>p.rendered) break;
                        auto packet=p.clips[p.picks[s]][p.next[s]++%50];packet.timestamp=stamp;packet.arrival=arrival;
                        if(!p.receiver.push(packet)) ++p.rejects;
                    }
                }
            }else if(p.rendered%packet_size==0) for(int s=0;s<8;++s){
                if(p.sentences){
                    if(n>=1500) continue;
                    auto send=[&](int sequence){auto packet=p.clips[s][sequence];packet.arrival=p.rendered;if(!p.receiver.push(packet)) ++p.rejects;};
                    if(p.reorder && n%10==2) continue;
                    send(n);
                    if(p.reorder && n%10==3){send(n-1);++p.inversions;}
                    continue;
                }
                int source=n;
                if(p.impaired && s==0 && n%200>=60 && n%200<63) continue;
                if(p.impaired && s==1 && n%200>=80 && n%200<120){
                    if(n%2==0) continue;
                    auto late=p.clips[s][(n-1)%50]; late.timestamp=int64_t(n-1)*packet_size; late.arrival=p.rendered;
                    if(!p.receiver.push(late)) ++p.rejects;
                }
                auto packet=p.clips[s][source%50]; packet.timestamp=int64_t(source)*packet_size; packet.arrival=p.rendered;
                if(!p.receiver.push(packet)) ++p.rejects;
            }
            p.receiver.render(p.rendered,p.picks,p.pcm); p.rendered+=block;p.offset=0;
        }
        dst[i]=p.pcm[p.offset++]; p.audible+=(dst[i]!=0);
        if(p.sentences && p.played+i<29*48000) p.checksum=(p.checksum^uint16_t(dst[i]))*1099511628211ULL;
    }
    p.played+=frames; ++p.callbacks;p.minFrames=std::min(p.minFrames,int(frames));p.maxFrames=std::max(p.maxFrames,int(frames));
    double ms=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();p.worstMs=std::max(ms,p.worstMs);p.overruns+=(ms>frames/48.0);
    return noErr;
}
static void check(OSStatus status){if(status!=noErr) throw std::runtime_error("Core Audio OSStatus "+std::to_string(status));}
int main(int argc,char** argv){
    std::string mode=argc==3?argv[2]:"";
    Playback p;p.impaired=mode=="impaired";p.driftSwitch=mode=="drift-switch";
    p.reorder=mode=="sentence-reorder";p.sentences=p.reorder || mode=="sentence-ordered";
    if(!p.impaired && !p.driftSwitch && !p.sentences && mode!="clean"){std::cerr<<"usage: device_playback fixture_dir clean|impaired|drift-switch|sentence-ordered|sentence-reorder\n";return 2;}
    const int duration=p.driftSwitch?120:p.sentences?30:10;
    const int clipSeconds=p.sentences?30:1;
    for(int s=0;s<(p.driftSwitch?9:8);++s){
        std::vector<int16_t> raw(16000*clipSeconds);std::ifstream in(std::string(argv[1])+"/"+std::to_string(s)+".raw",std::ios::binary);
        if(!in.read(reinterpret_cast<char*>(raw.data()),raw.size()*sizeof(int16_t))) throw std::runtime_error("insufficient mono 16 kHz s16le PCM");
        Encoder encoder;p.clips[s].resize(50*clipSeconds);
        for(int n=0;n<50*clipSeconds;++n){Frame frame;for(int i=0;i<packet_size;++i){int j=(n*packet_size+i+(p.sentences?0:1200*s))%(48000*clipSeconds);int a=raw[j/3],b=raw[(j/3+1)%raw.size()];frame[i]=(a*(3-j%3)+b*(j%3))/96;}
            p.clips[s][n]=encoder.encode(s,n*packet_size,frame);
        }
    }
    // The command-line host has no GUI run loop to service HAL notifications.
    CFRunLoopRef loop=nullptr;
    AudioObjectPropertyAddress property{kAudioHardwarePropertyRunLoop,kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};
    check(AudioObjectSetPropertyData(kAudioObjectSystemObject,&property,0,nullptr,sizeof(loop),&loop));
    property.mSelector=kAudioHardwarePropertyDefaultOutputDevice;
    AudioDeviceID device=kAudioObjectUnknown; UInt32 size=sizeof(device);
    check(AudioObjectGetPropertyData(kAudioObjectSystemObject,&property,0,nullptr,&size,&device));
    if(device==kAudioObjectUnknown) throw std::runtime_error("no default output device");
    AudioComponentDescription desc{kAudioUnitType_Output,kAudioUnitSubType_HALOutput,kAudioUnitManufacturer_Apple,0,0};
    auto comp=AudioComponentFindNext(nullptr,&desc);if(!comp) throw std::runtime_error("no default output component");
    AudioUnit unit=nullptr;check(AudioComponentInstanceNew(comp,&unit));
    check(AudioUnitSetProperty(unit,kAudioOutputUnitProperty_CurrentDevice,kAudioUnitScope_Global,0,&device,sizeof(device)));
    AudioStreamBasicDescription fmt{48000,kAudioFormatLinearPCM,kAudioFormatFlagIsSignedInteger|kAudioFormatFlagIsPacked,2,1,2,1,16,0};
    check(AudioUnitSetProperty(unit,kAudioUnitProperty_StreamFormat,kAudioUnitScope_Input,0,&fmt,sizeof(fmt)));
    AURenderCallbackStruct cb{output,&p};check(AudioUnitSetProperty(unit,kAudioUnitProperty_SetRenderCallback,kAudioUnitScope_Input,0,&cb,sizeof(cb)));
    check(AudioUnitInitialize(unit));check(AudioOutputUnitStart(unit));std::this_thread::sleep_for(std::chrono::seconds(duration));check(AudioOutputUnitStop(unit));check(AudioUnitUninitialize(unit));check(AudioComponentInstanceDispose(unit));
    if(!p.callbacks){std::cerr<<argv[2]<<": no completed output callbacks, entries="<<p.entered<<"; no timing or underrun measurements available\n";return 1;}
    std::cout<<argv[2]<<": entries="<<p.entered<<" callbacks="<<p.callbacks<<" samples="<<p.played<<" frames/callback="<<p.minFrames<<".."<<p.maxFrames<<" worst_ms="<<p.worstMs<<" overruns="<<p.overruns<<" timeline_gaps="<<p.gaps<<" packet_rejects="<<p.rejects<<" nonzero_samples="<<p.audible<<'\n';
    if(p.driftSwitch){
        int fast=p.receiver.drift_ppm(0),slow=p.receiver.drift_ppm(1);
        std::cout<<"switches="<<p.switches<<" fast_ppm="<<fast<<" slow_ppm="<<slow<<'\n';
        if(p.switches<11 || std::abs(fast-500)>30 || std::abs(slow+500)>30) return 1;
    }
    if(p.sentences){
        std::cout<<"inversions="<<p.inversions<<" checksum_29s="<<p.checksum<<'\n';
        if(p.inversions!=(p.reorder?1200:0)) return 1;
    }
    return p.played<(duration-1)*48000 || !p.audible || p.overruns || p.gaps || p.rejects;
}
