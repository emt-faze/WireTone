#include "host.hpp"
#include <bcrypt.h>
#include <iphlpapi.h>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <stdexcept>

namespace wt {
namespace {
using Clock=std::chrono::steady_clock;
class Cable {
    // WASAPI can publish several 5 ms packets before this writer gets scheduled.
    // This cap limits a stalled connection. The writer sends immediately when ready.
    static constexpr size_t maxQueuedPackets=12;
    Socket socket_;
    std::mutex mutex_;std::condition_variable wake_;std::deque<Packet> queue_;
    bool stopping_=false;std::thread writer_;
public:
    std::atomic<bool> dead{false};
    explicit Cable(SOCKET socket):socket_(socket) {writer_=std::thread([this]{run();});}
    ~Cable(){
        {std::lock_guard<std::mutex> guard(mutex_);stopping_=true;}
        shutdown(socket_.value,SD_BOTH);wake_.notify_one();if(writer_.joinable())writer_.join();
    }
    void put(const Packet& p){
        std::lock_guard<std::mutex> guard(mutex_);
        if(queue_.size()>=maxQueuedPackets) queue_.pop_front();
        queue_.push_back(p);wake_.notify_one();
    }
private:
    void run(){
        while(true){
            Packet p;
            {std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait_for(lock,std::chrono::milliseconds(250),[&]{return stopping_||!queue_.empty();});
                if(stopping_)break;
                if(queue_.empty()) {
                    lock.unlock();fd_set f;FD_ZERO(&f);FD_SET(socket_.value,&f);timeval zero{};
                    if(select(0,&f,nullptr,nullptr,&zero)>0){char ch; if(recv(socket_.value,&ch,1,MSG_PEEK)<=0)break;}
                    continue;
                }
                p=queue_.front();queue_.pop_front();
            }
            if(!sendAll(socket_.value,p.data(),int(p.size())))break;
        }
        dead=true;
    }
};
struct WifiPeer {sockaddr_in address{};Clock::time_point seen;};
std::wstring addresses() {
    ULONG bytes=15*1024;std::vector<BYTE> memory(bytes);
    auto flags=GAA_FLAG_SKIP_ANYCAST|GAA_FLAG_SKIP_MULTICAST|GAA_FLAG_SKIP_DNS_SERVER;
    auto get=[&]{return GetAdaptersAddresses(AF_INET,flags,nullptr,reinterpret_cast<IP_ADAPTER_ADDRESSES*>(memory.data()),&bytes);};
    auto result=get();if(result==ERROR_BUFFER_OVERFLOW){memory.resize(bytes);result=get();}
    std::wstring answer;
    if(result==NO_ERROR)for(auto a=reinterpret_cast<IP_ADAPTER_ADDRESSES*>(memory.data());a;a=a->Next){
        if(a->OperStatus!=IfOperStatusUp || (a->IfType!=IF_TYPE_ETHERNET_CSMACD && a->IfType!=IF_TYPE_IEEE80211)) continue;
        for(auto u=a->FirstUnicastAddress;u;u=u->Next){
            auto ip=reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr);wchar_t buf[INET_ADDRSTRLEN]{};
            if(ip->sin_family!=AF_INET || !InetNtopW(AF_INET,&ip->sin_addr,buf,INET_ADDRSTRLEN))continue;
            if(!answer.empty())answer+=L"  /  ";answer+=buf;
        }
    }
    return answer;
}
}
struct Host::Impl {
    std::atomic<bool> stop{false},wireless{false};
    std::atomic<int> captureMicros{-1};
    std::mutex mutex;std::map<std::string,std::shared_ptr<Cable>> links;
    std::wstring captureState=L"正在打开音频输出",usbState=L"正在检测手机",wifiState;
    Socket udp;std::vector<WifiPeer> peers;std::string pin;
    std::thread usbThread,wifiThread,captureThread;
    Impl(){
        WSADATA ws{};if(WSAStartup(MAKEWORD(2,2),&ws)!=0)throw std::runtime_error("Winsock initialization failed");
        uint32_t random=0;
        if(BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&random),sizeof(random),BCRYPT_USE_SYSTEM_PREFERRED_RNG)!=0)
            throw std::runtime_error("Unable to generate pairing code");
        char digits[7];std::snprintf(digits,sizeof(digits),"%06u",random%1000000);pin=digits;
        usbThread=std::thread([this]{usbLoop();});wifiThread=std::thread([this]{wifiLoop();});
        captureThread=std::thread([this]{capture(stop,[this](const Packet& p){sendPacket(p);},
            [this](std::wstring s){std::lock_guard<std::mutex> l(mutex);captureState=std::move(s);},
            [this](double ms){captureMicros.store(int(ms*1000),std::memory_order_relaxed);});});
    }
    ~Impl(){
        stop=true;
        if(captureThread.joinable())captureThread.join();if(wifiThread.joinable())wifiThread.join();if(usbThread.joinable())usbThread.join();
        links.clear();if(udp.value!=INVALID_SOCKET)closesocket(udp.release());WSACleanup();
    }
    void usbLoop(){
        while(!stop){
            std::string a,b;auto found=findPhones(a,b);std::wstring msg=wide(b)+L"\r\n"+wide(a);
            std::map<std::string,std::shared_ptr<Cable>> retired;
            {std::lock_guard<std::mutex> l(mutex);
                for(auto it=links.begin();it!=links.end();){
                    auto present=std::find_if(found.begin(),found.end(),[&](const Device& d){return d.id==it->first;});
                    if(it->second->dead||present==found.end()){retired.emplace(it->first,it->second);it=links.erase(it);}else ++it;
                }
            }
            retired.clear();
            for(const auto& d:found){
                if(stop)break;
                {std::lock_guard<std::mutex> l(mutex);if(links.count(d.id))continue;}
                SOCKET s=connectPhone(d);
                if(s==INVALID_SOCKET){msg+=L"\r\n"+wide(d.name)+L"：请在设备上打开「线声」并选 USB";continue;}
                auto cable=std::make_shared<Cable>(s);
                std::lock_guard<std::mutex> l(mutex);links.emplace(d.id,std::move(cable));
            }
            {std::lock_guard<std::mutex> l(mutex);usbState=msg;}
            for(int i=0;i<8&&!stop;++i)std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    void wifiLoop(){
        while(!stop){
            if(!wireless){
                {std::lock_guard<std::mutex> l(mutex);peers.clear();if(udp.value!=INVALID_SOCKET)closesocket(udp.release());wifiState.clear();}
                std::this_thread::sleep_for(std::chrono::milliseconds(100));continue;
            }
            if(udp.value==INVALID_SOCKET){
                Socket s(socket(AF_INET,SOCK_DGRAM,0));sockaddr_in local{};local.sin_family=AF_INET;local.sin_port=htons(wifiPort);
                if(s.value==INVALID_SOCKET||bind(s.value,(sockaddr*)&local,sizeof(local))!=0){
                    {std::lock_guard<std::mutex> l(mutex);wifiState=L"Wi-Fi 端口不可用";}
                    std::this_thread::sleep_for(std::chrono::milliseconds(400));continue;
                }
                u_long nonblock=1;ioctlsocket(s.value,FIONBIO,&nonblock);
                std::lock_guard<std::mutex> l(mutex);udp.value=s.release();wifiState=L"";
            }
            fd_set read;FD_ZERO(&read);FD_SET(udp.value,&read);timeval timeout{0,100000};
            if(select(0,&read,nullptr,nullptr,&timeout)>0){
                char buffer[64];sockaddr_in remote{};int n=sizeof(remote);
                auto size=recvfrom(udp.value,buffer,sizeof(buffer),0,(sockaddr*)&remote,&n);
                std::lock_guard<std::mutex> l(mutex);
                auto match=[&](const WifiPeer& p){return p.address.sin_addr.s_addr==remote.sin_addr.s_addr && p.address.sin_port==remote.sin_port;};
                auto it=std::find_if(peers.begin(),peers.end(),match);
                if(size==10 && !std::memcmp(buffer,"WTJ1",4)){
                    bool good=!std::memcmp(buffer+4,pin.data(),6) && (it!=peers.end()||peers.size()<16);
                    if(good){
                        if(it==peers.end())peers.push_back({remote,Clock::now()});else it->seen=Clock::now();
                    }
                    sendto(udp.value,good?"WTK1":"WTN1",4,0,(sockaddr*)&remote,n);
                } else if(size==4 && !std::memcmp(buffer,"WTX1",4) && it!=peers.end())peers.erase(it);
            }
            std::lock_guard<std::mutex> l(mutex);
            peers.erase(std::remove_if(peers.begin(),peers.end(),[](const WifiPeer& p){
                return Clock::now()-p.seen>std::chrono::seconds(4);}),peers.end());
        }
    }
    void sendPacket(const Packet& p){
        std::lock_guard<std::mutex> l(mutex);
        for(auto& pair:links)if(!pair.second->dead)pair.second->put(p);
        if(wireless && udp.value!=INVALID_SOCKET)for(const auto& peer:peers)
            sendto(udp.value,reinterpret_cast<const char*>(p.data()),int(p.size()),0,(const sockaddr*)&peer.address,sizeof(peer.address));
    }
};
Host::Host():impl_(new Impl){}
Host::~Host()=default;
double Host::captureDelayMs() const {return impl_->captureMicros.load(std::memory_order_relaxed)/1000.0;}
void Host::enableWifi(bool enabled){impl_->wireless=enabled;}
HostView Host::view(){
    std::lock_guard<std::mutex> l(impl_->mutex);
    return {impl_->captureState,impl_->usbState,impl_->links.size(),impl_->peers.size(),impl_->wireless.load()};
}
std::wstring Host::status(){
    auto state=view();
    return state.capture+L"\r\n\r\n"+state.usbDetail+L"\r\n\r\n正在接收：USB "+
           std::to_wstring(state.usbCount)+L" 台    Wi-Fi "+std::to_wstring(state.wifiCount)+L" 台";
}
std::wstring Host::wifiInfo(){
    if(!impl_->wireless)return L"手机打开「线声」，选择 USB，再插入数据线。";
    std::wstring error;{std::lock_guard<std::mutex> l(impl_->mutex);error=impl_->wifiState;}
    if(!error.empty())return error;
    return L"电脑地址   "+addresses()+L"\r\n连接码       "+wide(impl_->pin);
}
}
