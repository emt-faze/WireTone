#include "host.hpp"
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmreg.h>
#include <cmath>
#include <chrono>
#include <thread>
#include <vector>

namespace wt {
namespace {
template<class T> struct Com {
    T* p=nullptr;
    ~Com(){if(p) p->Release();}
    T* operator->() const{return p;}
};
struct Mem {WAVEFORMATEX* format=nullptr;~Mem(){CoTaskMemFree(format);}};
struct Event {HANDLE h=CreateEventW(nullptr,FALSE,FALSE,nullptr);~Event(){if(h)CloseHandle(h);}};

class DefaultRenderChanges final : public IMMNotificationClient {
    std::atomic<ULONG> references_{1};
public:
    Event changed;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) override {
        if(!out) return E_POINTER;
        *out=nullptr;
        if(id!=__uuidof(IUnknown) && id!=__uuidof(IMMNotificationClient)) return E_NOINTERFACE;
        *out=static_cast<IMMNotificationClient*>(this); AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {return ++references_;}
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG remaining=--references_;
        if(!remaining) delete this;
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow,ERole role,LPCWSTR) override {
        if(flow==eRender && role==eConsole) SetEvent(changed.h);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR,DWORD) override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR,const PROPERTYKEY) override {return S_OK;}
};

struct DefaultRoute {
    Com<IMMDeviceEnumerator> devices;
    Com<DefaultRenderChanges> listener{new DefaultRenderChanges};
    HANDLE changed=nullptr;
    HRESULT open() {
        HRESULT hr=CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,
                                    __uuidof(IMMDeviceEnumerator),(void**)&devices.p);
        if(FAILED(hr)) return hr;
        if(listener->changed.h && SUCCEEDED(devices->RegisterEndpointNotificationCallback(listener.p)))
            changed=listener->changed.h;
        return S_OK;
    }
    ~DefaultRoute() {if(changed) devices->UnregisterEndpointNotificationCallback(listener.p);}
};

