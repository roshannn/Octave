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
    std::array<std::array<Packet,50>,8> clips;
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
            if(p.rendered%packet_size==0) for(int s=0;s<8;++s){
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
    }
    p.played+=frames; ++p.callbacks;p.minFrames=std::min(p.minFrames,int(frames));p.maxFrames=std::max(p.maxFrames,int(frames));
    double ms=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();p.worstMs=std::max(ms,p.worstMs);p.overruns+=(ms>frames/48.0);
    return noErr;
}
static void check(OSStatus status){if(status!=noErr) throw std::runtime_error("Core Audio OSStatus "+std::to_string(status));}
int main(int argc,char** argv){
    if(argc!=3 || (std::string(argv[2])!="clean" && std::string(argv[2])!="impaired")){std::cerr<<"usage: device_playback fixture_dir clean|impaired\n";return 2;}
    Playback p;p.impaired=std::string(argv[2])=="impaired";
    for(int s=0;s<8;++s){
        std::array<int16_t,16000> raw;std::ifstream in(std::string(argv[1])+"/"+std::to_string(s)+".raw",std::ios::binary);
        if(!in.read(reinterpret_cast<char*>(raw.data()),sizeof(raw))) throw std::runtime_error("expected one second of mono 16 kHz s16le PCM per speaker");
        Encoder encoder;
        for(int n=0;n<50;++n){Frame frame;for(int i=0;i<packet_size;++i){int j=(n*packet_size+i+1200*s)%48000;int a=raw[j/3],b=raw[(j/3+1)%16000];frame[i]=(a*(3-j%3)+b*(j%3))/96;}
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
    check(AudioUnitInitialize(unit));check(AudioOutputUnitStart(unit));std::this_thread::sleep_for(std::chrono::seconds(10));check(AudioOutputUnitStop(unit));check(AudioUnitUninitialize(unit));check(AudioComponentInstanceDispose(unit));
    if(!p.callbacks){std::cerr<<argv[2]<<": no completed output callbacks, entries="<<p.entered<<"; no timing or underrun measurements available\n";return 1;}
    std::cout<<argv[2]<<": entries="<<p.entered<<" callbacks="<<p.callbacks<<" samples="<<p.played<<" frames/callback="<<p.minFrames<<".."<<p.maxFrames<<" worst_ms="<<p.worstMs<<" overruns="<<p.overruns<<" timeline_gaps="<<p.gaps<<" packet_rejects="<<p.rejects<<" nonzero_samples="<<p.audible<<'\n';
    return p.played<9*48000 || !p.audible || p.overruns || p.gaps || p.rejects;
}
