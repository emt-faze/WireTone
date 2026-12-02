#include "../windows/host.hpp"
#include <mmsystem.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>

using Clock=std::chrono::steady_clock;
int main(){
    wt::Host host;host.enableWifi(true);
    wt::Socket client(socket(AF_INET,SOCK_DGRAM,0));
    sockaddr_in dest{};dest.sin_family=AF_INET;dest.sin_port=htons(wt::wifiPort);dest.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    if(connect(client.value,(sockaddr*)&dest,sizeof(dest))!=0) return 2;
    DWORD timeout=250;setsockopt(client.value,SOL_SOCKET,SO_RCVTIMEO,(char*)&timeout,sizeof(timeout));
    std::string pin;unsigned count=0;
    for(unsigned i=0;i<25;++i){
        auto text=host.wifiInfo();
        if(text.size()>=6 && text.find(L"连接码")!=std::wstring::npos){
            auto tail=text.substr(text.size()-6);pin.assign(tail.begin(),tail.end());
        }
        if(!pin.empty() && host.status().find(L"已就绪")!=std::wstring::npos)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if(pin.size()!=6 || host.status().find(L"已就绪")==std::wstring::npos){std::puts("Windows output or Wi-Fi not ready");return 3;}
    auto join=[&](std::string code,const char* expected){
        auto message="WTJ1"+code;std::array<char,1100> data{};
        for(int i=0;i<5;++i){
            send(client.value,message.data(),int(message.size()),0);
            if(recv(client.value,data.data(),int(data.size()),0)==4 && !std::memcmp(data.data(),expected,4))return true;
        }
        return false;
    };
    if(!join(pin=="000000"?"000001":"000000","WTN1") || !join(pin,"WTK1")){std::puts("Pairing failed");return 4;}
    // Exercise the real Windows render device and capture its output via WASAPI.
    // No desktop audio is written to disk. Identify our waveform by correlation.
    constexpr unsigned length=wt::rate/2;
    std::vector<BYTE> wav(44+length*4);
    std::memcpy(wav.data(),"RIFF",4);wt::put32(wav.data()+4,unsigned(wav.size())-8);
    std::memcpy(wav.data()+8,"WAVEfmt ",8);wt::put32(wav.data()+16,16);
    wt::put16(wav.data()+20,1);wt::put16(wav.data()+22,2);wt::put32(wav.data()+24,wt::rate);
    wt::put32(wav.data()+28,wt::rate*4);wt::put16(wav.data()+32,4);wt::put16(wav.data()+34,16);
    std::memcpy(wav.data()+36,"data",4);wt::put32(wav.data()+40,length*4);
    constexpr double tau=6.283185307179586, hz=1000;
    for(unsigned i=0;i<length;++i){
        auto sample=int16_t(5600*std::sin(tau*hz*i/wt::rate));
        wt::put16(wav.data()+44+i*4,uint16_t(sample));wt::put16(wav.data()+46+i*4,uint16_t(sample));
    }
    auto begin=Clock::now();
    if(!PlaySoundW((LPCWSTR)wav.data(),nullptr,SND_MEMORY|SND_ASYNC|SND_NODEFAULT))return 5;
    unsigned matching=0;long first=-1;
    while(Clock::now()-begin<std::chrono::seconds(2)){
        wt::Packet packet;
        int n=recv(client.value,(char*)packet.data(),int(packet.size()),0);
        if(n<0 || !wt::validPacket(packet.data(),unsigned(n)))continue;
        ++count;double re=0,im=0,power=0;
        for(unsigned i=0;i<wt::block;++i){
            double sample=int16_t(wt::u16(packet.data()+wt::header+i*4));
            re+=sample*std::cos(tau*hz*i/wt::rate);im+=sample*std::sin(tau*hz*i/wt::rate);power+=sample*sample;
        }
        if(power>1e4 && (re*re+im*im)*2>0.65*power*wt::block){
            if(first<0)first=long(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-begin).count());
            if(++matching>=12)break;
        }
    }
    PlaySoundW(nullptr,nullptr,0);
    std::printf("WASAPI -> UDP loopback: packets=%u, matching 1kHz=%u, first matching packet after PlaySound call=%ld ms\n",count,matching,first);
    std::printf("WASAPI first-frame timestamp to sender dispatch (last packet): %.2f ms\n",host.captureDelayMs());
    return matching>=12?0:6;
}
