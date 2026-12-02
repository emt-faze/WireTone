#include "receiver.hpp"
#include <arpa/inet.h>
#include <chrono>
#include <cerrno>
#include <cstdio>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace wt {
namespace {
using Clock=std::chrono::steady_clock;
struct Fd {int n; ~Fd(){if(n>=0) close(n);} };
bool readable(int fd,int ms) {
    pollfd item{fd,POLLIN,0};
    return poll(&item,1,ms)>0 && (item.revents&(POLLIN|POLLERR|POLLHUP));
}
}
void Receiver::report(const std::string& text) {std::lock_guard<std::mutex> g(mutex_);status_=text;}
std::string Receiver::status() const {std::lock_guard<std::mutex> g(mutex_);return status_;}
void Receiver::stop() {
    stopping_=true;
    if(worker_.joinable()) worker_.join();
    audio.startLink(false);
    report("未连接");
}
void Receiver::start(bool wireless, const std::string& host, const std::string& pin) {
    stop(); stopping_=false; audio.startLink(wireless);
    worker_=std::thread([this,wireless,host,pin]{if(wireless) wifi(host,pin); else usb();});
}
void Receiver::usb() {
    Fd server{socket(AF_INET,SOCK_STREAM,0)};
    int on=1;
    sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_port=htons(usbPort);
    addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    if(server.n<0 || setsockopt(server.n,SOL_SOCKET,SO_REUSEADDR,&on,sizeof(on))<0 ||
       bind(server.n,(sockaddr*)&addr,sizeof(addr))<0 || listen(server.n,2)<0) {
        report("USB 接收端口不可用，请重新连接");return;
    }
    while(!stopping_) {
        report("等待 USB · 请连接数据线并打开电脑端");
        while(!stopping_ && !readable(server.n,100)) {}
        if(stopping_) break;
        Fd peer{accept(server.n,nullptr,nullptr)};
        if(peer.n<0) continue;
        setsockopt(peer.n,IPPROTO_TCP,TCP_NODELAY,&on,sizeof(on));
#ifdef SO_NOSIGPIPE
        setsockopt(peer.n,SOL_SOCKET,SO_NOSIGPIPE,&on,sizeof(on));
#endif
#ifdef MSG_NOSIGNAL
        constexpr int options=MSG_NOSIGNAL;
#else
        constexpr int options=0;
#endif
        if(send(peer.n,"WTR1",4,options)!=4) continue;
        audio.startLink(false); Sequencer seq; Packet p{};size_t used=0;
        report("USB 已连接");
        while(!stopping_) {
            if(!readable(peer.n,100)) continue;
            auto got=recv(peer.n,p.data()+used,p.size()-used,0);
            if(got<=0) break;
            used+=size_t(got);
            if(used==p.size()) {
                if(!validPacket(p.data(),unsigned(p.size()))) break;
                seq.accept(p.data(),unsigned(p.size()),audio,false); used=0;
            }
        }
        audio.startLink(false);
    }
}
void Receiver::wifi(std::string host,std::string pin) {
    sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_port=htons(wifiPort);
    if(inet_pton(AF_INET,host.c_str(),&addr.sin_addr)!=1 || pin.size()!=6 ||
       pin.find_first_not_of("0123456789")!=std::string::npos) {
        report("请输入电脑显示的 IPv4 地址和六位连接码");return;
    }
    Fd peer{socket(AF_INET,SOCK_DGRAM,0)};
    if(peer.n<0 || connect(peer.n,(sockaddr*)&addr,sizeof(addr))<0) {report("无线网络不可用");return;}
    std::string join="WTJ1"+pin; auto next=Clock::now();
    auto last=next; bool paired=false;
    Sequencer seq; std::array<uint8_t,packetBytes+1> buf{};
    report("正在连接 Wi-Fi · 检查电脑地址和连接码");
    while(!stopping_) {
        auto now=Clock::now();
        if(now>=next) {send(peer.n,join.data(),join.size(),0); next=now+std::chrono::seconds(1);}
        if(paired && now-last>std::chrono::seconds(4)) {
            paired=false; seq.reset(); audio.startLink(true); report("Wi-Fi 已断开 · 正在重连");
        }
        if(!readable(peer.n,100)) continue;
        auto n=recv(peer.n,buf.data(),buf.size(),0);
        if(n==4 && !std::memcmp(buf.data(),"WTN1",4)) {
            report("连接码错误，请核对电脑端"); paired=false; seq.reset(); audio.startLink(true);continue;
        }
        if(n==4 && !std::memcmp(buf.data(),"WTK1",4)) {
            if(!paired){audio.startLink(true);seq.reset();report("Wi-Fi 已连接");}
            last=Clock::now();paired=true;continue;
        }
        if(paired && n>0 && seq.accept(buf.data(),unsigned(n),audio,true)) last=Clock::now();
    }
    send(peer.n,"WTX1",4,0);
}
}
