#include "../common/audio.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(x) do { if(!(x)) { std::fprintf(stderr,"Failed at line %d: %s\n",__LINE__,#x); std::exit(1); } } while(false)
using Samples=std::array<int16_t,2*wt::block>;

struct Stream {
    wt::Playback out;
    wt::Sequencer seq;
    wt::Packet packet{};
    bool wifi;
    explicit Stream(bool wireless=false):wifi(wireless) {out.startLink(wifi);}
    bool send(uint32_t number,int16_t value) {
        wt::initPacket(packet,number);
        for(unsigned i=0;i<wt::block;++i) {
            auto pcm=packet.data()+wt::header+4*i;
            wt::put16(pcm,uint16_t(value));
            wt::put16(pcm+2,uint16_t(-int(value)));
        }
        return seq.accept(packet.data(),unsigned(packet.size()),out,wifi);
    }
};

void checkTransitions(const int16_t* samples,unsigned frames,int& previous) {
    constexpr int maxStep=(29000+int(wt::fadeFrames)-1)/int(wt::fadeFrames);
    for(unsigned i=0;i<frames;++i) {
        CHECK(std::abs(int(samples[2*i])-previous)<=maxStep);
        CHECK(samples[2*i+1]==-samples[2*i]);
        previous=samples[2*i];
    }
}

void shortGaps(unsigned missing) {
    Stream stream;
    Samples samples{};
    CHECK(stream.send(0xffffffffu,29000));
    stream.out.render(samples.data(),wt::block);
    CHECK(samples.back()==0);
    CHECK(stream.send(0,29000));
    CHECK(!stream.send(0,-77));
    CHECK(stream.send(missing+1,-29000));
    int previous=0;
    for(unsigned i=0;i<2+missing+1;++i) {
        stream.out.render(samples.data(),wt::block);
        checkTransitions(samples.data(),wt::block,previous);
        if(i<2) CHECK(previous==29000);
        if(i>=2 && i<2+missing) CHECK(samples[wt::block]==0);
    }
    CHECK(previous==-29000);
    CHECK(!stream.seq.accept(stream.packet.data(),4,stream.out,false));
    CHECK(stream.out.underruns()==0);
}

void partialUnderrunAndRecovery() {
    Stream stream;
    CHECK(stream.send(0,29000) && stream.send(1,29000));
    std::array<int16_t,2*480> samples{};
    stream.out.render(samples.data(),472);
    int previous=samples[2*471];
    CHECK(previous==29000);
    for(unsigned count:{16u,16u,64u}) {
        stream.out.render(samples.data(),count);
        checkTransitions(samples.data(),count,previous);
    }
    CHECK(previous==0 && stream.out.underruns()==1);
    CHECK(stream.send(2,-29000) && stream.send(3,-29000));
    stream.out.render(samples.data(),wt::block);
    CHECK(samples.front()==0 && samples[2*wt::block-1]==0);
    CHECK(stream.send(4,-29000));
    stream.out.render(samples.data(),wt::block);
    checkTransitions(samples.data(),wt::block,previous);
    CHECK(previous==-29000 && stream.out.underruns()==1);
}

uint32_t sourceFrame(uint32_t n) {
    return ((n*1664525u+1013904223u)>>16) | (((n+1151u)*2246822519u)&0xffff0000u);
}

void continuousPcm(unsigned count,bool wifi) {
    Stream stream(wifi);
    std::vector<int16_t> samples(2*count);
    uint32_t sent=0,played=0,number=0;
    for(unsigned cycle=0;cycle<100;++cycle) {
        while(sent-played<std::max(wifi?960u:480u,count)) {
            wt::initPacket(stream.packet,number++);
            for(unsigned i=0;i<wt::block;++i)
                wt::put32(stream.packet.data()+wt::header+i*4,sourceFrame(sent+i));
            CHECK(stream.seq.accept(stream.packet.data(),unsigned(stream.packet.size()),stream.out,wifi));
            sent+=wt::block;
        }
        stream.out.render(samples.data(),count);
        for(unsigned i=0;i<count;++i,++played) {
            uint32_t frame=sourceFrame(played);
            if(played<wt::fadeFrames) frame=wt::blendFrame(0,frame,played+1);
            CHECK(samples[2*i]==int16_t(frame) && samples[2*i+1]==int16_t(frame>>16));
        }
    }
    CHECK(stream.out.trims()==0 && stream.out.underruns()==0);
}

void recurringJitter(bool wifi) {
    Stream stream(wifi);
    Samples samples{};
    unsigned sent=0,stableUnderruns=0;
    for(unsigned tick=0;tick<400;++tick) {
        // Three consecutive packets are held for 15 ms and arrive in a burst.
        unsigned phase=tick%40;
        if(phase<12 || phase>14)
            while(sent<tick+2) {CHECK(stream.send(sent,29000)); ++sent;}
        stream.out.render(samples.data(),wt::block);
        if(tick==159) stableUnderruns=stream.out.underruns();
        if(tick>=160) CHECK(samples.front()==29000 && samples.back()==-29000);
    }
    CHECK(stableUnderruns<=2 && stream.out.underruns()==stableUnderruns);
    CHECK(stream.out.trims()==0);
}

void liveEdgeAndReconnect() {
    Stream stream(true);
    Samples samples{};
    for(unsigned i=0;i<50;++i) CHECK(stream.send(i,int16_t(i)));
    stream.out.render(samples.data(),wt::block);
    CHECK(stream.out.trims()==1 && samples.back()==-46);
    CHECK(stream.send(60,1000));
    stream.out.render(samples.data(),wt::block);
    CHECK(samples.front()>0 && samples.back()==0);
    for(unsigned i=61;i<=63;++i) CHECK(stream.send(i,1000));
    stream.out.render(samples.data(),wt::block);
    CHECK(samples.front()<1000 && samples.back()==-1000);
}

int main() {
    shortGaps(1);
    shortGaps(2);
    partialUnderrunAndRecovery();
    for(bool wifi:{false,true}) {
        for(unsigned count:{128u,240u,256u,480u,512u,960u,1024u,1536u,2048u,4096u})
            continuousPcm(count,wifi);
        recurringJitter(wifi);
    }
    liveEdgeAndReconnect();
    std::puts("USB and Wi-Fi: stereo PCM, callback sizes 128-4096, loud gaps, jitter, wraparound and live-edge recovery passed.");
}
