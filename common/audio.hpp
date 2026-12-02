#pragma once
#include <array>
#include <atomic>
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace wt {
constexpr unsigned rate = 48000, block = 240, header = 12, packetBytes = header + block * 4;
constexpr uint16_t usbPort = 47360, wifiPort = 47361;
inline uint16_t u16(const uint8_t* p) { return uint16_t(p[0] | uint16_t(p[1]) << 8); }
inline uint32_t u32(const uint8_t* p) { return u16(p) | uint32_t(u16(p+2)) << 16; }
inline void put16(uint8_t* p, unsigned v) { p[0]=uint8_t(v); p[1]=uint8_t(v>>8); }
inline void put32(uint8_t* p, uint32_t v) { put16(p,v); put16(p+2,v>>16); }
using Packet = std::array<uint8_t,packetBytes>;
inline void initPacket(Packet& p, uint32_t sequence) {
    std::memcpy(p.data(),"WTA1",4); put32(p.data()+4,sequence);
    put16(p.data()+8,block); put16(p.data()+10,0);
}
inline bool validPacket(const uint8_t* p, unsigned size) {
    return size == packetBytes && !std::memcmp(p,"WTA1",4) && u16(p+8)==block && u16(p+10)==0;
}

constexpr unsigned fadeFrames = rate / 1000;
inline uint32_t blendFrame(uint32_t from, uint32_t to, unsigned step) {
    auto channel = [step](int16_t a, int16_t b) {
        return uint16_t(int(a) + (int(b) - int(a)) * int(step) / int(fadeFrames));
    };
    return uint32_t(channel(int16_t(from), int16_t(to))) |
           uint32_t(channel(int16_t(from >> 16), int16_t(to >> 16))) << 16;
}

// One producer and one render callback. Atomic stereo frames keep an overrun
// safe even when the output device is suspended halfway through a callback.
class Playback {
    static constexpr uint32_t capacity=8192;
    std::array<std::atomic<uint32_t>,capacity> frames_{};
    std::atomic<uint64_t> written_{0}, floor_{0};
    uint64_t read_=0;
    std::atomic<uint32_t> generation_{0};
    uint32_t renderedGeneration_=0;
    bool primed_=false, playingData_=false;
    unsigned extraFrames_=0, silentFrames_=0;
    uint32_t lastOutput_=0, fadeFrom_=0;
    unsigned fadeStep_=fadeFrames;
    std::atomic<unsigned> target_{480}, depth_{0}, underruns_{0}, trims_{0};

    void startFade() {
        fadeFrom_=lastOutput_;
        fadeStep_=0;
    }
    void writeFrame(int16_t* output, uint32_t frame) {
        lastOutput_ = fadeStep_ < fadeFrames ? blendFrame(fadeFrom_,frame,++fadeStep_) : frame;
        output[0]=int16_t(lastOutput_);
        output[1]=int16_t(lastOutput_ >> 16);
    }
public:
    void startLink(bool wifi) {
        target_.store(wifi ? 960u : 480u);
        floor_.store(written_.load(std::memory_order_acquire),std::memory_order_release);
        generation_.fetch_add(1,std::memory_order_release);
    }
    void push(const uint8_t* pcm, unsigned count=block) {
        const auto pos=written_.load(std::memory_order_relaxed);
        for(unsigned i=0;i<count;++i)
            frames_[(pos+i)%capacity].store(pcm ? u32(pcm+i*4) : 0,std::memory_order_relaxed);
        written_.store(pos+count,std::memory_order_release);
    }
    void render(int16_t* output, unsigned count) {
        if(!count) return;
        const auto generation=generation_.load(std::memory_order_acquire);
        const auto floor=floor_.load(std::memory_order_acquire);
        const auto end=written_.load(std::memory_order_acquire);
        bool discontinuity=renderedGeneration_!=generation || read_<floor;
        if(discontinuity) {
            read_=floor; primed_=false; extraFrames_=0; silentFrames_=0;
            renderedGeneration_=generation;
        }
        auto base=std::max(count,target_.load(std::memory_order_relaxed));
        const auto goal=std::min<uint64_t>(capacity,uint64_t(base)+extraFrames_);
        uint64_t available=end-read_;
        if(available>std::min<uint64_t>(capacity,goal+block*4)) {
            read_=end-goal; available=goal; ++trims_; discontinuity=true;
        }
        if(available>=goal) primed_=true;
        unsigned take=primed_ ? unsigned(std::min<uint64_t>(available,count)) : 0;
        if(take && (discontinuity || !playingData_)) startFade();
        for(unsigned i=0;i<take;++i) {
            auto f=frames_[(read_+i)%capacity].load(std::memory_order_relaxed);
            writeFrame(output+2*i,f);
        }
        read_+=take;
        if(take) {playingData_=true; silentFrames_=0;}
        if(take<count) {
            if(primed_) {
                primed_=false; ++underruns_;
                extraFrames_=std::min(extraFrames_+block,4*block);
            }
            if(playingData_) {startFade(); playingData_=false;}
            unsigned i=take;
            while(i<count && fadeStep_<fadeFrames) {writeFrame(output+2*i,0); ++i;}
            std::memset(output+2*i,0,size_t(count-i)*4);
            constexpr unsigned idleFrames=rate/4;
            silentFrames_+=std::min(count-take,idleFrames-silentFrames_);
            if(silentFrames_==idleFrames) extraFrames_=0;
        }
        depth_.store(unsigned(end-read_),std::memory_order_relaxed);
    }
    unsigned depthMs() const {return depth_.load()/48;}
    unsigned underruns() const {return underruns_.load();}
    unsigned trims() const {return trims_.load();}
};

// Reconstruct only the edges of a short gap; the middle stays silent.
// A late packet must never make already-played audio repeat.
class Sequencer {
    bool started_ = false;
    uint32_t next_ = 0, previousFrame_ = 0;
    void fillGap(unsigned packets, uint32_t nextFrame, Playback& out) {
        for(unsigned n=0;n<packets;++n) {
            std::array<uint8_t,block*4> replacement{};
            for(unsigned i=0;i<fadeFrames;++i) {
                if(n==0) put32(replacement.data()+i*4,blendFrame(previousFrame_,0,i+1));
                if(n+1==packets) put32(replacement.data()+(block-fadeFrames+i)*4,blendFrame(0,nextFrame,i+1));
            }
            out.push(replacement.data());
        }
    }
public:
    void reset() {started_=false;}
    bool accept(const uint8_t* p, unsigned n, Playback& out, bool wifi) {
        if(!validPacket(p,n)) return false;
        uint32_t seq=u32(p+4);
        if(started_) {
            int32_t distance=int32_t(seq-next_);
            if(distance<0) return false;
            if(distance>2) out.startLink(wifi);
            else if(distance>0) fillGap(unsigned(distance),u32(p+header),out);
        }
        started_=true; next_=seq+1; previousFrame_=u32(p+header+(block-1)*4);
        out.push(p+header); return true;
    }
};
}
