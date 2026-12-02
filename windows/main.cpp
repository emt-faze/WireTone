#include "host.hpp"
#include <mmsystem.h>
#include <cwchar>

namespace {
std::unique_ptr<wt::Host> host;
HWND info, status, check;
HFONT textFont,titleFont;
HWND control(HWND w,const wchar_t* cls,const wchar_t* label,DWORD flags,int x,int y,int width,int height,int id=0){
    HWND child=CreateWindowW(cls,label,WS_CHILD|WS_VISIBLE|flags,x,y,width,height,w,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);
    SendMessageW(child,WM_SETFONT,(WPARAM)textFont,TRUE);return child;
}
void refresh(){auto s=host->status();SetWindowTextW(status,s.c_str());s=host->wifiInfo();SetWindowTextW(info,s.c_str());}
LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
    case WM_CREATE:{
        textFont=CreateFontW(-17,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
        titleFont=CreateFontW(-28,0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
        auto title=control(w,L"STATIC",L"线声  WireTone",0,22,17,470,39);SendMessageW(title,WM_SETFONT,(WPARAM)titleFont,TRUE);
        control(w,L"STATIC",L"Windows 系统声音  →  手机扬声器",0,24,62,470,28);
        status=control(w,L"STATIC",L"",0,24,106,510,158);
        check=control(w,L"BUTTON",L"同时接受 Wi-Fi 连接",BS_AUTOCHECKBOX|WS_TABSTOP,24,270,330,30,101);
        info=control(w,L"STATIC",L"",0,24,311,510,68);
        control(w,L"BUTTON",L"播放系统测试音",WS_TABSTOP,24,390,174,35,102);
        refresh();SetTimer(w,1,750,nullptr);return 0;
    }
    case WM_TIMER:refresh();return 0;
    case WM_COMMAND:
        if(LOWORD(wp)==101){host->enableWifi(SendMessageW(check,BM_GETCHECK,0,0)==BST_CHECKED);refresh();return 0;}
        if(LOWORD(wp)==102){PlaySoundW(L"SystemAsterisk",nullptr,SND_ALIAS|SND_ASYNC);return 0;}
        break;
    case WM_DESTROY:KillTimer(w,1);DeleteObject(textFont);DeleteObject(titleFont);PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
}
int WINAPI WinMain(HINSTANCE instance,HINSTANCE,LPSTR,int show){
    try{host=std::make_unique<wt::Host>();}catch(const std::exception& e){MessageBoxA(nullptr,e.what(),"WireTone",MB_ICONERROR);return 1;}
    WNDCLASSW cls{};cls.lpfnWndProc=proc;cls.hInstance=instance;cls.lpszClassName=L"WireToneSender";
    cls.hCursor=LoadCursor(nullptr,IDC_ARROW);cls.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);RegisterClassW(&cls);
    RECT rect{0,0,556,450};DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;AdjustWindowRect(&rect,style,FALSE);
    HWND w=CreateWindowW(cls.lpszClassName,L"线声 · WireTone",style,CW_USEDEFAULT,CW_USEDEFAULT,rect.right-rect.left,rect.bottom-rect.top,nullptr,nullptr,instance,nullptr);
    if(!w)return 1;ShowWindow(w,show);MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){if(!IsDialogMessageW(w,&m)){TranslateMessage(&m);DispatchMessageW(&m);}}
    host.reset();return 0;
}
