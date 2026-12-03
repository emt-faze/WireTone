#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include "../common/audio.hpp"
#include <functional>
#include <string>
#include <vector>
#include <memory>

namespace wt {
struct Socket {
    SOCKET value=INVALID_SOCKET;
    explicit Socket(SOCKET h=INVALID_SOCKET):value(h){}
    Socket(Socket const&)=delete;
    Socket& operator=(Socket const&)=delete;
    ~Socket(){if(value!=INVALID_SOCKET) closesocket(value);}
    SOCKET release(){auto h=value;value=INVALID_SOCKET;return h;}
};
struct Device {std::string id,name; int appleId=-1;};
SOCKET connectLocal(uint16_t port);
bool sendAll(SOCKET s,const void* ptr,int n);
bool readAll(SOCKET s,void* ptr,int n);
std::vector<Device> findPhones(std::string& androidStatus,std::string& appleStatus);
SOCKET connectPhone(const Device& dev);
void capture(const std::atomic<bool>& stop,const std::function<void(const Packet&)>& send,
             const std::function<void(std::wstring)>& status,const std::function<void(double)>& timing);
struct HostView {
    std::wstring capture,usbDetail;
    size_t usbCount=0,wifiCount=0;
    bool wifiEnabled=false;
};
class Host {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    Host();
    ~Host();
    void enableWifi(bool enabled);
    HostView view();
    std::wstring status();
    std::wstring wifiInfo();
    double captureDelayMs() const;
};
std::wstring wide(const std::string& value);
}
