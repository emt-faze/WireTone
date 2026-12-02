#include "host.hpp"
#include <chrono>
#include <sstream>
#include <cctype>
#include <cstdio>

namespace wt {
bool sendAll(SOCKET s,const void* ptr,int n) {
    auto p=static_cast<const char*>(ptr);
    while(n>0) {int sent=send(s,p,n,0);if(sent<=0) return false;p+=sent;n-=sent;}
    return true;
}
bool readAll(SOCKET s,void* ptr,int n) {
    auto p=static_cast<char*>(ptr);
    while(n>0) {int got=recv(s,p,n,0);if(got<=0) return false;p+=got;n-=got;}
    return true;
}
SOCKET connectLocal(uint16_t port) {
    Socket s(socket(AF_INET,SOCK_STREAM,IPPROTO_TCP));
    if(s.value==INVALID_SOCKET) return INVALID_SOCKET;
    sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);addr.sin_port=htons(port);
    u_long nonblocking=1;
    ioctlsocket(s.value,FIONBIO,&nonblocking);
    if(connect(s.value,(sockaddr*)&addr,sizeof(addr))==SOCKET_ERROR) {
        if(WSAGetLastError()!=WSAEWOULDBLOCK) return INVALID_SOCKET;
        fd_set w,e;FD_ZERO(&w);FD_ZERO(&e);FD_SET(s.value,&w);FD_SET(s.value,&e);timeval tv{0,240000};
        if(select(0,nullptr,&w,&e,&tv)<=0 || FD_ISSET(s.value,&e)) return INVALID_SOCKET;
        int err=0,len=sizeof(err);
        if(getsockopt(s.value,SOL_SOCKET,SO_ERROR,(char*)&err,&len)!=0 || err) return INVALID_SOCKET;
    }
    nonblocking=0;ioctlsocket(s.value,FIONBIO,&nonblocking);
    DWORD ms=900;int one=1;
    setsockopt(s.value,SOL_SOCKET,SO_RCVTIMEO,(char*)&ms,sizeof(ms));
    setsockopt(s.value,SOL_SOCKET,SO_SNDTIMEO,(char*)&ms,sizeof(ms));
    setsockopt(s.value,IPPROTO_TCP,TCP_NODELAY,(char*)&one,sizeof(one));
    return s.release();
}
std::wstring wide(const std::string& value) {
    int n=MultiByteToWideChar(CP_UTF8,0,value.data(),int(value.size()),nullptr,0);
    std::wstring result(n,0);
    if(n) MultiByteToWideChar(CP_UTF8,0,value.data(),int(value.size()),&result[0],n);
    return result;
}
namespace {
std::wstring env(const wchar_t* name) {
    wchar_t buf[32768];auto n=GetEnvironmentVariableW(name,buf,32768);
    return n && n<32768 ? std::wstring(buf,n) : L"";
}
std::wstring adbPath() {
    wchar_t path[32768]{};GetModuleFileNameW(nullptr,path,32768);
    std::wstring base(path);base=base.substr(0,base.find_last_of(L"\\/")+1);
    std::vector<std::wstring> list={env(L"WIRETONE_ADB"),base+L"platform-tools\\adb.exe",base+L"adb.exe",
        env(L"LOCALAPPDATA")+L"\\WireTone\\platform-tools\\adb.exe",env(L"LOCALAPPDATA")+L"\\Android\\Sdk\\platform-tools\\adb.exe"};
    for(auto key:{L"ANDROID_HOME",L"ANDROID_SDK_ROOT"}) {auto root=env(key);if(!root.empty()) list.push_back(root+L"\\platform-tools\\adb.exe");}
    if(SearchPathW(nullptr,L"adb.exe",nullptr,32768,path,nullptr)) list.push_back(path);
    for(auto& p:list) if(!p.empty() && GetFileAttributesW(p.c_str())!=INVALID_FILE_ATTRIBUTES) return p;
    return {};
}
void startAdb(const std::wstring& path) {
    std::wstring cmd=L"\""+path+L"\" -P 5037 start-server";
    STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
    if(CreateProcessW(path.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi)){
        CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
    }
}
bool adbCommand(SOCKET s,const std::string& text) {
    char size[5],ack[4];if(text.size()>65535) return false;
    std::snprintf(size,sizeof(size),"%04x",unsigned(text.size()));
    return sendAll(s,size,4) && sendAll(s,text.data(),int(text.size())) && readAll(s,ack,4) && !std::memcmp(ack,"OKAY",4);
}
void scanAndroid(std::vector<Device>& devices,std::string& text) {
    Socket s(connectLocal(5037));
    if(s.value==INVALID_SOCKET) {
        auto path=adbPath();
        if(path.empty()) {text="安卓 USB：请先运行「准备安卓USB」";return;}
        static ULONGLONG last=0;auto now=GetTickCount64();
        if(!last || now-last>12000) {startAdb(path);last=now;}
        text="安卓 USB：正在连接 ADB";return;
    }
    char len[5]{};if(!adbCommand(s.value,"host:devices-l") || !readAll(s.value,len,4)) {text="安卓 USB：ADB 未就绪";return;}
    unsigned n=0;if(std::sscanf(len,"%4x",&n)!=1) return;
    std::string buf(n,'\0');if(n && !readAll(s.value,buf.data(),int(n))) return;
    std::istringstream lines(buf);std::string line; text="安卓 USB：等待数据线";
    while(std::getline(lines,line)) {
        std::istringstream row(line);std::string serial,state,field;row>>serial>>state;
        if(serial.empty() || serial.find(':')!=std::string::npos || serial.find("._tcp")!=std::string::npos || serial.rfind("emulator-",0)==0) continue;
        if(state=="unauthorized") {text="安卓 USB：请解锁手机，允许这台电脑调试";continue;}
        if(state!="device") continue;
        std::string name="Android";
        while(row>>field) if(field.rfind("model:",0)==0) name=field.substr(6);
        std::replace(name.begin(),name.end(),'_',' ');
        devices.push_back({serial,name,-1});text="安卓 USB：已识别手机";
    }
}
// Apple's usbmux plist framing and duplicate DeviceID handling are adapted
// from Sidespeaker v2.0.0 (MIT). See licenses/Sidespeaker-MIT.txt.
bool mux(SOCKET s,const std::string& inner,std::string& reply) {
    std::string body="<?xml version=\"1.0\"?><plist version=\"1.0\"><dict>"
        "<key>ClientVersionString</key><string>WireTone</string><key>ProgName</key><string>WireTone</string>"+inner+"</dict></plist>";
    uint32_t h[]={uint32_t(16+body.size()),1,8,1};
    if(!sendAll(s,h,16)||!sendAll(s,body.data(),int(body.size()))||!readAll(s,h,16)||h[0]<16||h[0]>1048576) return false;
    reply.resize(h[0]-16); return reply.empty()||readAll(s,reply.data(),int(reply.size()));
}
std::string value(const std::string& xml,const std::string& key,const std::string& tag) {
    auto k=xml.find("<key>"+key+"</key>");if(k==std::string::npos) return {};
    auto a=xml.find("<"+tag+">",k);if(a==std::string::npos) return {};
    a+=tag.size()+2;auto b=xml.find("</"+tag+">",a);return b==std::string::npos?"":xml.substr(a,b-a);
}
void scanApple(std::vector<Device>& devices,std::string& status) {
    Socket s(connectLocal(27015)); std::string list;
    if(s.value==INVALID_SOCKET || !mux(s.value,"<key>MessageType</key><string>ListDevices</string>",list)){
        status="苹果 USB：等待 Apple 移动设备服务";return;
    }
    status="苹果 USB：等待数据线";
    const std::string key="<key>DeviceID</key>";std::vector<std::pair<size_t,int>> rows;
    for(size_t i=0;(i=list.find(key,i))!=std::string::npos;i+=key.size()){
        auto v=value(list.substr(i),"DeviceID","integer");if(!v.empty()) rows.emplace_back(i,std::atoi(v.c_str()));
    }
    for(size_t i=0;i<rows.size();) {
        size_t j=i+1;while(j<rows.size()&&rows[j].second==rows[i].second) ++j;
        auto part=list.substr(rows[i].first,(j<rows.size()?rows[j].first:list.size())-rows[i].first);
        if(value(part,"ConnectionType","string")=="USB"){
            devices.push_back({"apple-"+std::to_string(rows[i].second),"iPhone / iPad",rows[i].second});
            status="苹果 USB：已识别设备";
        }
        i=j;
    }
}
}
std::vector<Device> findPhones(std::string& androidStatus,std::string& appleStatus) {
    std::vector<Device> result;scanApple(result,appleStatus);scanAndroid(result,androidStatus);return result;
}
SOCKET connectPhone(const Device& d) {
    Socket s(connectLocal(d.appleId>=0?27015:5037));if(s.value==INVALID_SOCKET) return INVALID_SOCKET;
    if(d.appleId>=0) {
        std::string r;
        if(!mux(s.value,"<key>MessageType</key><string>Connect</string><key>DeviceID</key><integer>"+
            std::to_string(d.appleId)+"</integer><key>PortNumber</key><integer>"+std::to_string(htons(usbPort))+"</integer>",r)||
            value(r,"Number","integer")!="0") return INVALID_SOCKET;
    } else if(!adbCommand(s.value,"host:transport:"+d.id) || !adbCommand(s.value,"tcp:"+std::to_string(usbPort))) return INVALID_SOCKET;
    char hello[4];if(!readAll(s.value,hello,4) || std::memcmp(hello,"WTR1",4)) return INVALID_SOCKET;
    DWORD ms=180;int size=4096;setsockopt(s.value,SOL_SOCKET,SO_SNDTIMEO,(char*)&ms,sizeof(ms));
    setsockopt(s.value,SOL_SOCKET,SO_SNDBUF,(char*)&size,sizeof(size));
    return s.release();
}
}
