#include "../common/audio.hpp"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"Failed at line %d: %s\n",__LINE__,#x);std::exit(1);}}while(false)
int main(){
    wt::Playback out; wt::Sequencer seq; wt::Packet p{};
    auto push=[&](uint32_t n,int16_t tone,bool wifi=false){
        wt::initPacket(p,n);
        for(unsigned i=0;i<wt::block;++i){wt::put16(p.data()+12+i*4,uint16_t(tone));wt::put16(p.data()+14+i*4,uint16_t(-tone));}
        return seq.accept(p.data(),p.size(),out,wifi);
    };
    std::array<int16_t,wt::block*2> samples{};
    out.startLink(false);CHECK(push(0xffffffff,123));out.render(samples.data(),wt::block);CHECK(samples[0]==0);
    CHECK(push(0,321));out.render(samples.data(),wt::block);CHECK(samples[0]==123 && samples[1]==-123);
    CHECK(!push(0,88));CHECK(push(2,456));
    out.render(samples.data(),wt::block);CHECK(samples[0]==321);
    out.render(samples.data(),wt::block);CHECK(samples[0]==0);
    out.render(samples.data(),wt::block);CHECK(samples[0]==456);
    out.render(samples.data(),wt::block);CHECK(out.underruns()==1);
    out.startLink(true);seq.reset();
    for(int i=0;i<50;++i)CHECK(push(i,int16_t(i),true));
    out.render(samples.data(),wt::block);CHECK(out.trims()>0);CHECK(samples[0]==46);
    CHECK(!seq.accept(p.data(),4,out,true));std::puts("USB/Wi-Fi buffering, late/lost packets, wraparound and live-edge recovery passed.");
}
