#include "host.hpp"
#include "resources.h"
#include <commctrl.h>
#include <wtypes.h>
#include <gdiplus.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <windowsx.h>

namespace {
namespace gd=Gdiplus;
constexpr COLORREF paper=RGB(248,247,243), mist=RGB(234,240,233), white=RGB(255,255,255);
constexpr COLORREF ink=RGB(41,49,68), muted=RGB(90,98,102), indigo=RGB(70,83,114);
constexpr COLORREF leaf=RGB(70,118,93), rule=RGB(229,229,222);
constexpr int switchId=101,testId=102;
constexpr wchar_t senderClass[]=L"WireToneSender";
constexpr UINT trayMessage=WM_APP+1,showSenderMessage=WM_APP+2;
constexpr UINT trayId=1,openSenderId=201,exitSenderId=202;
UINT taskbarCreated=0;
NOTIFYICONDATAW tray{};
bool trayPresent=false;
std::unique_ptr<wt::Host> host;
HINSTANCE instance;
UINT dpi=96;
int scroll=0,contentHeight=0,left=0,right=0,dividerY=0;
struct Box {int x=0,y=0,w=0,h=0;};
Box hero,sourceCard,linksCard,mark;
HICON brandIcon;
HBRUSH paperBrush,mistBrush,whiteBrush;
enum Font {Small,Body,Medium,Headline,Title,FontCount};
HFONT fonts[FontCount]{};
struct Label {HWND handle=nullptr;Font font=Body;COLORREF color=ink,background=paper;std::wstring text;};
Label title,role,caption,headline,counts,sourceSection,source,format,linksSection,usbTitle,usbDetail,wifiTitle,pairing;
Label* labels[]={&title,&role,&caption,&headline,&counts,&sourceSection,&source,&format,&linksSection,&usbTitle,&usbDetail,&wifiTitle,&pairing};
HWND toggleButton,testButton;
wt::HostView current;
std::wstring pairText;

int px(int value){return MulDiv(value,int(dpi),96);}
int dip(int value){return MulDiv(value,96,int(dpi));}
gd::Color color(COLORREF c){return gd::Color(255,GetRValue(c),GetGValue(c),GetBValue(c));}
void roundBox(gd::Graphics& g,int x,int y,int w,int h,int radius,COLORREF fill){
    if(w<=0||h<=0)return;
    const int d=std::min({2*radius,w,h});
    gd::GraphicsPath path;
    path.AddArc(x,y,d,d,180,90);path.AddArc(x+w-d,y,d,d,270,90);
    path.AddArc(x+w-d,y+h-d,d,d,0,90);path.AddArc(x,y+h-d,d,d,90,90);path.CloseFigure();
    gd::SolidBrush brush(color(fill));g.FillPath(&brush,&path);
}
void createLabel(HWND w,Label& label,const wchar_t* text,Font f,COLORREF fg,COLORREF bg){
    label={CreateWindowW(L"STATIC",text,WS_CHILD|WS_VISIBLE|SS_LEFT|SS_NOPREFIX,0,0,1,1,
                         w,nullptr,instance,nullptr),f,fg,bg,text};
}
void updateText(Label& label,const std::wstring& value){
    if(label.text!=value){label.text=value;SetWindowTextW(label.handle,value.c_str());}
}
void updateFonts(){
    const int sizes[]={13,15,16,27,36},weights[]={FW_NORMAL,FW_NORMAL,FW_SEMIBOLD,FW_SEMIBOLD,FW_SEMIBOLD};
    HFONT previous[FontCount];
    for(int i=0;i<FontCount;++i){
        previous[i]=fonts[i];
        fonts[i]=CreateFontW(-px(sizes[i]),0,0,0,weights[i],FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    }
    for(auto label:labels)SendMessageW(label->handle,WM_SETFONT,(WPARAM)fonts[label->font],FALSE);
    SendMessageW(testButton,WM_SETFONT,(WPARAM)fonts[Body],FALSE);
    for(auto font:previous)if(font)DeleteObject(font);
}
int wrappedHeight(HWND w,const Label& label,int width){
    HDC dc=GetDC(w);HGDIOBJ old=SelectObject(dc,fonts[label.font]);
    RECT r{0,0,px(std::max(width,1)),0};
    DrawTextW(dc,label.text.c_str(),-1,&r,DT_WORDBREAK|DT_NOPREFIX|DT_CALCRECT);
    SelectObject(dc,old);ReleaseDC(w,dc);
    return std::max(20,dip(r.bottom)+4);
}
void place(HWND child,int x,int y,int width,int height){
    SetWindowPos(child,nullptr,px(x),px(y-scroll),px(std::max(1,width)),px(height),SWP_NOZORDER|SWP_NOACTIVATE);
}
void layout(HWND w){
    if(!testButton)return;
    RECT client;GetClientRect(w,&client);
    int width=dip(client.right),page=dip(client.bottom);
    left=std::max(width<430?18:28,(width-650)/2);right=width-left;
    const int body=right-left,inner=body-40;
    const bool compact=body<440;
    mark={right-76,16,76,76};
    hero={left,108,body,110};
    int sourceY=hero.y+hero.h+20;
    int textWidth=inner-(compact?0:126);
    int sourceH=wrappedHeight(w,source,textWidth),formatH=wrappedHeight(w,format,textWidth);
    sourceCard={left,sourceY+26,body,14+sourceH+2+formatH+14+(compact?46:0)};
    int linksY=sourceCard.y+sourceCard.h+20;
    int usbH=wrappedHeight(w,usbDetail,inner);
    linksCard={left,linksY+26,body,0};
    dividerY=linksCard.y+14+23+usbH+12;
    int pairH=current.wifiEnabled?wrappedHeight(w,pairing,inner)+9:0;
    linksCard.h=dividerY-linksCard.y+54+pairH;
    contentHeight=linksCard.y+linksCard.h+24;
    scroll=std::clamp(scroll,0,std::max(0,contentHeight-page));
    SCROLLINFO si{sizeof(si)};si.fMask=SIF_RANGE|SIF_PAGE|SIF_POS;
    si.nMin=0;si.nMax=std::max(0,contentHeight-1);si.nPage=UINT(std::max(1,page));si.nPos=scroll;
    SetScrollInfo(w,SB_VERT,&si,TRUE);

    place(title.handle,left,20,body-90,50);place(role.handle,left+1,70,body-90,23);
    place(caption.handle,left+37,hero.y+13,inner-20,22);
    place(headline.handle,left+20,hero.y+40,inner,39);place(counts.handle,left+20,hero.y+82,inner,22);
    place(sourceSection.handle,left+3,sourceY,inner,22);
    place(source.handle,left+20,sourceCard.y+14,textWidth,sourceH);
    place(format.handle,left+20,sourceCard.y+16+sourceH,textWidth,formatH);
    place(testButton,compact?left+20:right-128,compact?sourceCard.y+sourceCard.h-48:sourceCard.y+(sourceCard.h-38)/2,108,38);
    place(linksSection.handle,left+3,linksY,inner,22);
    place(usbTitle.handle,left+20,linksCard.y+13,inner,24);
    place(usbDetail.handle,left+20,linksCard.y+38,inner,usbH);
    place(wifiTitle.handle,left+20,dividerY+15,inner-64,26);
    place(toggleButton,right-74,dividerY+7,56,40);
    ShowWindow(pairing.handle,current.wifiEnabled?SW_SHOWNA:SW_HIDE);
    if(current.wifiEnabled)place(pairing.handle,left+20,dividerY+48,inner,pairH);
    InvalidateRect(w,nullptr,FALSE);
}
void refresh(HWND w,bool force=false){
    auto next=host->view();
    std::wstring details=next.wifiEnabled?host->wifiInfo():L"";
    if(!force && current.capture==next.capture && current.usbDetail==next.usbDetail &&
       current.usbCount==next.usbCount && current.wifiCount==next.wifiCount &&
       current.wifiEnabled==next.wifiEnabled && pairText==details) return;
    current=std::move(next);pairText=std::move(details);
    size_t peers=current.usbCount+current.wifiCount;
    updateText(headline,peers?L"已连接 "+std::to_wstring(peers)+L" 台设备":L"等待设备连接");
    updateText(counts,L"USB  "+std::to_wstring(current.usbCount)+L" 台     ·     Wi-Fi  "+std::to_wstring(current.wifiCount)+L" 台");
    // Older/failure status strings have no named endpoint. Keep their full diagnostic.
    const auto separator=current.capture.rfind(L"  ·  ");
    const bool named=separator!=std::wstring::npos && separator!=current.capture.find(L"  ·  ");
    updateText(source,named?current.capture.substr(separator+5):current.capture);
    updateText(format,L"传输格式   48 kHz  ·  16 位  ·  立体声 PCM");
    updateText(usbDetail,current.usbDetail);updateText(pairing,pairText);
    SendMessageW(toggleButton,BM_SETCHECK,current.wifiEnabled?BST_CHECKED:BST_UNCHECKED,0);
    InvalidateRect(toggleButton,nullptr,FALSE);layout(w);
}
void paintPage(HWND w){
    PAINTSTRUCT ps;HDC target=BeginPaint(w,&ps);RECT rect;GetClientRect(w,&rect);
    HDC dc=CreateCompatibleDC(target);HBITMAP bitmap=CreateCompatibleBitmap(target,std::max(1L,rect.right),std::max(1L,rect.bottom));
    HGDIOBJ old=SelectObject(dc,bitmap);FillRect(dc,&rect,paperBrush);
    {
        gd::Graphics g(dc);g.SetSmoothingMode(gd::SmoothingModeAntiAlias);g.SetPageUnit(gd::UnitPixel);
        float scale=float(dpi)/96;g.ScaleTransform(scale,scale);
        roundBox(g,hero.x,hero.y-scroll,hero.w,hero.h,20,mist);
        roundBox(g,sourceCard.x,sourceCard.y-scroll,sourceCard.w,sourceCard.h,18,white);
        roundBox(g,linksCard.x,linksCard.y-scroll,linksCard.w,linksCard.h,18,white);
        gd::SolidBrush dot(color(current.usbCount+current.wifiCount?leaf:RGB(120,129,152)));
        g.FillEllipse(&dot,hero.x+20,hero.y-scroll+20,8,8);
        gd::Pen hair(color(rule),1/scale);g.DrawLine(&hair,left+20,dividerY-scroll,right-20,dividerY-scroll);
    }
    DrawIconEx(dc,px(mark.x),px(mark.y-scroll),brandIcon,px(mark.w),px(mark.h),0,nullptr,DI_NORMAL);
    BitBlt(target,0,0,rect.right,rect.bottom,dc,0,0,SRCCOPY);
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);EndPaint(w,&ps);
}
void paintSwitch(HWND control,HDC dc){
    RECT r;GetClientRect(control,&r);FillRect(dc,&r,whiteBrush);
    bool on=SendMessageW(control,BM_GETCHECK,0,0)==BST_CHECKED;
    gd::Graphics g(dc);g.SetPageUnit(gd::UnitPixel);g.SetSmoothingMode(gd::SmoothingModeAntiAlias);
    g.ScaleTransform(float(dpi)/96,float(dpi)/96);
    roundBox(g,4,7,48,26,13,on?indigo:RGB(205,209,210));
    gd::SolidBrush knob(color(white));g.FillEllipse(&knob,on?29:7,10,20,20);g.Flush();
    if(GetFocus()==control && !(SendMessageW(control,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)) DrawFocusRect(dc,&r);
}
LRESULT CALLBACK switchProc(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
    if(msg==WM_PAINT){PAINTSTRUCT ps;auto dc=BeginPaint(w,&ps);paintSwitch(w,dc);EndPaint(w,&ps);return 0;}
    if(msg==WM_PRINTCLIENT){paintSwitch(w,(HDC)wp);return 0;}
    if(msg==WM_ERASEBKGND)return 1;
    auto result=DefSubclassProc(w,msg,wp,lp);
    if(msg==WM_SETFOCUS||msg==WM_KILLFOCUS||msg==BM_SETCHECK||msg==WM_UPDATEUISTATE)InvalidateRect(w,nullptr,FALSE);
    return result;
}
void paintTest(const DRAWITEMSTRUCT& d){
    FillRect(d.hDC,&d.rcItem,whiteBrush);
    {
        gd::Graphics g(d.hDC);g.SetSmoothingMode(gd::SmoothingModeAntiAlias);g.SetPageUnit(gd::UnitPixel);
        g.ScaleTransform(float(dpi)/96,float(dpi)/96);
        roundBox(g,0,0,dip(d.rcItem.right),dip(d.rcItem.bottom),11,
                 d.itemState&ODS_SELECTED?RGB(50,61,84):indigo);
    }
    HGDIOBJ old=SelectObject(d.hDC,fonts[Body]);SetBkMode(d.hDC,TRANSPARENT);SetTextColor(d.hDC,white);
    RECT box=d.rcItem;DrawTextW(d.hDC,L"播放测试音",-1,&box,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    if((d.itemState&ODS_FOCUS)&&!(d.itemState&ODS_NOFOCUSRECT)){InflateRect(&box,-px(4),-px(4));DrawFocusRect(d.hDC,&box);}
    SelectObject(d.hDC,old);
}
void scrollTo(HWND w,int pos){
    RECT r;GetClientRect(w,&r);pos=std::clamp(pos,0,std::max(0,contentHeight-dip(r.bottom)));
    if(pos!=scroll){scroll=pos;layout(w);}
}
void addTrayIcon(HWND w){
    tray.cbSize=sizeof(tray);tray.hWnd=w;tray.uID=trayId;
    tray.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP|NIF_SHOWTIP;
    tray.uCallbackMessage=trayMessage;
    tray.hIcon=reinterpret_cast<HICON>(GetClassLongPtrW(w,GCLP_HICONSM));
    lstrcpynW(tray.szTip,L"线声 · 电脑发送端",ARRAYSIZE(tray.szTip));
    trayPresent=Shell_NotifyIconW(NIM_ADD,&tray) || Shell_NotifyIconW(NIM_MODIFY,&tray);
    if(trayPresent){
        tray.uVersion=NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION,&tray);
    }
}
void showSender(HWND w){
    ShowWindow(w,IsIconic(w)?SW_RESTORE:SW_SHOW);
    SetForegroundWindow(w);
    refresh(w,true);
}
void showTrayMenu(HWND w,POINT point){
    HMENU menu=CreatePopupMenu();
    if(!menu)return;
    AppendMenuW(menu,MF_STRING,openSenderId,L"打开线声");
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_STRING,exitSenderId,L"退出线声");
    SetMenuDefaultItem(menu,openSenderId,FALSE);
    SetForegroundWindow(w);
    UINT align=GetSystemMetrics(SM_MENUDROPALIGNMENT)?TPM_RIGHTALIGN:TPM_LEFTALIGN;
    UINT choice=TrackPopupMenuEx(menu,align|TPM_RIGHTBUTTON|TPM_RETURNCMD|TPM_NONOTIFY,point.x,point.y,w,nullptr);
    DestroyMenu(menu);
    PostMessageW(w,WM_NULL,0,0);
    if(choice==openSenderId)showSender(w);
    else if(choice==exitSenderId)DestroyWindow(w);
    else Shell_NotifyIconW(NIM_SETFOCUS,&tray);
}
LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    if(taskbarCreated && msg==taskbarCreated){addTrayIcon(w);return 0;}
    switch(msg){
    case WM_CREATE:{
        dpi=GetDpiForWindow(w);
        paperBrush=CreateSolidBrush(paper);mistBrush=CreateSolidBrush(mist);whiteBrush=CreateSolidBrush(white);
        createLabel(w,title,L"线声",Title,ink,paper);createLabel(w,role,L"电脑发送端",Body,muted,paper);
        createLabel(w,caption,L"连接状态",Small,muted,mist);createLabel(w,headline,L"",Headline,ink,mist);createLabel(w,counts,L"",Body,muted,mist);
        createLabel(w,sourceSection,L"声音来源",Small,muted,paper);createLabel(w,source,L"",Medium,ink,white);createLabel(w,format,L"",Small,muted,white);
        createLabel(w,linksSection,L"连接方式",Small,muted,paper);createLabel(w,usbTitle,L"USB 数据线",Medium,ink,white);
        createLabel(w,usbDetail,L"",Small,muted,white);createLabel(w,wifiTitle,L"允许 Wi-Fi 连接",Medium,ink,white);
        createLabel(w,pairing,L"",Body,indigo,white);
        toggleButton=CreateWindowW(L"BUTTON",L"允许 Wi-Fi 连接",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX,
                                  0,0,1,1,w,(HMENU)(INT_PTR)switchId,instance,nullptr);
        SetWindowSubclass(toggleButton,switchProc,1,0);
        testButton=CreateWindowW(L"BUTTON",L"播放测试音",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
                                0,0,1,1,w,(HMENU)(INT_PTR)testId,instance,nullptr);
        updateFonts();refresh(w,true);addTrayIcon(w);SetTimer(w,1,750,nullptr);return 0;
    }
    case WM_CLOSE:
        if(!trayPresent)addTrayIcon(w);
        ShowWindow(w,trayPresent?SW_HIDE:SW_MINIMIZE);return 0;
    case WM_ENDSESSION:
        if(wp)DestroyWindow(w);
        return 0;
    case showSenderMessage:showSender(w);return 0;
    case trayMessage:{
        UINT event=LOWORD(lp);
        if(event==NIN_SELECT || event==NIN_KEYSELECT || event==WM_LBUTTONUP)showSender(w);
        else if(event==WM_CONTEXTMENU || (event==WM_RBUTTONUP && !HIWORD(lp))){
            POINT pt{GET_X_LPARAM(wp),GET_Y_LPARAM(wp)};
            if(!HIWORD(lp) || (pt.x==-1 && pt.y==-1))GetCursorPos(&pt);
            showTrayMenu(w,pt);
        }
        return 0;
    }
    case WM_SIZE:layout(w);return 0;
    case WM_DPICHANGED:{
        dpi=HIWORD(wp);updateFonts();auto r=reinterpret_cast<RECT*>(lp);
        SetWindowPos(w,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);layout(w);return 0;
    }
    case WM_GETMINMAXINFO:{
        auto m=reinterpret_cast<MINMAXINFO*>(lp);m->ptMinTrackSize={px(350),px(310)};return 0;
    }
    case WM_CTLCOLORSTATIC:{
        for(auto label:labels)if(label->handle==(HWND)lp){
            SetTextColor((HDC)wp,label->color);SetBkColor((HDC)wp,label->background);
            return (LRESULT)(label->background==paper?paperBrush:label->background==mist?mistBrush:whiteBrush);
        }
        break;
    }
    case WM_PAINT:paintPage(w);return 0;
    case WM_ERASEBKGND:return 1;
    case WM_DRAWITEM:if(wp==testId){paintTest(*reinterpret_cast<DRAWITEMSTRUCT*>(lp));return TRUE;}break;
    case WM_MOUSEWHEEL:scrollTo(w,scroll-MulDiv(GET_WHEEL_DELTA_WPARAM(wp),48,WHEEL_DELTA));return 0;
    case WM_VSCROLL:{
        SCROLLINFO s{sizeof(s)};s.fMask=SIF_ALL;GetScrollInfo(w,SB_VERT,&s);
        int to=scroll;
        switch(LOWORD(wp)){
        case SB_THUMBTRACK:case SB_THUMBPOSITION:to=s.nTrackPos;break;
        case SB_LINEUP:to-=32;break;case SB_LINEDOWN:to+=32;break;
        case SB_PAGEUP:to-=s.nPage;break;case SB_PAGEDOWN:to+=s.nPage;break;
        case SB_TOP:to=0;break;case SB_BOTTOM:to=contentHeight;break;
        }
        scrollTo(w,to);return 0;
    }
    case WM_TIMER:
        if(!trayPresent)addTrayIcon(w);
        if(IsWindowVisible(w) && !IsIconic(w))refresh(w);
        return 0;
    case WM_COMMAND:
        if(HIWORD(wp)==BN_CLICKED && LOWORD(wp)==switchId){
            host->enableWifi(SendMessageW(toggleButton,BM_GETCHECK,0,0)==BST_CHECKED);refresh(w,true);return 0;
        }
        if(HIWORD(wp)==BN_CLICKED && LOWORD(wp)==testId){PlaySoundW(L"SystemAsterisk",nullptr,SND_ALIAS|SND_ASYNC);return 0;}
        break;
    case WM_DESTROY:
        Shell_NotifyIconW(NIM_DELETE,&tray);
        KillTimer(w,1);for(auto font:fonts)DeleteObject(font);
        DeleteObject(paperBrush);DeleteObject(mistBrush);DeleteObject(whiteBrush);PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
int runSender(HINSTANCE module,int show){
    instance=module;SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    gd::GdiplusStartupInput input;ULONG_PTR gdToken=0;
    if(gd::GdiplusStartup(&gdToken,&input,nullptr)!=gd::Ok)return 1;
    try{host=std::make_unique<wt::Host>();}catch(const std::exception& e){MessageBoxA(nullptr,e.what(),"WireTone",MB_ICONERROR);gd::GdiplusShutdown(gdToken);return 1;}
    WNDCLASSEXW cls{sizeof(cls)};cls.lpfnWndProc=proc;cls.hInstance=instance;cls.lpszClassName=senderClass;
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    auto icon=[&](int size){return (HICON)LoadImageW(module,MAKEINTRESOURCEW(IDI_WIRETONE),IMAGE_ICON,size,size,LR_SHARED);};
    cls.hIcon=icon(GetSystemMetrics(SM_CXICON));cls.hIconSm=icon(GetSystemMetrics(SM_CXSMICON));brandIcon=icon(128);
    RegisterClassExW(&cls);dpi=GetDpiForSystem();
    DWORD style=WS_OVERLAPPEDWINDOW|WS_VSCROLL|WS_CLIPCHILDREN;RECT frame{0,0,px(610),px(605)},area{};
    AdjustWindowRectExForDpi(&frame,style,FALSE,0,dpi);SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
    int width=std::min<int>(frame.right-frame.left,area.right-area.left);
    int height=std::min<int>(frame.bottom-frame.top,area.bottom-area.top);
    HWND w=CreateWindowExW(0,cls.lpszClassName,L"线声 · WireTone",style,CW_USEDEFAULT,CW_USEDEFAULT,
                          width,height,nullptr,nullptr,module,nullptr);
    if(w){ShowWindow(w,show);MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){
        if(!IsDialogMessageW(w,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}
    }}
    host.reset();gd::GdiplusShutdown(gdToken);return w?0:1;
}
}
int WINAPI WinMain(HINSTANCE module,HINSTANCE,LPSTR,int show){
    HANDLE singleton=CreateMutexW(nullptr,FALSE,L"Local\\WireTone.Sender");
    if(!singleton){MessageBoxW(nullptr,L"无法启动线声发送端。",L"线声",MB_ICONERROR);return 1;}
    int result=0;
    if(GetLastError()==ERROR_ALREADY_EXISTS){
        if(HWND previous=FindWindowW(senderClass,nullptr)){
            DWORD pid=0;GetWindowThreadProcessId(previous,&pid);
            AllowSetForegroundWindow(pid);PostMessageW(previous,showSenderMessage,0,0);
        }
    }else result=runSender(module,show);
    CloseHandle(singleton);
    return result;
}
