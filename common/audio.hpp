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

// One producer and one render callback. Atomic stereo frames keep an overrun
// safe even when the output device is suspended halfway through a callback.
class Playback {
    static constexpr uint32_t capacity=8192;
    std::array<std::atomic<uint32_t>,capacity> frames_{};
    std::atomic<uint64_t> written_{0}, floor_{0};
    uint64_t read_=0;
    std::atomic<uint32_t> generation_{0};
    uint32_t renderedGeneration_=0;
    bool primed_=false;
    std::atomic<unsigned> target_{480}, depth_{0}, underruns_{0}, trims_{0};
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
        std::memset(output,0,size_t(count)*4);
        const auto generation=generation_.load(std::memory_order_acquire);
        const auto floor=floor_.load(std::memory_order_acquire);
        const auto end=written_.load(std::memory_order_acquire);
        if(renderedGeneration_!=generation || read_<floor) {read_=floor; primed_=false; renderedGeneration_=generation;}
        unsigned goal=target_.load(std::memory_order_relaxed);
        uint64_t available=end-read_;
        if(available>goal+block*4) {
            read_=end-goal; available=goal; ++trims_;
        }
        if(!primed_ && available<std::max(goal,count)) {depth_.store(unsigned(available)); return;}
        primed_=true;
        unsigned take=unsigned(std::min<uint64_t>(available,count));
        for(unsigned i=0;i<take;++i) {
            auto f=frames_[(read_+i)%capacity].load(std::memory_order_relaxed);
            output[2*i]=int16_t(f); output[2*i+1]=int16_t(f>>16);
        }
        read_+=take;
        if(take<count) {primed_=false; ++underruns_;}
        depth_.store(unsigned(end-read_),std::memory_order_relaxed);
    }
    unsigned depthMs() const {return depth_.load()/48;}
    unsigned underruns() const {return underruns_.load();}
    unsigned trims() const {return trims_.load();}
};

// A late UDP packet must never make already-played audio repeat. One missing
// packet is concealed with silence; a long interruption restarts at live audio.
class Sequencer {
    bool started_ = false;
    uint32_t next_ = 0;
public:
    void reset() {started_=false;}
    bool accept(const uint8_t* p, unsigned n, Playback& out, bool wifi) {
        if(!validPacket(p,n)) return false;
        uint32_t seq=u32(p+4);
        if(started_) {
            int32_t distance=int32_t(seq-next_);
            if(distance<0) return false;
            if(distance<=2) {for(int i=0;i<distance;++i) out.push(nullptr);}
            else out.startLink(wifi);
        }
        started_=true; next_=seq+1; out.push(p+header); return true;
    }
};
}