std::wstring deviceName(IMMDevice* dev) {
    Com<IPropertyStore> store;
    if(FAILED(dev->OpenPropertyStore(STGM_READ,&store.p))) return {};
    PROPVARIANT value{};
    std::wstring name;
    if(SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName,&value)) && value.vt==VT_LPWSTR && value.pwszVal)
        name=value.pwszVal;
    PropVariantClear(&value);
    return name;
}
std::wstring deviceId(IMMDevice* dev) {
    LPWSTR raw=nullptr;if(FAILED(dev->GetId(&raw))) return {};
    std::wstring id(raw);CoTaskMemFree(raw);return id;
}
struct Conversion {
    unsigned rate,channels,bits,tag,step;DWORD mask;
    std::vector<std::array<float,2>> mix;
    Conversion(WAVEFORMATEX* w):rate(w->nSamplesPerSec),channels(w->nChannels),bits(w->wBitsPerSample),
        tag(w->wFormatTag),step(w->nBlockAlign),mask(0) {
        if(tag==WAVE_FORMAT_EXTENSIBLE && w->cbSize>=22){
            auto ext=reinterpret_cast<WAVEFORMATEXTENSIBLE*>(w);tag=ext->SubFormat.Data1;mask=ext->dwChannelMask;
        }
        mix.resize(channels);
        if(channels==1){mix[0]={1,1};return;}
        unsigned index=0;
        for(unsigned i=0;i<32 && index<channels;++i){
            if(!(mask&(DWORD(1)<<i))) continue;
            switch(i){
                case 0:mix[index]={1,0};break; case 1:mix[index]={0,1};break;
                case 2:case 8:mix[index]={.7071f,.7071f};break;
                case 4:case 6:case 9:mix[index]={.7071f,0};break;
                case 5:case 7:case 10:mix[index]={0,.7071f};break;
                default:break;
            }
            ++index;
        }
        if(!mask && channels>=2){mix[0]={1,0};mix[1]={0,1};}
    }
    bool supported() const {
        return rate>0 && channels>0 && step>=channels*(bits/8) &&
            ((tag==WAVE_FORMAT_IEEE_FLOAT && bits==32) || (tag==WAVE_FORMAT_PCM && (bits==16||bits==24||bits==32)));
    }
    float sample(const BYTE* p) const {
        if(tag==WAVE_FORMAT_IEEE_FLOAT){float v;std::memcpy(&v,p,4);return std::isfinite(v)?v:0;}
        if(bits==16) return int16_t(u16(p))/32768.f;
        if(bits==24){
            int32_t v=(int32_t(p[2])<<16)|(int32_t(p[1])<<8)|p[0];
            if(v & 0x800000) v-=0x1000000;
            return v/8388608.f;
        }
        return int32_t(u32(p))/2147483648.f;
    }
    std::array<float,2> stereo(const BYTE* p) const {
        std::array<float,2> x{};
        if(!p) return x;
        for(unsigned c=0;c<channels;++c){
            if(mix[c][0]==0 && mix[c][1]==0) continue;
            float value=sample(p+c*(bits/8));x[0]+=value*mix[c][0];x[1]+=value*mix[c][1];
        }
        return x;
    }
};
class Framer {
    std::array<float,2> previous{};
    bool seeded=false;unsigned phase=0,fill=0;uint32_t& sequence;
    Packet pending{};
    const std::function<void(const Packet&)>& emit;
    const std::function<void(double)>& timing;
    uint64_t packetTime=0;
    LARGE_INTEGER frequency{};
    void sample(float a,float b,uint64_t timestamp){
        if(!fill)packetTime=timestamp;
        const auto encode=[](float v){return int16_t(std::lrint(std::clamp(v,-1.f,1.f)*32767.f));};
        put16(pending.data()+header+fill*4,uint16_t(encode(a)));
        put16(pending.data()+header+fill*4+2,uint16_t(encode(b)));
        if(++fill==block){
            initPacket(pending,sequence++);emit(pending);fill=0;
            if(packetTime && frequency.QuadPart){
                LARGE_INTEGER now;QueryPerformanceCounter(&now);
                double elapsed=double(now.QuadPart)*1000.0/double(frequency.QuadPart)-double(packetTime)/10000.0;
                if(elapsed>=0 && elapsed<1000)timing(elapsed);
            }
        }
    }
public:
    Framer(uint32_t& seq,const std::function<void(const Packet&)>& fn,const std::function<void(double)>& measure)
        :sequence(seq),emit(fn),timing(measure){QueryPerformanceFrequency(&frequency);}
    void add(std::array<float,2> x,unsigned sourceRate,uint64_t timestamp){
        if(sourceRate==rate){sample(x[0],x[1],timestamp);return;}
        if(!seeded){previous=x;seeded=true;return;}
        while(phase<rate){
            float frac=float(phase)/rate;sample(previous[0]+(x[0]-previous[0])*frac,previous[1]+(x[1]-previous[1])*frac,timestamp);
            phase+=sourceRate;
        }
        phase-=rate;previous=x;
    }
};
HRESULT session(IMMDeviceEnumerator* en,HANDLE routeChanged,const std::atomic<bool>& stop,uint32_t& seq,const std::function<void(const Packet&)>& emit,
                const std::function<void(std::wstring)>& status,const std::function<void(double)>& timing){
    Com<IMMDevice> dev;Com<IAudioClient> client;Com<IAudioCaptureClient> reader;Mem mem;Event ready;
    HRESULT hr=en->GetDefaultAudioEndpoint(eRender,eConsole,&dev.p);
    if(FAILED(hr)) return hr;
    if(FAILED(hr=dev->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,(void**)&client.p)))return hr;
    if(FAILED(hr=client->GetMixFormat(&mem.format)))return hr;
    Conversion conv(mem.format);if(!conv.supported()) return AUDCLNT_E_UNSUPPORTED_FORMAT;
    DWORD flags=AUDCLNT_STREAMFLAGS_LOOPBACK|AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
    Com<IAudioClient3> fast;
    UINT32 normal=0,base=0,minimum=0,maximum=0;
    bool lowPeriod=SUCCEEDED(client->QueryInterface(__uuidof(IAudioClient3),(void**)&fast.p)) &&
        SUCCEEDED(fast->GetSharedModeEnginePeriod(mem.format,&normal,&base,&minimum,&maximum)) &&
        SUCCEEDED(fast->InitializeSharedAudioStream(flags,minimum,mem.format,nullptr));
    if(!lowPeriod){
        client.p->Release();client.p=nullptr;
        if(FAILED(hr=dev->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,(void**)&client.p)))return hr;
        if(FAILED(hr=client->Initialize(AUDCLNT_SHAREMODE_SHARED,flags,0,0,mem.format,nullptr)))return hr;
    }
    if(FAILED(hr=client->SetEventHandle(ready.h)))return hr;
    if(FAILED(hr=client->GetService(__uuidof(IAudioCaptureClient),(void**)&reader.p)))return hr;
    if(FAILED(hr=client->Start()))return hr;
    const auto initial=deviceId(dev.p);
    const auto name=deviceName(dev.p);
    status(L"系统音频已就绪  ·  "+std::to_wstring(conv.rate)+L" Hz"+(name.empty()?L"":L"  ·  "+name));
    const DWORD fallbackCheckMs=routeChanged?1000:250;
    HANDLE events[]{routeChanged?routeChanged:ready.h,ready.h};
    Framer framer(seq,emit,timing);
    auto nextCheck=GetTickCount64()+fallbackCheckMs;
    while(!stop){
        const DWORD result=WaitForMultipleObjects(routeChanged?2:1,events,FALSE,70);
        if(result==WAIT_FAILED) {hr=HRESULT_FROM_WIN32(GetLastError());break;}
        if((routeChanged && result==WAIT_OBJECT_0) || GetTickCount64()>=nextCheck){
            nextCheck=GetTickCount64()+fallbackCheckMs;Com<IMMDevice> current;
            if(FAILED(en->GetDefaultAudioEndpoint(eRender,eConsole,&current.p))||deviceId(current.p)!=initial) break;
        }
        UINT32 n=0;
        if(FAILED(hr=reader->GetNextPacketSize(&n)))break;
        while(n && !stop){
            BYTE* ptr=nullptr;UINT32 frames=0;DWORD packetFlags=0;UINT64 qpc=0;
            if(FAILED(hr=reader->GetBuffer(&ptr,&frames,&packetFlags,nullptr,&qpc)))break;
            if(packetFlags&AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR)qpc=0;
            bool silent=(packetFlags&AUDCLNT_BUFFERFLAGS_SILENT)!=0;
            for(UINT32 i=0;i<frames;++i) framer.add(conv.stereo(silent?nullptr:ptr+i*conv.step),conv.rate,
                qpc?qpc+uint64_t(i)*10000000/conv.rate:0);
            if(FAILED(hr=reader->ReleaseBuffer(frames))||FAILED(hr=reader->GetNextPacketSize(&n)))break;
        }
        if(FAILED(hr))break;
    }
    client->Stop();
    // Reopen immediately when a running endpoint disappears. If the replacement
    // is still unavailable, the next open goes through the bounded retry below.
    return hr==AUDCLNT_E_DEVICE_INVALIDATED || hr==AUDCLNT_E_RESOURCES_INVALIDATED ? S_FALSE : hr;
}
}
void capture(const std::atomic<bool>& stop,const std::function<void(const Packet&)>& emit,
             const std::function<void(std::wstring)>& status,const std::function<void(double)>& timing){
    HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);uint32_t seq=0;
    constexpr DWORD firstRetryMs=20;
    DWORD retryMs=firstRetryMs;
    while(!stop){
        DefaultRoute route;
        HRESULT hr=route.open();
        if(SUCCEEDED(hr)) hr=session(route.devices.p,route.changed,stop,seq,emit,status,timing);
        if(stop) break;
        if(SUCCEEDED(hr)) {retryMs=firstRetryMs;continue;}
        wchar_t msg[150];swprintf(msg,150,L"等待系统音频输出 (0x%08X)",unsigned(hr));status(msg);
        bool changed=false;
        if(route.changed) changed=WaitForSingleObject(route.changed,retryMs)==WAIT_OBJECT_0;
        else std::this_thread::sleep_for(std::chrono::milliseconds(retryMs));
        retryMs=changed ? firstRetryMs : std::min<DWORD>(retryMs*2,250);
    }
    if(SUCCEEDED(com))CoUninitialize();
}
}
