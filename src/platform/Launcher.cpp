#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <objidl.h>
#include <gdiplus.h>
#include "Launcher.h"
#include "LauncherPalette.h"
#include "ModLocalization.h"
#include "diagnostics/Diagnostics.h"
#include "server/WorldMetrics.h"
#include "gi/HardwareGI.h"
#include <algorithm>
#include <functional>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <cmath>
#include <string_view>

namespace nc {
void reportError(const char* title,const char* message){MessageBoxA(nullptr,message,title,MB_OK|MB_ICONERROR);}
namespace {
const COLORREF bg=RGB(24,28,30),surface=RGB(34,39,42),ink=RGB(242,243,243),muted=RGB(143,149,152),line=RGB(44,49,52);
std::wstring wide(const std::string& text) {
    if(text.empty()) return {};const int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),nullptr,0);
    std::wstring out(n,L' ');if(n)MultiByteToWideChar(CP_UTF8,0,text.data(),static_cast<int>(text.size()),out.data(),n);return out;
}
std::string utf8(const std::wstring& text) {
    const int n=WideCharToMultiByte(CP_UTF8,0,text.data(),static_cast<int>(text.size()),nullptr,0,nullptr,nullptr);
    std::string out(n,' ');if(n)WideCharToMultiByte(CP_UTF8,0,text.data(),static_cast<int>(text.size()),out.data(),n,nullptr,nullptr);return out;
}
std::wstring value(HWND h) {std::wstring s(GetWindowTextLengthW(h)+1,L' ');s.resize(GetWindowTextW(h,s.data(),static_cast<int>(s.size())));return s;}
std::wstring number(double value){std::wostringstream text;text.precision(5);text<<value;return text.str();}
void fill(HDC dc,RECT rect,COLORREF color) {auto brush=CreateSolidBrush(color);FillRect(dc,&rect,brush);DeleteObject(brush);}
UINT windowDpi(HWND h) {
    using GetDpi=UINT(WINAPI*)(HWND);
    static const auto getDpi=reinterpret_cast<GetDpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow"));
    if(getDpi)if(const auto dpi=getDpi(h))return dpi;
    HDC dc=GetDC(h);
    const int dpi=dc?GetDeviceCaps(dc,LOGPIXELSX):96;
    if(dc)ReleaseDC(h,dc);
    return dpi>0?UINT(dpi):96;
}
RECT frameInsets(DWORD style,UINT dpi) {
    using AdjustDpi=BOOL(WINAPI*)(LPRECT,DWORD,BOOL,DWORD,UINT);
    static const auto adjust=reinterpret_cast<AdjustDpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"AdjustWindowRectExForDpi"));
    RECT r{};
    if(!adjust||!adjust(&r,style,FALSE,0,dpi))AdjustWindowRectEx(&r,style,FALSE,0);
    return r;
}
struct MenuSize {float scale;int width,height;};
MenuSize fitMenuSize(const RECT& work,const RECT& frame,int w,int h,UINT dpi) {
    const int borderWidth=frame.right-frame.left,borderHeight=frame.bottom-frame.top;
    const int availableWidth=std::max(1L,work.right-work.left-borderWidth);
    const int availableHeight=std::max(1L,work.bottom-work.top-borderHeight);
    const float scale=std::min({dpi/96.f,float(availableWidth)/w,float(availableHeight)/h});
    return {scale,std::min(availableWidth,int(std::lround(w*scale)))+borderWidth,
                  std::min(availableHeight,int(std::lround(h*scale)))+borderHeight};
}
struct Gdi {
    ULONG_PTR token=0;Gdi(){Gdiplus::GdiplusStartupInput input;Gdiplus::GdiplusStartup(&token,&input,nullptr);}~Gdi(){if(token)Gdiplus::GdiplusShutdown(token);}
};
HANDLE spawnGame(const std::filesystem::path& exe,const std::string& id,const std::wstring& extra={}) {
    std::wstring command=L"\""+exe.wstring()+L"\""+(id.empty()?L"":L" --session "+wide(id))+extra;
    if(diagnostics::tracing())command+=L" --trace";
    else if(diagnostics::debugging())command+=L" --debug";
    if(diagnostics::dumping())command+=L" --dump";
    STARTUPINFOW startup{sizeof(startup)};PROCESS_INFORMATION process{};
    if(!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,exe.parent_path().c_str(),&startup,&process))return nullptr;
    CloseHandle(process.hThread);return process.hProcess;
}
constexpr COLORREF launcherBg=RGB(launcherPalette::background[0],launcherPalette::background[1],launcherPalette::background[2]);
constexpr COLORREF launcherHover=RGB(launcherPalette::hover[0],launcherPalette::hover[1],launcherPalette::hover[2]);
constexpr COLORREF launcherDivider=RGB(83,93,108),createBorder=RGB(177,177,177);
struct Ui;
struct Window {
    Ui& ui;HWND h=nullptr,owner=nullptr;int kind,w,hgt;float scale=1;
    HFONT font=nullptr;HBRUSH brush=nullptr,controlBrush=nullptr;
    std::map<int,HWND> controls;std::map<int,std::wstring> icons;
    struct ControlLayout {int x,y,width,height;int rowHeight=0;};
    std::map<int,ControlLayout> controlLayout;
    bool fitting=false;
    bool createSkin() const{return kind==1&&!existing;}
    bool flatSkin() const{return kind>=1&&kind<=8;}
    COLORREF background() const{return launcherBg;}
    COLORREF fieldBackground() const{
        if(kind==1&&existing)return surface;
        if(kind==6)return RGB(33,38,41);
        if(kind==8&&w==720)return RGB(30,36,38);
        return background();
    }
    bool outlined(int id) const{return (createSkin()&&id==45)||(kind==3&&(id==10||id==11));}
    enum FlatControl : UINT_PTR { flatField=2,flatList,flatCombo,flatCheck,flatSlider };
    HWND hoveredButton=nullptr;
    static LRESULT CALLBACK createControlProc(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
    static LRESULT CALLBACK menuButtonProc(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
    struct Label {int x,y,size;std::wstring text;COLORREF color;std::string modText;};std::vector<Label> labels;
    std::vector<std::string> modIds;std::vector<Session> sessions;
    std::vector<std::pair<int,int>> resolutions;
    Session editing;bool existing=false;
    PerformanceSettings performanceDraft;
    std::vector<WorldPreset> worldPresets;
    Window* sessionWindow=nullptr;
    std::function<void(int,int)> command;
    std::function<bool()> refreshTranslations;
    std::uint64_t translationRevision=0;
    void watchTranslations(std::function<bool()> refresh) {
        if(!modLocalization::available())return;
        refreshTranslations=std::move(refresh);
        SetTimer(h,2002,250,nullptr);
    }
    void modLabel(const std::string& source,int x,int y,int size,COLORREF color) {
        labels.push_back({x,y,size,{},color,source});
        InvalidateRect(h,nullptr,FALSE);
        modLocalization::display(source);
    }
    Window(Ui& u,int k,int width,int height,HWND parent=nullptr):ui(u),owner(parent),kind(k),w(width),hgt(height){}
    ~Window(){if(IsWindow(h))DestroyWindow(h);if(font)DeleteObject(font);if(brush)DeleteObject(brush);if(controlBrush)DeleteObject(controlBrush);}
    int px(int x)const{return static_cast<int>(std::lround(x*scale));}
    void setRowHeight(int id,int height) {
        controlLayout.at(id).rowHeight=height;
        int row=px(height);
        if((createSkin()&&id==30)||(kind==2&&id==20)){RECT client{};GetClientRect(controls.at(id),&client);row=std::min(row,int(client.bottom/5));}
        SendMessageW(controls.at(id),LB_SETITEMHEIGHT,0,std::max(1,row));
    }
    HWND control(int id,const wchar_t* cls,const std::wstring& text,int x,int y,int width,int height,DWORD style=0) {
        const std::wstring_view type(cls);
        HWND c=CreateWindowExW(type==L"EDIT"&&!flatSkin()?WS_EX_CLIENTEDGE:0,cls,text.c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|style|(flatSkin()&&type==L"EDIT"?WS_BORDER:0),px(x),px(y),px(x+width)-px(x),px(y+height)-px(y),h,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
        controlLayout[id]={x,y,width,height};
        SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);SetWindowTheme(c,L"DarkMode_Explorer",nullptr);controls[id]=c;
        if(flatSkin()){
            UINT_PTR skin=0;
            if(type==L"EDIT")skin=flatField;
            else if(type==L"LISTBOX")skin=flatList;
            else if(type==L"COMBOBOX")skin=flatCombo;
            else if(type==L"BUTTON"&&(style&BS_TYPEMASK)==BS_AUTOCHECKBOX)skin=flatCheck;
            else if(type==TRACKBAR_CLASSW)skin=flatSlider;
            if(skin)SetWindowSubclass(c,createControlProc,skin,reinterpret_cast<DWORD_PTR>(this));
        }
        return c;
    }
    void button(int id,const std::wstring& text,int x,int y,int width,int height,const std::wstring& icon={}) {auto button=control(id,L"BUTTON",text,x,y,width,height,BS_OWNERDRAW);
        if(kind==0||(flatSkin()&&!outlined(id)))SetWindowSubclass(button,menuButtonProc,1,reinterpret_cast<DWORD_PTR>(this));
        icons[id]=icon;}
    void label(const std::wstring& text,int x,int y,int size=13,COLORREF color=muted){labels.push_back({x,y,size,text,color});InvalidateRect(h,nullptr,FALSE);}
    void text(HDC dc,const std::wstring& text,int x,int y,int size,COLORREF color,bool bold=false,int width=1000,const wchar_t* family=L"Segoe UI",bool centered=false) {
        Gdiplus::Graphics g(dc);g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        Gdiplus::Font f(family,static_cast<Gdiplus::REAL>(px(size)),bold?Gdiplus::FontStyleBold:Gdiplus::FontStyleRegular,Gdiplus::UnitPixel);
        Gdiplus::SolidBrush b(Gdiplus::Color(255,GetRValue(color),GetGValue(color),GetBValue(color)));
        Gdiplus::StringFormat format;format.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);if(centered)format.SetAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(text.c_str(),-1,&f,Gdiplus::RectF(static_cast<float>(px(x)),static_cast<float>(px(y)),static_cast<float>(px(width)),static_cast<float>(px(size+12))),&format,&b);
    }
    int selection(int id)const{return static_cast<int>(SendMessageW(controls.at(id),CB_GETCURSEL,0,0));}
    void combo(int id,const std::vector<std::wstring>& items,int x,int y,int width,int selected=0) {
        HWND c=control(id,L"COMBOBOX",L"",x,y,width,200,CBS_DROPDOWNLIST|(flatSkin()?CBS_OWNERDRAWFIXED|CBS_HASSTRINGS:WS_VSCROLL));
        for(const auto& s:items)SendMessageW(c,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(s.c_str()));SendMessageW(c,CB_SETCURSEL,selected,0);
    }
    void close();void drawItem(DRAWITEMSTRUCT& item);void create(const std::wstring& title);
    void fit(HMONITOR monitor,UINT dpi,const RECT* suggested=nullptr,bool center=false);
    static LRESULT CALLBACK proc(HWND,UINT,WPARAM,LPARAM);
};
struct Ui {
    SessionStore* store;GameSettings& settings;ModRegistry ownedCatalog;const ModRegistry* catalog;
    std::filesystem::path modsPath,exe;
    std::vector<std::unique_ptr<Window>> windows;std::vector<WorldPreset> presets;std::vector<std::string> warnings;
    std::optional<Session> selected;bool done=false;PauseChoice pause=PauseChoice::resume;
    bool persistent=false,persistentTest=false;HANDLE game=nullptr;DWORD lastGameExit=0;
    Ui(SessionStore* s,GameSettings& g,const ModRegistry* c):store(s),settings(g),catalog(c){if(c){ownedCatalog=*c;catalog=&ownedCatalog;}}
    ~Ui(){if(game)CloseHandle(game);}
    std::wstring tr(const wchar_t* en,const wchar_t* ru)const{return settings.language=="ru"?ru:en;}
    Window& window(int kind,int w,int h,HWND parent,const std::wstring& title) {
        auto ptr=std::make_unique<Window>(*this,kind,w,h,parent);auto& ref=*ptr;windows.push_back(std::move(ptr));ref.create(title);return ref;
    }
    void error(HWND owner,const std::string& message){
        diagnostics::log(diagnostics::Level::warn,"UI","menu_operation_rejected",message,{},{},"NC-UI-001");
        MessageBoxW(owner,wide(message).c_str(),tr(L"NoContent — check parameters",L"NoContent — проверь параметры").c_str(),MB_OK|MB_ICONWARNING);
    }
    void main();void setup(HWND owner,const Session* session=nullptr);void sessionList(HWND owner);void modChooser(HWND owner);void settingsWindow(HWND owner);void performanceWindow(Window& parent);
    void modManager(HWND owner,Window* sessionWindow=nullptr);
    void modOptions(Window& manager,const std::string& id);
    void refreshMods(Window& window);
    void modDetails(Window& window);
    void reloadCatalog(){ownedCatalog=ModRegistry::load(modsPath);catalog=&ownedCatalog;presets=SessionStore::presets(ownedCatalog,warnings);}
    ModProfile profile(){try{return store->modProfile();}catch(const std::exception& e){warnings.push_back(e.what());return {};}}
    std::vector<ModDiagnostic> modErrors(){auto result=catalog->diagnostics;const auto root=packageRoot(exe.parent_path());auto list=readModDiagnostics(SessionStore::logPath("mod-diagnostics.jsonl",root.empty()?exe.parent_path():root));for(auto& d:list)result.push_back(std::move(d));return result;}
    void refreshSessions(Window& w) {w.sessions=store->list(&warnings);HWND list=w.controls.at(20);SendMessageW(list,LB_RESETCONTENT,0,0);for(const auto& s:w.sessions)SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(wide(s.name).c_str()));if(!w.sessions.empty())SendMessageW(list,LB_SETCURSEL,0,0);InvalidateRect(w.h,nullptr,TRUE);}
    void choose(Session s,HWND owner) {
        pollGame();
        if(persistent&&game)throw std::runtime_error("A game is already running. Return from it before starting another session.");
        if(!s.id.empty()&&store->inUse(s.id))throw std::runtime_error("This session is already running");
        reloadCatalog();
        s.mods=SessionStore::resolveMods(*catalog,s.mods);SessionStore::validate(s);
        for(const auto& mod:catalog->ordered)if(std::find(s.mods.begin(),s.mods.end(),mod.id)!=s.mods.end())s.modOptions[mod.id]=validatedOptions(mod,s.modOptions[mod.id]);
        if(s.worldType=="mod") {const auto it=std::find_if(presets.begin(),presets.end(),[&](const WorldPreset& p){return p.id==s.worldPreset;});if(it==presets.end())throw std::runtime_error("World mod is missing; restore it in mods before opening this session");}
        auto target=backendExecutable(exe,settings.backend);
        if(!std::filesystem::exists(target))throw std::runtime_error("Selected renderer build is missing: "+target.u8string());
        store->save(s);store->saveSettings(settings);
        if(persistent) {
            game=spawnGame(target,s.id,L" --launcher-pid "+std::to_wstring(GetCurrentProcessId())+(persistentTest?L" --session-smoke":L""));
            if(!game)throw std::runtime_error("Could not launch game. Main menu remains available.");
            for(auto it=windows.rbegin();it!=windows.rend();++it)if((*it)->kind!=0&&IsWindow((*it)->h))(*it)->close();
            for(auto& window:windows)if(window->kind==0&&IsWindow(window->h))SetTimer(window->h,2001,250,nullptr);
            return;
        }
        selected=std::move(s);done=true;ShowWindow(owner,SW_HIDE);
    }
    void pollGame(){
        if(!game||WaitForSingleObject(game,0)!=WAIT_OBJECT_0)return;
        GetExitCodeProcess(game,&lastGameExit);CloseHandle(game);game=nullptr;
        for(auto& window:windows)if(IsWindow(window->h)){
            if(window->kind==0)KillTimer(window->h,2001);
            if(window->kind==2)refreshSessions(*window);
        }
    }
    bool routeModWheel(const MSG& msg){
        if(msg.message!=WM_MOUSEWHEEL)return false;
        const POINT cursor{GET_X_LPARAM(msg.lParam),GET_Y_LPARAM(msg.lParam)};
        for(auto it=windows.rbegin();it!=windows.rend();++it){
            const auto& w=**it;
            if((!w.createSkin()&&w.kind!=2)||!IsWindowVisible(w.h)||!IsWindowEnabled(w.h))continue;
            const auto list=w.controls.find(w.kind==2?20:30);
            if(list==w.controls.end())continue;
            RECT bounds{};GetWindowRect(list->second,&bounds);
            if(!PtInRect(&bounds,cursor))continue;
            SendMessageW(list->second,WM_MOUSEWHEEL,msg.wParam,msg.lParam);
            return true;
        }
        return false;
    }
    void loop(){MSG msg{};while(!done){const auto r=GetMessageW(&msg,nullptr,0,0);if(r<=0)break;if(routeModWheel(msg))continue;bool consumed=false;for(auto it=windows.rbegin();it!=windows.rend();++it)if(IsWindow((*it)->h)&&IsWindowEnabled((*it)->h)&&IsDialogMessageW((*it)->h,&msg)){consumed=true;break;}if(!consumed){TranslateMessage(&msg);DispatchMessageW(&msg);}windows.erase(std::remove_if(windows.begin(),windows.end(),[](const auto& window){return !IsWindow(window->h);}),windows.end());}}
};
void Window::create(const std::wstring& title) {
    static bool registered=false;if(!registered){WNDCLASSW wc{};wc.lpfnWndProc=proc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"NoContentLauncher";wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(wc.hInstance,MAKEINTRESOURCEW(1));RegisterClassW(&wc);registered=true;}
    brush=CreateSolidBrush(background());controlBrush=CreateSolidBrush(fieldBackground());
    const DWORD style=kind==0?WS_POPUP|WS_MINIMIZEBOX:WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
    POINT cursor{};GetCursorPos(&cursor);
    const auto monitor=owner?MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST):MonitorFromPoint(cursor,MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{sizeof(info)};GetMonitorInfoW(monitor,&info);
    // Create hidden on the target display first so Windows supplies that window's DPI.
    h=CreateWindowExW(0,L"NoContentLauncher",title.c_str(),style,info.rcWork.left,info.rcWork.top,1,1,owner,nullptr,GetModuleHandleW(nullptr),this);
    if(!h)throw std::runtime_error("Could not create NoContent menu window");
    fit(monitor,windowDpi(h),nullptr,true);
    BOOL dark=TRUE;DwmSetWindowAttribute(h,20,&dark,sizeof(dark));DWORD corner=2;DwmSetWindowAttribute(h,33,&corner,sizeof(corner));
    if(owner)EnableWindow(owner,FALSE);ShowWindow(h,SW_SHOW);UpdateWindow(h);
}
void Window::fit(HMONITOR monitor,UINT dpi,const RECT* suggested,bool center) {
    if(fitting||IsIconic(h))return;
    MONITORINFO info{sizeof(info)};
    if(!GetMonitorInfoW(monitor,&info))return;
    const auto work=info.rcWork;
    const auto frame=frameInsets(static_cast<DWORD>(GetWindowLongPtrW(h,GWL_STYLE)),dpi);
    const int workWidth=work.right-work.left,workHeight=work.bottom-work.top;
    const auto [fitted,width,height]=fitMenuSize(work,frame,w,hgt,dpi);
    const bool rescale=!font||scale!=fitted;
    scale=fitted;
    RECT current{};GetWindowRect(h,&current);
    const auto origin=suggested?*suggested:current;
    const auto x=center?work.left+(workWidth-width)/2:std::clamp(origin.left,work.left,std::max(work.left,work.right-width));
    const auto y=center?work.top+(workHeight-height)/2:std::clamp(origin.top,work.top,std::max(work.top,work.bottom-height));

    fitting=true;
    if(current.left!=x||current.top!=y||current.right-current.left!=width||current.bottom-current.top!=height)
        SetWindowPos(h,nullptr,x,y,width,height,SWP_NOZORDER|SWP_NOACTIVATE);
    if(rescale){
        const auto previous=font;
        font=CreateFontW(-std::max(1,px(13)),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        for(const auto& [id,layout]:controlLayout){
            const auto child=controls.at(id);
            SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
            SetWindowPos(child,nullptr,px(layout.x),px(layout.y),px(layout.x+layout.width)-px(layout.x),
                         px(layout.y+layout.height)-px(layout.y),SWP_NOZORDER|SWP_NOACTIVATE);
            if(layout.rowHeight)setRowHeight(id,layout.rowHeight);
        }
        if(previous)DeleteObject(previous);
        RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
    }
    fitting=false;
}
void Window::close(){if(owner){EnableWindow(owner,TRUE);SetForegroundWindow(owner);}if(!owner||kind==5)ui.done=true;DestroyWindow(h);h=nullptr;}
LRESULT CALLBACK Window::menuButtonProc(HWND button,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data){
    auto& window=*reinterpret_cast<Window*>(data);
    if(msg==WM_MOUSEMOVE||msg==WM_MOUSELEAVE||msg==WM_ENABLE){
        bool hover=false;
        if(msg==WM_MOUSEMOVE&&IsWindowEnabled(button)){
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,button,0};
            TrackMouseEvent(&tracking);
            RECT hitbox{};
            GetClientRect(button,&hitbox);
            const POINT cursor{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            hover=PtInRect(&hitbox,cursor)!=FALSE;
        }
        if(hover&&window.hoveredButton!=button){
            if(window.hoveredButton)InvalidateRect(window.hoveredButton,nullptr,FALSE);
            window.hoveredButton=button;
            InvalidateRect(button,nullptr,FALSE);
        }else if(!hover&&window.hoveredButton==button){
            window.hoveredButton=nullptr;
            InvalidateRect(button,nullptr,FALSE);
        }
    }
    return DefSubclassProc(button,msg,wp,lp);
}
LRESULT CALLBACK Window::createControlProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR kind,DWORD_PTR data){
    auto& window=*reinterpret_cast<Window*>(data);
    if(msg==WM_MOUSEWHEEL&&kind==flatList){
        const auto top=SendMessageW(hwnd,LB_GETTOPINDEX,0,0);
        RECT area{};GetClientRect(hwnd,&area);
        const auto row=std::max<LRESULT>(1,SendMessageW(hwnd,LB_GETITEMHEIGHT,0,0));
        const auto last=std::max<LRESULT>(0,SendMessageW(hwnd,LB_GETCOUNT,0,0)-area.bottom/row);
        SendMessageW(hwnd,LB_SETTOPINDEX,std::clamp<LRESULT>(top-3*GET_WHEEL_DELTA_WPARAM(wp)/WHEEL_DELTA,0,last),0);
        RedrawWindow(hwnd,nullptr,nullptr,RDW_INVALIDATE|RDW_FRAME);
        return 0;
    }
    if(msg==WM_PAINT&&(kind==flatCheck||kind==flatCombo||kind==flatSlider)){
        PAINTSTRUCT paint;
        auto dc=BeginPaint(hwnd,&paint);
        RECT r{};GetClientRect(hwnd,&r);
        fill(dc,r,window.background());
        const auto brush=CreateSolidBrush(createBorder);
        if(kind==flatSlider){
            RECT channel{},thumb{};
            SendMessageW(hwnd,TBM_GETCHANNELRECT,0,reinterpret_cast<LPARAM>(&channel));
            SendMessageW(hwnd,TBM_GETTHUMBRECT,0,reinterpret_cast<LPARAM>(&thumb));
            const LONG center=(channel.top+channel.bottom)/2;
            fill(dc,{channel.left,center-1,channel.right,center+1},createBorder);
            fill(dc,thumb,window.background());
            FrameRect(dc,&thumb,brush);
        }else if(kind==flatCheck){
            RECT box{0,window.px(6),window.px(13),window.px(19)};
            FrameRect(dc,&box,brush);
            if(SendMessageW(hwnd,BM_GETCHECK,0,0)==BST_CHECKED)window.text(dc,L"✓",0,3,13,ink);
            window.text(dc,value(hwnd),18,4,13,ink);
        }else{
            FrameRect(dc,&r,brush);
            const int arrow=int(r.right/window.scale)-18;
            window.text(dc,value(hwnd),5,4,13,ink,false,arrow-6);
            window.text(dc,L"▾",arrow,3,13,ink);
        }
        DeleteObject(brush);
        EndPaint(hwnd,&paint);
        return 0;
    }
    if(msg==WM_NCPAINT&&(kind==flatField||kind==flatList)){
        RECT r{};GetWindowRect(hwnd,&r);OffsetRect(&r,-r.left,-r.top);
        HDC dc=GetWindowDC(hwnd);
        if(dc){
            const auto brush=CreateSolidBrush(createBorder);
            FrameRect(dc,&r,brush);
            if(kind==flatList){
                SCROLLBARINFO info{sizeof(info)};
                if(GetScrollBarInfo(hwnd,OBJID_VSCROLL,&info)&&!(info.rgstate[0]&STATE_SYSTEM_INVISIBLE)){
                    RECT bar=info.rcScrollBar;
                    RECT bounds{};GetWindowRect(hwnd,&bounds);
                    OffsetRect(&bar,-bounds.left,-bounds.top);
                    fill(dc,bar,window.fieldBackground());
                    RECT thumb{bar.left+3,bar.top+info.xyThumbTop,bar.right-3,bar.top+info.xyThumbBottom};
                    if(thumb.bottom>thumb.top&&thumb.right>thumb.left)FrameRect(dc,&thumb,brush);
                }
            }
            DeleteObject(brush);ReleaseDC(hwnd,dc);
            return 0;
        }
    }
    const auto result=DefSubclassProc(hwnd,msg,wp,lp);
    if((kind==flatCombo||kind==flatCheck||kind==flatSlider)&&(msg==WM_ENABLE||
       msg==CB_SETCURSEL||msg==BM_SETCHECK||msg==TBM_SETPOS||msg==WM_SETFOCUS||msg==WM_KILLFOCUS||
       msg==WM_KEYDOWN||msg==WM_LBUTTONUP||msg==WM_LBUTTONDOWN||(msg==WM_MOUSEMOVE&&(wp&MK_LBUTTON))))
        InvalidateRect(hwnd,nullptr,FALSE);
    return result;
}
void Window::drawItem(DRAWITEMSTRUCT& item) {
    auto dc=item.hDC;const auto rect=item.rcItem;
    if(flatSkin()&&item.CtlType==ODT_COMBOBOX){
        fill(dc,rect,(item.itemState&ODS_SELECTED)?launcherHover:fieldBackground());
        if(item.itemID!=static_cast<UINT>(-1)){
            const auto length=SendMessageW(item.hwndItem,CB_GETLBTEXTLEN,item.itemID,0);
            if(length>=0){
                std::wstring caption(std::size_t(length)+1,L'\0');
                SendMessageW(item.hwndItem,CB_GETLBTEXT,item.itemID,reinterpret_cast<LPARAM>(caption.data()));
                caption.resize(std::size_t(length));
                text(dc,caption,int(rect.left/scale)+5,int(rect.top/scale),13,ink,false,int((rect.right-rect.left)/scale)-8);
            }
        }
        return;
    }
    if(item.CtlType==ODT_BUTTON){
        const bool focused=(item.itemState&ODS_FOCUS)!=0;
        const bool hot=!outlined(item.CtlID)&&((item.itemState&ODS_SELECTED)||hoveredButton==item.hwndItem);
        fill(dc,rect,hot?launcherHover:background());
        const int x=rect.left/scale,y=rect.top/scale;
        const auto icon=icons[item.CtlID];
        if(!icon.empty()) {auto old=SelectObject(dc,CreateFontW(-px(14),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe MDL2 Assets"));SetBkMode(dc,TRANSPARENT);SetTextColor(dc,ink);TextOutW(dc,rect.left+px(kind==0?2:12),rect.top+px(10),icon.c_str(),static_cast<int>(icon.size()));DeleteObject(SelectObject(dc,old));}
        if(flatSkin()){
            if(outlined(item.CtlID)){const auto border=CreateSolidBrush(kind==3?RGB(119,119,119):createBorder);FrameRect(dc,&rect,border);DeleteObject(border);}
            const bool centered=kind!=1||!existing;
            text(dc,value(item.hwndItem),x+(centered?0:12),y+std::max(1,int((rect.bottom-rect.top)/scale-17)/2),13,
                 IsWindowEnabled(item.hwndItem)?ink:muted,true,(rect.right-rect.left)/scale-(centered?0:12),L"Segoe UI",centered);
            if(focused){RECT focus=rect;InflateRect(&focus,-2,-2);auto brush=CreateSolidBrush(createBorder);FrameRect(dc,&focus,brush);DeleteObject(brush);}return;
        }
        text(dc,value(item.hwndItem),x+(kind==0?6:icon.empty()?12:36),y+8,kind==0?14:13,IsWindowEnabled(item.hwndItem)?ink:muted,true,(rect.right-rect.left)/scale-30);
        if(focused){RECT focus=rect;InflateRect(&focus,-1,-1);DrawFocusRect(dc,&focus);}return;
    }
    if(item.itemID==static_cast<UINT>(-1))return;
    fill(dc,rect,(item.itemState&ODS_SELECTED)&&!createSkin()?
        (kind==2?RGB(36,44,48):launcherHover):fieldBackground());
    const int x=rect.left/scale,y=rect.top/scale;
    if(item.CtlID==30&&item.itemID<modIds.size()){
        const bool selected=(item.itemState&ODS_SELECTED)!=0;
        text(dc,selected?L"☑":L"☐",x+7,y+3,15,ink);
        const auto& id=modIds[item.itemID];
        auto mod=std::find_if(ui.catalog->ordered.begin(),ui.catalog->ordered.end(),[&](const auto& m){return m.id==id;});
        text(dc,wide(mod==ui.catalog->ordered.end()?id:modLocalization::display(mod->name)),x+32,y+4,13,ink,false,w-100);
    }else if(item.CtlID==20&&item.itemID<sessions.size()){
        const auto& s=sessions[item.itemID];
        const auto width=int((rect.right-rect.left)/scale);
        const int textWidth=std::max(1,width-218);
        const auto imagePath=ui.store->directory(s.id)/"preview.png";
        Gdiplus::Image image(imagePath.c_str());
        if(image.GetLastStatus()==Gdiplus::Ok){Gdiplus::Graphics g(dc);g.DrawImage(&image,px(x+10),px(y+4),px(118),px(66));}
        else{text(dc,L"NoContent",x+24,y+24,16,muted);}
        text(dc,wide(s.name),x+166,y+5,17,ink,true,textWidth);
        text(dc,wide(s.worldType)+L"  ·  "+std::to_wstring(static_cast<int>(s.room.x))+L" × "+std::to_wstring(static_cast<int>(s.room.z))+L" m",x+166,y+29,12,muted,false,textWidth);
        auto parameters=ui.tr(L"Other parameters: ",L"Другие параметры: ");
        for(std::size_t i=0;i<s.mods.size();++i){
            if(i)parameters+=L", ";
            const auto& id=s.mods[i];
            const auto mod=std::find_if(ui.catalog->ordered.begin(),ui.catalog->ordered.end(),[&](const auto& entry){return entry.id==id;});
            parameters+=wide(mod==ui.catalog->ordered.end()?id:modLocalization::display(mod->name));
        }
        if(s.mods.empty())parameters+=ui.tr(L"No mods",L"Без модов");
        RECT summary{px(x+166),px(y+48),px(x+166+textWidth),rect.bottom};
        const auto previous=SelectObject(dc,font);
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,muted);
        DrawTextW(dc,parameters.c_str(),-1,&summary,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        SelectObject(dc,previous);
        text(dc,L"⚙",x+width-42,y+21,24,ink);
    }
}
LRESULT CALLBACK Window::proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    auto* self=reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(msg==WM_NCCREATE){self=static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);self->h=hwnd;SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));}
    if(!self)return DefWindowProcW(hwnd,msg,wp,lp);
    switch(msg){
    case WM_DPICHANGED:{
        const auto* suggested=reinterpret_cast<const RECT*>(lp);
        self->fit(MonitorFromRect(suggested,MONITOR_DEFAULTTONEAREST),LOWORD(wp),suggested);
        return 0;
    }
    case WM_EXITSIZEMOVE:case WM_DISPLAYCHANGE:
        self->fit(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),windowDpi(hwnd));
        break;
    case WM_SIZE:
        if(wp==SIZE_RESTORED&&self->font)self->fit(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),windowDpi(hwnd));
        break;
    case WM_SETTINGCHANGE:
        if(wp==SPI_SETWORKAREA)self->fit(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),windowDpi(hwnd));
        break;
    case WM_TIMER:
        if(wp==2001){self->ui.pollGame();return 0;}
        if(wp==2002&&self->refreshTranslations){
            const auto revision=modLocalization::revision();
            if(revision!=self->translationRevision&&self->refreshTranslations())self->translationRevision=revision;
            return 0;
        }
        break;
    case WM_APP+71:ShowWindow(hwnd,SW_RESTORE);SetForegroundWindow(hwnd);self->ui.pollGame();return 0;
    case WM_CLOSE:self->close();return 0;
    case WM_ERASEBKGND:return 1;
    case WM_LBUTTONDOWN:if(self->kind==0&&GET_Y_LPARAM(lp)<self->px(104))SendMessageW(hwnd,WM_NCLBUTTONDOWN,HTCAPTION,0);return 0;
    case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(hwnd,&ps);RECT r;GetClientRect(hwnd,&r);HDC mem=CreateCompatibleDC(dc);auto bitmap=CreateCompatibleBitmap(dc,r.right,r.bottom);auto old=SelectObject(mem,bitmap);fill(mem,r,self->background());
        for(const auto& label:self->labels)self->text(mem,label.modText.empty()?label.text:wide(modLocalization::display(label.modText)),label.x,label.y,label.size,self->createSkin()?ink:label.color,false,self->w-label.x-15);
        if(self->kind==0){
            self->text(mem,L"0% content 100% engineering :3",13,69,12,muted,false,206,L"Comic Sans MS");
            fill(mem,{self->px(13),self->px(104),self->px(self->w-13),self->px(105)},launcherDivider);
        }
        BitBlt(dc,0,0,r.right,r.bottom,mem,0,0,SRCCOPY);SelectObject(mem,old);DeleteObject(bitmap);DeleteDC(mem);EndPaint(hwnd,&ps);return 0;}
    case WM_DRAWITEM:self->drawItem(*reinterpret_cast<DRAWITEMSTRUCT*>(lp));return TRUE;
    case WM_CTLCOLORSTATIC:case WM_CTLCOLORBTN:SetBkMode(reinterpret_cast<HDC>(wp),TRANSPARENT);SetTextColor(reinterpret_cast<HDC>(wp),ink);SetBkColor(reinterpret_cast<HDC>(wp),self->background());return reinterpret_cast<LRESULT>(self->brush);
    case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:SetTextColor(reinterpret_cast<HDC>(wp),ink);SetBkColor(reinterpret_cast<HDC>(wp),self->fieldBackground());return reinterpret_cast<LRESULT>(self->controlBrush);
    case WM_COMMAND:
        if(LOWORD(wp)==IDCANCEL){self->close();return 0;}
        try{if(self->command)self->command(LOWORD(wp),HIWORD(wp));}catch(const std::exception& e){self->ui.error(hwnd,e.what());}return 0;
    case WM_HSCROLL:
        try{if(self->command&&lp)self->command(GetDlgCtrlID(reinterpret_cast<HWND>(lp)),TB_THUMBTRACK);}catch(const std::exception&e){self->ui.error(hwnd,e.what());}return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
void Ui::main(){
    auto& w=window(0,232,304,nullptr,L"NoContent");
    w.label(L"NoContent",12,19,28,ink);
    const wchar_t* en[]={L"CONTINUE",L"SESSIONS",L"MODS",L"SETTINGS",L"EXIT"};const wchar_t* ru[]={L"ПРОДОЛЖИТЬ",L"СЕССИИ",L"МОДЫ",L"НАСТРОЙКИ",L"ВЫХОД"};
    for(int i=0;i<5;++i)w.button(100+i,tr(en[i],ru[i]),13,118+i*35,206,34);
    w.command=[&,p=&w](int id,int){if(id==100)setup(p->h);if(id==101)sessionList(p->h);if(id==102)modChooser(p->h);if(id==103)settingsWindow(p->h);if(id==104)p->close();};InvalidateRect(w.h,nullptr,TRUE);
}
void Ui::setup(HWND owner,const Session* original){
    reloadCatalog();
    auto& w=window(1,520,400,owner,tr(L"Session parameters",L"Параметры сессии"));w.existing=original!=nullptr;if(original)w.editing=*original;
    DeleteObject(w.brush);w.brush=CreateSolidBrush(w.background());
    DeleteObject(w.controlBrush);w.controlBrush=CreateSolidBrush(w.fieldBackground());
    w.worldPresets=presets;
    const auto defaults=profile();if(!original)w.editing.modOptions=defaults.options;
    w.label(original?tr(L"Session settings",L"Настройки сессии"):tr(L"Start your nothing",L"Начать своё ничего"),20,12,24,ink);
    w.label(tr(L"Session name",L"Название сессии"),20,53);w.control(10,L"EDIT",original?wide(original->name):tr(L"My nothing",L"Моё ничего"),176,49,324,25,ES_AUTOHSCROLL);SendMessageW(w.controls[10],EM_SETLIMITTEXT,80,0);
    w.label(tr(L"World type",L"Тип мира"),20,88);
    const auto worldTypes=[this,p=&w]{std::vector<std::wstring> types{tr(L"Concrete room · 16 × 16 × 5 m",L"Бетонная комната · 16 × 16 × 5 м"),tr(L"Custom room",L"Своя комната")};for(const auto& preset:p->worldPresets)types.push_back(tr(L"Mod: ",L"Мод: ")+wide(modLocalization::display(preset.title)));return types;};
    int world=original?(original->worldType=="custom"?1:0):0;if(original&&original->worldType=="mod")for(std::size_t i=0;i<presets.size();++i)if(presets[i].id==original->worldPreset)world=static_cast<int>(i)+2;
    w.combo(11,worldTypes(),176,83,324,world);
    w.watchTranslations([p=&w,worldTypes]{
        const auto combo=p->controls.at(11);
        if(SendMessageW(combo,CB_GETDROPPEDSTATE,0,0))return false;
        const auto selected=p->selection(11);
        const auto types=worldTypes();
        SendMessageW(combo,CB_RESETCONTENT,0,0);
        for(const auto& text:types)SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(text.c_str()));
        SendMessageW(combo,CB_SETCURSEL,selected,0);
        if(const auto list=p->controls.find(30);list!=p->controls.end())InvalidateRect(list->second,nullptr,FALSE);
        return true;
    });
    w.label(L"X",20,122);w.control(12,L"EDIT",L"16",40,118,64,25,ES_AUTOHSCROLL);
    w.label(tr(L"Y (height)",L"Y (высота)"),118,122);w.control(13,L"EDIT",L"16",191,118,64,25,ES_AUTOHSCROLL);
    w.label(L"Z",270,122);w.control(14,L"EDIT",L"16",290,118,64,25,ES_AUTOHSCROLL);
    w.control(15,L"BUTTON",tr(L"Ceiling",L"Потолок"),378,117,120,28,BS_AUTOCHECKBOX);SendMessageW(w.controls[15],BM_SETCHECK,BST_CHECKED,0);
    if(original){SetWindowTextW(w.controls[12],number(original->room.x).c_str());SetWindowTextW(w.controls[13],number(original->room.y).c_str());SetWindowTextW(w.controls[14],number(original->room.z).c_str());SendMessageW(w.controls[15],BM_SETCHECK,original->room.ceiling?BST_CHECKED:BST_UNCHECKED,0);}
    auto updateWorld=[p=&w](){const int index=p->selection(11);const bool editable=!p->existing&&index==1;
        if(!p->existing){RoomOptions room;if(index==1)room={16,16,16,true};else if(index>=2)room=p->worldPresets.at(index-2).room;
            SetWindowTextW(p->controls[12],number(room.x).c_str());SetWindowTextW(p->controls[13],number(room.y).c_str());SetWindowTextW(p->controls[14],number(room.z).c_str());SendMessageW(p->controls[15],BM_SETCHECK,room.ceiling?BST_CHECKED:BST_UNCHECKED,0);}
        for(int id=12;id<=15;++id)EnableWindow(p->controls[id],editable);EnableWindow(p->controls[11],!p->existing);};updateWorld();
    if(!w.createSkin())w.label(tr(L"Active mods · required dependencies are added automatically",L"Активные моды · зависимости добавляются автоматически"),20,157,12);
    auto list=w.control(30,L"LISTBOX",L"",20,179,480,w.createSkin()?126:102,(w.createSkin()?WS_BORDER:0)|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|LBS_MULTIPLESEL|LBS_NOINTEGRALHEIGHT|WS_VSCROLL);w.setRowHeight(30,25);
    for(const auto& mod:catalog->ordered)w.modIds.push_back(mod.id);
    if(original)for(const auto& id:original->mods)if(std::find(w.modIds.begin(),w.modIds.end(),id)==w.modIds.end())w.modIds.push_back(id);
    if(!original)for(const auto& id:defaults.enabled)if(std::find(w.modIds.begin(),w.modIds.end(),id)==w.modIds.end())w.modIds.push_back(id);
    for(std::size_t i=0;i<w.modIds.size();++i){SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(wide(w.modIds[i]).c_str()));const auto& selected=original?original->mods:defaults.enabled;SendMessageW(list,LB_SETSEL,(!original&&!defaults.configured)||std::find(selected.begin(),selected.end(),w.modIds[i])!=selected.end(),i);}
    if(w.modIds.empty())w.label(tr(L"No valid mods found. You can play without mods.",L"Модов нет. Можно играть без модов."),27,211,12);
    w.label(tr(L"Autosave every",L"Автосохранение"),20,w.createSkin()?318:299);w.combo(16,{tr(L"5 minutes",L"5 минут"),tr(L"10 minutes",L"10 минут"),tr(L"30 minutes",L"30 минут")},w.createSkin()?175:176,w.createSkin()?313:294,160,original?(original->autosaveMinutes==30?2:original->autosaveMinutes==10?1:0):0);
    w.button(45,tr(L"Manage mods",L"Настроить моды"),w.createSkin()?351:352,w.createSkin()?313:294,148,27);
    w.label(original?tr(L"World geometry is fixed after creation.",L"Геометрия мира фиксируется при создании."):tr(L"X / Z: 4–128 m · Y: 3–32 m · mods: folders and ZIP",L"X / Z: 4–128 м · Y: 3–32 м · моды: папки и ZIP"),20,w.createSkin()?157:331,11);
    w.button(40,tr(L"Cancel",L"Отмена"),224,354,114,32);w.button(41,original?tr(L"Save changes",L"Сохранить"):tr(L"Create & play",L"Создать и играть"),350,354,150,32);
    w.command=[&,p=&w,updateWorld](int id,int code){
        if(id==45){modManager(p->h,p);return;}
        if(id==11&&code==CBN_SELCHANGE)updateWorld();if(id==40){p->close();return;}if(id!=41)return;
        Session s=p->editing;s.name=utf8(value(p->controls[10]));const int world=p->selection(11);
        reloadCatalog();
        if(!p->existing){s.worldType=world==0?"standard":world==1?"custom":"mod";
            if(world==0)s.room={};else if(world==1){auto number=[&](int id){std::size_t end=0;auto str=value(p->controls[id]);double n=std::stod(str,&end);if(end!=str.size())throw std::runtime_error("Enter a number for each dimension");return n;};s.room={number(12),number(13),number(14),SendMessageW(p->controls[15],BM_GETCHECK,0,0)==BST_CHECKED};}
            else{const auto& preset=p->worldPresets.at(world-2);s.worldPreset=preset.id;s.room=preset.room;}}
        s.mods.clear();for(std::size_t i=0;i<p->modIds.size();++i)if(SendMessageW(p->controls[30],LB_GETSEL,i,0)>0)s.mods.push_back(p->modIds[i]);
        if(s.worldType=="mod"){const auto it=std::find_if(presets.begin(),presets.end(),[&](const WorldPreset& a){return a.id==s.worldPreset;});if(it==presets.end())throw std::runtime_error("World mod is missing");s.mods.push_back(it->owner);}
        s.mods=SessionStore::resolveMods(*catalog,s.mods);s.autosaveMinutes=p->selection(16)==2?30:p->selection(16)==1?10:5;SessionStore::validate(s);
        if(p->existing){if(store->inUse(s.id))throw std::runtime_error("Cannot edit a running session");store->save(s);for(auto& win:windows)if(win->kind==2&&IsWindow(win->h))refreshSessions(*win);p->close();}else choose(std::move(s),p->h);
    };
    InvalidateRect(w.h,nullptr,TRUE);SetFocus(w.controls[10]);
}
LRESULT CALLBACK sessionListProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data){
    if(msg==WM_LBUTTONUP){auto* w=reinterpret_cast<Window*>(data);RECT r;GetClientRect(h,&r);if(GET_X_LPARAM(lp)>r.right-w->px(56)){auto hit=SendMessageW(h,LB_ITEMFROMPOINT,0,lp);if(!HIWORD(hit)&&LOWORD(hit)<w->sessions.size()){SendMessageW(h,LB_SETCURSEL,LOWORD(hit),0);PostMessageW(w->h,WM_COMMAND,42,0);return 0;}}}
    return DefSubclassProc(h,msg,wp,lp);
}
void Ui::sessionList(HWND owner){
    auto& w=window(2,890,540,owner,tr(L"Sessions",L"Игровые сессии"));w.label(tr(L"Your sessions",L"Твои сессии"),24,16,27,ink);w.label(tr(L"Double-click to play · gear to edit mods and autosave",L"Двойной щелчок — играть · шестерёнка — моды и сохранения"),25,57,12);
    auto list=w.control(20,L"LISTBOX",L"",24,90,842,381,WS_BORDER|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|WS_VSCROLL);w.setRowHeight(20,75);SetWindowSubclass(list,sessionListProc,1,reinterpret_cast<DWORD_PTR>(&w));refreshSessions(w);
    w.button(40,tr(L"Close",L"Закрыть"),24,487,105,34);w.button(43,tr(L"Delete",L"Удалить"),140,487,105,34);w.button(42,tr(L"Settings",L"Настройки"),594,487,125,34);w.button(41,tr(L"Play",L"Играть"),733,487,133,34);
    w.command=[&,p=&w](int id,int code){if(id==40){p->close();return;}if(id==20&&code!=LBN_DBLCLK)return;
        const int index=static_cast<int>(SendMessageW(p->controls[20],LB_GETCURSEL,0,0));if(index<0||index>=static_cast<int>(p->sessions.size()))return;auto s=p->sessions[index];
        if(id==41||(id==20&&code==LBN_DBLCLK))choose(s,p->h);if(id==42)setup(p->h,&s);
        if(id==43&&MessageBoxW(p->h,tr(L"Delete this session and its save permanently?",L"Удалить эту сессию и её сохранение навсегда?").c_str(),wide(s.name).c_str(),MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)==IDYES){store->erase(s.id);refreshSessions(*p);}
    };
    if(w.sessions.empty())w.label(tr(L"Nothing here yet. Create a session with CONTINUE.",L"Пока пусто. Создай сессию через ПРОДОЛЖИТЬ."),37,240,15,ink);
    InvalidateRect(w.h,nullptr,TRUE);
}
void Ui::modChooser(HWND owner){
    auto& w=window(3,200,400,owner,tr(L"Mods",L"Моды"));w.label(tr(L"Your mods",L"Твои моды"),16,20,23,ink);w.label(tr(L"install mods here, and maybe add a chair :3",L"ставь моды здесь, и, может, добавь стул :3"),19,50,11);
    w.button(10,tr(L"File system",L"Файловая система"),14,110,172,44);w.button(11,L"Steam Workshop",13,203,172,44);EnableWindow(w.controls[11],FALSE);w.label(tr(L"Coming later",L"Скоро"),19,256,12);
    w.label(tr(L"Folders and ZIP",L"Папки и ZIP"),14,158,13,ink);w.button(40,tr(L"Close",L"Закрыть"),14,350,172,34);
    w.command=[&,p=&w](int id,int){if(id==40)p->close();if(id==10)modManager(p->h);};InvalidateRect(w.h,nullptr,TRUE);
}
void Ui::refreshMods(Window& w) {
    const auto previous=static_cast<int>(SendMessageW(w.controls[31],LB_GETCURSEL,0,0));
    const auto top=SendMessageW(w.controls[31],LB_GETTOPINDEX,0,0);
    w.modIds.clear();SendMessageW(w.controls[31],LB_RESETCONTENT,0,0);
    for(const auto& mod:catalog->ordered)w.modIds.push_back(mod.id);
    for(const auto& id:w.editing.mods)if(std::find(w.modIds.begin(),w.modIds.end(),id)==w.modIds.end())w.modIds.push_back(id);
    const auto errors=modErrors();for(const auto& d:errors)if(validId(d.modId)&&std::find(w.modIds.begin(),w.modIds.end(),d.modId)==w.modIds.end())w.modIds.push_back(d.modId);
    for(const auto& id:w.modIds){auto mod=std::find_if(catalog->ordered.begin(),catalog->ordered.end(),[&](const ModManifest& m){return m.id==id;});
        const bool on=std::find(w.editing.mods.begin(),w.editing.mods.end(),id)!=w.editing.mods.end();
        const bool failed=std::any_of(errors.begin(),errors.end(),[&](const ModDiagnostic& d){return d.modId==id;});
        std::wstring text=std::wstring(on?L"[ON] ":L"[off] ")+(failed?L"! ":L"")+wide(mod==catalog->ordered.end()?id:modLocalization::display(mod->name)+"  "+mod->version);
        SendMessageW(w.controls[31],LB_ADDSTRING,0,reinterpret_cast<LPARAM>(text.c_str()));}
    if(!w.modIds.empty())SendMessageW(w.controls[31],LB_SETCURSEL,std::max(0,std::min(previous,static_cast<int>(w.modIds.size())-1)),0);
    SendMessageW(w.controls[31],LB_SETTOPINDEX,top,0);
    modDetails(w);
}
void Ui::modDetails(Window& w) {
    const int index=static_cast<int>(SendMessageW(w.controls[31],LB_GETCURSEL,0,0));if(index<0||index>=static_cast<int>(w.modIds.size())){SetWindowTextW(w.controls[32],tr(L"No mods found. Open the mods folder to install a folder or ZIP.",L"Модов нет. Установи папку или ZIP через кнопку папки.").c_str());return;}
    const auto& id=w.modIds[index];std::ostringstream out;
    auto it=std::find_if(catalog->ordered.begin(),catalog->ordered.end(),[&](const ModManifest& m){return m.id==id;});
    if(it!=catalog->ordered.end()){
        out<<modLocalization::display(it->name)<<"  "<<it->version<<"\r\nID: "<<id<<"\r\n\r\n"<<modLocalization::display(it->description)<<"\r\n\r\nSource: "<<modSourceKind(*it)<<"\r\n"<<it->source<<"\r\n\r\nLoad order: "<<std::distance(catalog->ordered.begin(),it)+1<<" (dependencies first, then ID)\r\nRequired: ";
        if(it->dependencies.empty())out<<"none";for(const auto& dep:it->dependencies)out<<dep<<" ";out<<"\r\nConflicts: ";if(it->conflicts.empty())out<<"none";for(const auto& c:it->conflicts)out<<c<<" ";
        if(!it->controls.empty())out<<utf8(tr(L"\r\nControls: ",L"\r\nУправление: "))<<modLocalization::display(it->controls);
        out<<utf8(tr(L"\r\nPermissions:",L"\r\nВозможности:"));if(it->capabilities.empty())out<<utf8(tr(L" own objects only",L" только свои предметы"));for(const auto& c:it->capabilities){out<<"\r\n - ";if(c=="world_query")out<<utf8(tr(L"Read objects in the world",L"Чтение предметов мира"));else if(c=="world_physics")out<<utf8(tr(L"Move and push other mods' objects",L"Перемещение и толчки чужих предметов"));else if(c=="player_movement")out<<utf8(tr(L"Change player movement",L"Изменение передвижения игрока"));else if(c=="world_lighting")out<<utf8(tr(L"Create and update world lights",L"Создание и изменение источников света"));else if(c=="ui_overlay")out<<utf8(tr(L"Draw mod UI and weapon models",L"Интерфейс мода и модели оружия"));else out<<utf8(tr(L"Push the player",L"Воздействие на игрока"));}
        try{auto order=SessionStore::resolveMods(*catalog,w.editing.mods);auto position=std::find(order.begin(),order.end(),id);out<<utf8(tr(L"\r\nSelected load order: ",L"\r\nПорядок для выбранных модов: "));if(position==order.end())out<<utf8(tr(L"disabled",L"выключен"));else out<<std::distance(order.begin(),position)+1;}catch(const std::exception& e){out<<"\r\n"<<e.what();}
        out<<"\r\nRequired by: ";for(const auto& m:catalog->ordered)if(std::find(m.dependencies.begin(),m.dependencies.end(),id)!=m.dependencies.end())out<<m.id<<" ";
        out<<"\r\n\r\nSettings: "<<it->settings.size()<<"\r\n";
        const auto& preset=w.editing.worldPreset;
        if(!preset.empty()){
            const auto ownerId=preset.substr(0,preset.find('.'));
            const auto owner=std::find_if(catalog->ordered.begin(),catalog->ordered.end(),
                [&](const ModManifest& mod){return mod.id==ownerId;});
            if(owner!=catalog->ordered.end())try{
                const auto selection=SessionStore::resolveMods(*catalog,w.editing.mods);
                const auto saved=w.editing.modOptions.find(ownerId);
                const auto effective=resolveMapOptions(*owner,
                    saved==w.editing.modOptions.end()?ModOptions{}:saved->second,*catalog,selection,preset);
                for(const auto& [key,source]:effective.sources){
                    const bool declares=std::any_of(it->mapOverrides.begin(),it->mapOverrides.end(),
                        [&](const MapOptionOverride& change){return change.preset==preset&&change.setting==key;});
                    if(id==ownerId||id==source||declares)
                        out<<utf8(tr(L"Applied: ",L"Итог: "))<<key<<" = "<<optionText(effective.values.at(key))
                            <<" ["<<source<<"]\r\n";
                }
                for(const auto& [source,reason]:effective.rejected)if(id==ownerId||id==source)
                    out<<utf8(tr(L"Ignored: ",L"Пропущено: "))<<source<<" — "<<reason<<"\r\n";
            }catch(const std::exception& e){out<<e.what()<<"\r\n";}
        }
    }else out<<id<<"\r\nNot available / incompatible.\r\n";
    for(const auto& e:modErrors())if(e.modId==id)out<<"\r\nLast error ["<<e.stage<<" / "<<e.type<<"]\r\n"<<e.message<<"\r\n"<<e.file<<":"<<e.line<<"\r\nCause: "<<e.cause<<"\r\n";
    SetWindowTextW(w.controls[32],wide(out.str()).c_str());EnableWindow(w.controls[43],it!=catalog->ordered.end()&&!it->settings.empty());
}
void Ui::modManager(HWND owner,Window* sessionWindow) {
    reloadCatalog();
    auto& w=window(6,860,600,owner,tr(L"Mod manager",L"Управление модами"));w.sessionWindow=sessionWindow;
    if(sessionWindow){w.editing=sessionWindow->editing;w.editing.mods.clear();for(std::size_t i=0;i<sessionWindow->modIds.size();++i)if(SendMessageW(sessionWindow->controls[30],LB_GETSEL,i,0)>0)w.editing.mods.push_back(sessionWindow->modIds[i]);
        const int world=sessionWindow->selection(11);
        if(!sessionWindow->existing)w.editing.worldPreset=world>=2?sessionWindow->worldPresets.at(world-2).id:std::string{};
    }
    else{auto profile=this->profile();w.editing.mods=profile.enabled;w.editing.modOptions=profile.options;if(!profile.configured)for(const auto& mod:catalog->ordered)w.editing.mods.push_back(mod.id);}
    w.label(tr(L"Installed mods",L"Установленные моды"),20,15,25,ink);
    w.label(sessionWindow?tr(L"This session · changes apply on its next launch",L"Эта сессия · изменения при следующем запуске"):tr(L"Defaults for new sessions · existing sessions keep their selection",L"Для новых сессий · существующие сохраняют свой выбор"),21,56,12);
    w.control(31,L"LISTBOX",L"",20,88,294,393,WS_BORDER|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|WS_VSCROLL);
    w.control(32,L"EDIT",L"",330,88,510,393,ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL);
    w.button(41,tr(L"Enable / Disable",L"Вкл. / Выкл."),20,493,142,32);w.button(43,tr(L"Mod settings",L"Параметры"),174,493,140,32);
    w.button(44,tr(L"Refresh",L"Обновить"),330,493,112,32);w.button(45,tr(L"Load errors",L"Ошибки"),454,493,112,32);w.button(46,tr(L"Open folder",L"Открыть папку"),578,493,140,32);
    w.label(tr(L"Mod selection and settings apply on the next launch.",L"Состав и параметры модов действуют со следующего запуска."),20,540,12);
    w.button(40,tr(L"Cancel",L"Отмена"),576,556,124,32);w.button(42,tr(L"Apply",L"Применить"),716,556,124,32);
    refreshMods(w);
    w.watchTranslations([this,p=&w]{refreshMods(*p);return true;});
    w.command=[&,p=&w](int id,int code){
        if(id==31&&code==LBN_SELCHANGE){modDetails(*p);return;}
        if(id==40){p->close();return;}
        if(id==44){reloadCatalog();refreshMods(*p);return;}
        if(id==46){std::filesystem::create_directories(modsPath);if(reinterpret_cast<INT_PTR>(ShellExecuteW(p->h,L"open",modsPath.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)throw std::runtime_error("Could not open mods folder");return;}
        if(id==45){auto& errors=window(8,720,460,p->h,tr(L"Mod diagnostics",L"Ошибки модов"));std::string text;for(const auto& d:modErrors())text+=d.modId+" ["+d.stage+" / "+d.type+"]\r\n"+d.message+"\r\n"+d.file+":"+std::to_string(d.line)+"\r\nCause: "+d.cause+"\r\n\r\n";if(text.empty())text="No load/runtime errors in the current catalog and last GL/Vulkan runs.";
            errors.control(10,L"EDIT",wide(text),16,16,688,384,ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL);errors.button(40,tr(L"Close",L"Закрыть"),580,414,124,32);errors.command=[q=&errors](int,int){q->close();};return;}
        if(id==41||id==43){const int index=static_cast<int>(SendMessageW(p->controls[31],LB_GETCURSEL,0,0));if(index<0||index>=static_cast<int>(p->modIds.size()))return;const auto mod=p->modIds[index];
            if(id==43){modOptions(*p,mod);return;}
            const bool on=std::find(p->editing.mods.begin(),p->editing.mods.end(),mod)!=p->editing.mods.end();
            if(on){auto next=disableSelection(*catalog,p->editing.mods,mod);if(p->editing.mods.size()-next.size()>1){std::string message="Disable these required consumers too?\n";for(const auto& old:p->editing.mods)if(std::find(next.begin(),next.end(),old)==next.end())message+=old+"\n";if(MessageBoxW(p->h,wide(message).c_str(),tr(L"Dependencies",L"Зависимости").c_str(),MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES)return;}p->editing.mods=std::move(next);}
            else{auto next=p->editing.mods;next.push_back(mod);p->editing.mods=SessionStore::resolveMods(*catalog,next);}refreshMods(*p);return;}
        if(id==42){reloadCatalog();p->editing.mods=SessionStore::resolveMods(*catalog,p->editing.mods);for(const auto& mod:catalog->ordered)if(std::find(p->editing.mods.begin(),p->editing.mods.end(),mod.id)!=p->editing.mods.end())p->editing.modOptions[mod.id]=validatedOptions(mod,p->editing.modOptions[mod.id]);
            if(p->sessionWindow){auto* target=p->sessionWindow;target->editing.modOptions=p->editing.modOptions;target->modIds.clear();SendMessageW(target->controls[30],LB_RESETCONTENT,0,0);for(const auto& mod:catalog->ordered)target->modIds.push_back(mod.id);for(std::size_t i=0;i<target->modIds.size();++i){SendMessageW(target->controls[30],LB_ADDSTRING,0,reinterpret_cast<LPARAM>(wide(target->modIds[i]).c_str()));SendMessageW(target->controls[30],LB_SETSEL,std::find(p->editing.mods.begin(),p->editing.mods.end(),target->modIds[i])!=p->editing.mods.end(),i);}}
            else store->saveModProfile({true,p->editing.mods,p->editing.modOptions});p->close();}
    };InvalidateRect(w.h,nullptr,TRUE);
}
void Ui::modOptions(Window& manager,const std::string& id) {
    const auto mod=std::find_if(catalog->ordered.begin(),catalog->ordered.end(),[&](const ModManifest& m){return m.id==id;});if(mod==catalog->ordered.end())return;
    auto& w=window(7,600,570,manager.h,wide(modLocalization::display(mod->name)));w.modLabel(mod->name,20,15,24,ink);
    w.watchTranslations([p=&w,name=mod->name]{
        SetWindowTextW(p->h,wide(modLocalization::display(name)).c_str());
        InvalidateRect(p->h,nullptr,FALSE);
        return true;
    });w.label(tr(L"Settings are validated and applied on next session launch.",L"Параметры проверяются и применяются при запуске сессии."),20,53,12);
    ModOptions values;try{values=validatedOptions(*mod,manager.editing.modOptions[id]);}catch(const std::exception&){values=validatedOptions(*mod);}
    for(std::size_t i=0;i<mod->settings.size();++i){const auto& option=mod->settings[i];int y=88+static_cast<int>(i)*49;w.modLabel(option.label,20,y+4,13,ink);int field=100+static_cast<int>(i);
        const auto& value=values.at(option.id);
        if(option.type=="boolean"){w.control(field,L"BUTTON",L"",350,y,210,28,BS_AUTOCHECKBOX);SendMessageW(w.controls[field],BM_SETCHECK,std::get<bool>(value)?BST_CHECKED:BST_UNCHECKED,0);}
        else if(option.type=="choice"){std::vector<std::wstring> choices;int selected=0;for(std::size_t k=0;k<option.choices.size();++k){if(option.choices[k]==std::get<std::string>(value))selected=static_cast<int>(k);choices.push_back(wide(option.choices[k]));}w.combo(field,choices,350,y,210,selected);}
        else{w.control(field,L"EDIT",number(std::get<double>(value)),350,y,110,27,ES_AUTOHSCROLL);w.label(number(option.minimum)+L" – "+number(option.maximum),474,y+5,11);}}
    w.button(43,tr(L"Reset defaults",L"Сбросить"),20,516,150,34);w.button(40,tr(L"Cancel",L"Отмена"),296,516,124,34);w.button(41,tr(L"Apply",L"Применить"),436,516,124,34);
    w.command=[&,p=&w,m=&*mod,target=&manager](int command,int){if(command==40){p->close();return;}if(command!=41&&command!=43)return;
        ModOptions options;
        for(std::size_t i=0;i<m->settings.size();++i){const auto& spec=m->settings[i];int field=100+static_cast<int>(i);if(command==43){options[spec.id]=spec.defaultValue;continue;}
            if(spec.type=="boolean")options[spec.id]=SendMessageW(p->controls[field],BM_GETCHECK,0,0)==BST_CHECKED;
            else if(spec.type=="choice")options[spec.id]=spec.choices.at(p->selection(field));
            else{auto text=value(p->controls[field]);std::size_t end=0;double n=std::stod(text,&end);if(end!=text.size())throw std::runtime_error("Setting must be a number: "+spec.id);options[spec.id]=n;}}
        target->editing.modOptions[m->id]=validatedOptions(*m,options);p->close();modDetails(*target);
    };InvalidateRect(w.h,nullptr,TRUE);
}
void Ui::performanceWindow(Window& parent){
    auto& w=window(8,580,447,parent.h,tr(L"Performance",L"Производительность"));
    w.label(tr(L"Performance",L"Производительность"),28,20,25,ink);
    w.label(tr(L"Changes apply to the next session.",L"Настройки действуют со следующей сессии."),28,56);
    const auto& p=parent.performanceDraft;
    const auto automatic=tr(L"Auto (preset)",L"Авто (пресет)");
    auto values=[&](int id,const std::wstring& label,int y,const auto& options,int current,const std::wstring& zero=L"",const std::wstring& suffix=L""){
        std::vector<std::wstring> names;
        int selected=0;
        for(int option:options){
            if(option==current)selected=int(names.size());
            names.push_back(option?std::to_wstring(option)+suffix:zero);
        }
        w.label(label,28,y+5,15,ink);
        w.combo(id,names,282,y,268,selected);
    };
    w.label(tr(L"Draw distance (chunks)",L"Дальность прорисовки (чанки)"),28,101,15,ink);
    std::vector<std::wstring> chunks{tr(L"Auto (map)",L"Авто (карта)")};
    for(int i=1;i<=metrics::maxRenderRadiusChunks;++i)chunks.push_back(std::to_wstring(i));
    w.combo(10,chunks,282,96,268,std::max(0,p.renderDistanceChunks));
    w.label(tr(L"1 chunk = 16 m. Map limits still apply.",L"1 чанк = 16 м. Лимит карты учитывается."),28,132,12);
    values(11,tr(L"Render resolution",L"Разрешение 3D-сцены"),164,renderScales,p.renderScale,L"",L"%");
    values(12,tr(L"FPS limit",L"Лимит FPS"),212,frameLimits,p.frameLimit,tr(L"Unlimited",L"Без лимита"));
    values(13,tr(L"Shadow resolution",L"Разрешение теней"),260,shadowResolutions,p.shadowResolution,automatic);
    w.label(tr(L"Reflections",L"Отражения"),28,313,15,ink);
    w.combo(14,{automatic,tr(L"Off",L"Выкл."),tr(L"Low",L"Низкие"),tr(L"Medium",L"Средние"),tr(L"High",L"Высокие"),L"Ultra"},282,308,268,p.reflections+1);
    w.control(15,L"BUTTON",tr(L"Show FPS in game",L"Показывать FPS в игре"),28,354,420,28,BS_AUTOCHECKBOX);
    SendMessageW(w.controls[15],BM_SETCHECK,p.showFps?BST_CHECKED:BST_UNCHECKED,0);
    w.button(40,tr(L"Cancel",L"Отмена"),292,400,122,34);
    w.button(41,L"OK",428,400,122,34);
    w.command=[pane=&w,settingsPane=&parent](int id,int){
        if(id==41){
            auto& draft=settingsPane->performanceDraft;
            const int distance=pane->selection(10);
            draft.renderDistanceChunks=distance>0?distance:-1;
            draft.renderScale=renderScales[pane->selection(11)];
            draft.frameLimit=frameLimits[pane->selection(12)];
            draft.shadowResolution=shadowResolutions[pane->selection(13)];
            draft.reflections=pane->selection(14)-1;
            draft.showFps=SendMessageW(pane->controls[15],BM_GETCHECK,0,0)==BST_CHECKED;
        }
        if(id==40||id==41)pane->close();
    };
}
void Ui::settingsWindow(HWND owner){
    auto& w=window(4,640,980,owner,tr(L"Settings",L"Настройки"));w.label(tr(L"Make it yours",L"Под себя"),28,18,28,ink);w.label(tr(L"Settings are shared between your sessions.",L"Эти настройки действуют во всех сессиях."),29,61,13);
    w.performanceDraft=settings.performance;
    w.label(tr(L"SOUND",L"ЗВУК"),28,115,12);w.label(tr(L"Master volume · 0–100%",L"Общая громкость · 0–100%"),28,152,15,ink);
    auto volume=w.control(10,TRACKBAR_CLASSW,L"",284,145,320,38,TBS_AUTOTICKS);SendMessageW(volume,TBM_SETRANGE,TRUE,MAKELPARAM(0,100));SendMessageW(volume,TBM_SETPOS,TRUE,settings.volume);
    w.label(tr(L"INTERFACE",L"ИНТЕРФЕЙС"),28,216,12);w.label(tr(L"Language",L"Язык"),28,254,15,ink);w.combo(11,{L"English",L"Русский"},284,248,320,settings.language=="ru"?1:0);
    const bool translatorAvailable=modLocalization::available();
    auto translate=w.control(27,L"BUTTON",translatorAvailable?tr(L"Translate mods automatically",L"Автоперевод модов"):tr(L"Mod translation unavailable",L"Автоперевод недоступен"),284,281,320,26,BS_AUTOCHECKBOX);
    SendMessageW(translate,BM_SETCHECK,settings.modAutoTranslate?BST_CHECKED:BST_UNCHECKED,0);
    EnableWindow(translate,translatorAvailable);
    w.label(tr(L"CONTROLS",L"УПРАВЛЕНИЕ"),28,317,12);w.label(tr(L"Mouse sensitivity",L"Чувствительность мыши"),28,355,15,ink);w.control(12,L"EDIT",wide(std::to_string(settings.sensitivity).substr(0,4)),284,349,100,27,ES_AUTOHSCROLL);w.label(L"0.10 – 5.00",406,354,12);
    w.label(tr(L"DISPLAY",L"ЭКРАН"),28,419,12);w.label(tr(L"Resolution",L"Разрешение"),28,458,15,ink);
    std::set<std::pair<int,int>> modes{{1280,720},{1600,900},{1920,1080},{settings.width,settings.height}};
    MONITORINFOEXW monitor{};monitor.cbSize=sizeof(monitor);
    const auto display=GetMonitorInfoW(MonitorFromWindow(w.h,MONITOR_DEFAULTTONEAREST),&monitor)?monitor.szDevice:nullptr;
    DEVMODEW mode{};mode.dmSize=sizeof(mode);
    for(DWORD i=0;EnumDisplaySettingsW(display,i,&mode);++i)
        if(mode.dmPelsWidth>=640&&mode.dmPelsWidth<=7680&&mode.dmPelsHeight>=360&&mode.dmPelsHeight<=4320)
            modes.emplace(mode.dmPelsWidth,mode.dmPelsHeight);
    std::vector<std::wstring> modeNames;int selected=0;for(auto m:modes){if(m.first==settings.width&&m.second==settings.height)selected=static_cast<int>(modeNames.size());w.resolutions.push_back(m);modeNames.push_back(std::to_wstring(m.first)+L" × "+std::to_wstring(m.second));}w.combo(13,modeNames,284,452,320,selected);
    w.control(14,L"BUTTON",tr(L"Fullscreen",L"Полный экран"),284,497,320,28,BS_AUTOCHECKBOX);SendMessageW(w.controls[14],BM_SETCHECK,settings.fullscreen?BST_CHECKED:BST_UNCHECKED,0);
    w.control(15,L"BUTTON",L"VSync",284,538,142,28,BS_AUTOCHECKBOX);SendMessageW(w.controls[15],BM_SETCHECK,settings.vsync?BST_CHECKED:BST_UNCHECKED,0);
    auto ssaa=w.control(28,L"BUTTON",tr(L"Supersampling (SSAA)",L"Суперсэмплинг (SSAA)"),28,538,246,28,BS_AUTOCHECKBOX);
    SendMessageW(ssaa,BM_SETCHECK,settings.supersampling?BST_CHECKED:BST_UNCHECKED,0);
    w.control(25,L"BUTTON",L"TAA",444,538,160,28,BS_AUTOCHECKBOX);SendMessageW(w.controls[25],BM_SETCHECK,settings.taa?BST_CHECKED:BST_UNCHECKED,0);
    w.label(tr(L"Renderer",L"Графический API"),28,592,15,ink);w.combo(16,{L"OpenGL",L"Vulkan"},284,586,320,settings.backend=="vk"?1:0);
    w.label(tr(L"Indirect lighting",L"Отражённый свет"),28,637,15,ink);w.combo(17,{tr(L"Off",L"Выключено"),L"Low",L"Medium",L"High",L"Ultra"},284,631,320,settings.worldGI);
    w.label(tr(L"GI smoothing",L"Сглаживание GI"),28,677,15,ink);w.combo(18,{tr(L"Off",L"Выключено"),tr(L"Low",L"Слабое"),tr(L"Medium",L"Среднее"),tr(L"High",L"Сильное")},284,671,320,settings.giSmoothing);
    w.label(tr(L"Rays per light",L"Лучей от источника"),28,716,15,ink);auto rays=w.control(20,TRACKBAR_CLASSW,L"",284,708,250,38,TBS_AUTOTICKS);SendMessageW(rays,TBM_SETRANGE,TRUE,MAKELPARAM(1,8000));SendMessageW(rays,TBM_SETPOS,TRUE,settings.giLightRays);SendMessageW(rays,TBM_SETPAGESIZE,0,100);w.control(21,L"STATIC",std::to_wstring(settings.giLightRays),548,716,56,28);
    w.label(tr(L"Per GI point. GPU RT accumulates samples progressively.",L"На точку GI. В GPU RT лучи накапливаются постепенно."),28,755,12);
    const auto rt=gi::hardwareRTSupport();const bool gpu=rt.available&&settings.giExecution=="gpu_rt";
    w.label(tr(L"GI processing",L"Расчёт GI"),28,790,15,ink);w.control(22,L"BUTTON",L"CPU",284,783,142,30,BS_AUTOCHECKBOX);w.control(23,L"BUTTON",L"GPU (RT)",444,783,160,30,BS_AUTOCHECKBOX);SendMessageW(w.controls[22],BM_SETCHECK,gpu?BST_UNCHECKED:BST_CHECKED,0);SendMessageW(w.controls[23],BM_SETCHECK,gpu?BST_CHECKED:BST_UNCHECKED,0);
    w.control(24,L"STATIC",L"",28,825,576,64,SS_LEFT);
    w.label(tr(L"Graphics preset",L"Графический пресет"),28,900,15,ink);w.combo(19,{L"Auto",L"Modern",L"Legacy / Potato PC",L"Low",L"Medium",L"High",L"Ultra"},284,894,320,std::max(0,graphicsPresetIndex(settings.graphicsPreset)));
    w.button(40,tr(L"Cancel",L"Отмена"),340,936,124,34);w.button(41,tr(L"Apply",L"Применить"),480,936,124,34);
    w.button(42,tr(L"Performance",L"Производительность"),28,936,256,34);
    w.command=[&,p=&w,rt](int id,int code){
        auto updateGI=[&]{const int rays=int(SendMessageW(p->controls[20],TBM_GETPOS,0,0));SetWindowTextW(p->controls[21],std::to_wstring(rays).c_str());const bool legacy=p->selection(19)==2;for(int control:{17,18,20,25})EnableWindow(p->controls[control],!legacy);EnableWindow(p->controls[23],rt.available&&!legacy);if(legacy){SendMessageW(p->controls[22],BM_SETCHECK,BST_CHECKED,0);SendMessageW(p->controls[23],BM_SETCHECK,BST_UNCHECKED,0);}const bool cpu=SendMessageW(p->controls[22],BM_GETCHECK,0,0)==BST_CHECKED;std::wstring message;
            if(legacy)message=tr(L"GI is off in Legacy / Potato.",L"В Legacy / Potato расчёт GI отключён.");
            else if(cpu&&rays>=500)message=tr(L"500+ rays: switch to GPU (RT) for hardware tracing. CPU may update slowly.",L"От 500 лучей переключитесь на GPU (RT). На CPU свет может обновляться медленно.");
            else if(rt.available)message=tr(L"Hardware ray tracing: ",L"Аппаратная трассировка: ")+wide(rt.device);
            if(!rt.available)message+=tr(L" GPU (RT) unavailable: ",L" GPU (RT) недоступен: ")+wide(rt.reason);SetWindowTextW(p->controls[24],message.c_str());};
        if(id==19&&code==CBN_SELCHANGE){
            const auto& preset=graphicsPresets[p->selection(19)];
            if(preset.gi>=0){
                SendMessageW(p->controls[17],CB_SETCURSEL,preset.gi,0);
                SendMessageW(p->controls[18],CB_SETCURSEL,preset.smoothing,0);
                SendMessageW(p->controls[20],TBM_SETPOS,TRUE,preset.lightRays);
                SendMessageW(p->controls[25],BM_SETCHECK,preset.taa?BST_CHECKED:BST_UNCHECKED,0);
            }
        }
        if(id==20||id==19){updateGI();return;}if(id==22||id==23){const bool useGPU=id==23&&rt.available&&p->selection(19)!=2;SendMessageW(p->controls[22],BM_SETCHECK,useGPU?BST_UNCHECKED:BST_CHECKED,0);SendMessageW(p->controls[23],BM_SETCHECK,useGPU?BST_CHECKED:BST_UNCHECKED,0);updateGI();return;}
        if(id==42){performanceWindow(*p);return;}
        if(id==40){p->close();return;}if(id!=41)return;auto next=settings;next.performance=p->performanceDraft;next.volume=static_cast<int>(SendMessageW(p->controls[10],TBM_GETPOS,0,0));next.language=p->selection(11)?"ru":"en";next.modAutoTranslate=SendMessageW(p->controls[27],BM_GETCHECK,0,0)==BST_CHECKED;
        std::size_t end=0;auto input=value(p->controls[12]);next.sensitivity=std::stod(input,&end);if(end!=input.size())throw std::runtime_error("Mouse sensitivity must be a number");auto resolution=p->resolutions.at(p->selection(13));next.width=resolution.first;next.height=resolution.second;next.fullscreen=SendMessageW(p->controls[14],BM_GETCHECK,0,0)==BST_CHECKED;next.vsync=SendMessageW(p->controls[15],BM_GETCHECK,0,0)==BST_CHECKED;next.backend=p->selection(16)?"vk":"gl";
        next.supersampling=SendMessageW(p->controls[28],BM_GETCHECK,0,0)==BST_CHECKED;
        next.taa=SendMessageW(p->controls[25],BM_GETCHECK,0,0)==BST_CHECKED;next.worldGI=p->selection(17);next.giSmoothing=p->selection(18);next.graphicsPreset=graphicsPresets[p->selection(19)].id;
        next.giLightRays=int(SendMessageW(p->controls[20],TBM_GETPOS,0,0));next.giExecution=SendMessageW(p->controls[23],BM_GETCHECK,0,0)==BST_CHECKED?"gpu_rt":"cpu";
        if(next.graphicsPreset!="legacy"&&next.worldGI>0&&next.giLightRays>=500&&next.giExecution=="cpu")MessageBoxW(p->h,tr(L"For 500+ samples, use GPU (RT) if available. CPU tracing remains available but may be slow.",L"При 500 и более лучах рекомендуется GPU (RT). На CPU расчёт доступен, но может быть медленным.").c_str(),L"NoContent GI",MB_OK|MB_ICONINFORMATION);
        if(next.graphicsPreset=="legacy"){next.taa=false;next.backend="gl";next.width=1280;next.height=720;next.worldGI=0;next.giSmoothing=0;}
if(!std::filesystem::exists(backendExecutable(exe,next.backend)))throw std::runtime_error("Build for the selected renderer was not found");store->saveSettings(next);settings=next;modLocalization::configure(std::filesystem::current_path(),settings.language,settings.modAutoTranslate);p->close();
        for(auto& win:windows)if(win->kind==0&&IsWindow(win->h)){const wchar_t* en[]={L"CONTINUE",L"SESSIONS",L"MODS",L"SETTINGS",L"EXIT"};const wchar_t* ru[]={L"ПРОДОЛЖИТЬ",L"СЕССИИ",L"МОДЫ",L"НАСТРОЙКИ",L"ВЫХОД"};for(int i=0;i<5;++i)SetWindowTextW(win->controls[100+i],tr(en[i],ru[i]).c_str());InvalidateRect(win->h,nullptr,TRUE);}
    };w.command(20,0);InvalidateRect(w.h,nullptr,TRUE);
}
}
std::optional<Session> runLauncher(SessionStore& store,GameSettings& settings,const ModRegistry& catalog,const std::filesystem::path& modsPath,const std::filesystem::path& exe){
    Gdi gdi;INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};InitCommonControlsEx(&cc);Ui ui(&store,settings,&catalog);ui.modsPath=modsPath;ui.exe=exe;ui.persistent=true;ui.presets=SessionStore::presets(catalog,ui.warnings);ui.main();diagnostics::ready();
    if(!catalog.diagnostics.empty()||!ui.warnings.empty())ui.error(ui.windows.front()->h,"Some mods or world presets could not be loaded. See mod-diagnostics.jsonl. Valid mods remain available.");
    ui.loop();return ui.selected;
}
PauseChoice showPause(const GameSettings& settings,std::optional<PauseChoice> testChoice){
    Gdi gdi;auto mutableSettings=settings;Ui ui(nullptr,mutableSettings,nullptr);HWND owner=GetForegroundWindow();DWORD pid=0;GetWindowThreadProcessId(owner,&pid);if(pid!=GetCurrentProcessId())owner=nullptr;
    auto& w=ui.window(5,360,250,owner,ui.tr(L"Paused",L"Пауза"));
    w.label(ui.tr(L"A moment of nothing",L"Минута ничего"),22,18,23,ink);
    w.button(10,ui.tr(L"Resume",L"Продолжить"),22,75,316,38);w.button(11,ui.tr(L"Save & main menu",L"Сохранить и в меню"),22,126,316,38);w.button(12,ui.tr(L"Save & exit",L"Сохранить и выйти"),22,177,316,38);
    w.command=[&](int id,int){ui.pause=id==11?PauseChoice::menu:id==12?PauseChoice::exit:PauseChoice::resume;w.close();};InvalidateRect(w.h,nullptr,TRUE);
    if(testChoice)PostMessageW(w.h,WM_COMMAND,*testChoice==PauseChoice::menu?11:*testChoice==PauseChoice::exit?12:10,0);
    ui.loop();return ui.pause;
}
std::filesystem::path backendExecutable(const std::filesystem::path& exe,const std::string& backend){
    const auto package=packageRoot(exe.parent_path());
    if(!package.empty())return backend=="vk"?package/"renderers"/"vulkan"/"NoContent.exe":package/"NoContent.exe";
    return exe.parent_path().parent_path().parent_path()/backend/exe.parent_path().filename()/exe.filename();
}
bool launchExecutable(const std::filesystem::path& exe,const std::string& id,bool handoffTest){
    HANDLE process=spawnGame(exe,id,handoffTest?L" --handoff-smoke":L"");if(!process)return false;CloseHandle(process);return true;
}
bool focusLauncher(std::uint32_t processId) {
    if(!processId)return false;
    struct Search {DWORD pid;HWND window=nullptr;} search{processId};
    EnumWindows([](HWND h,LPARAM data)->BOOL {
        auto& search=*reinterpret_cast<Search*>(data);DWORD pid=0;GetWindowThreadProcessId(h,&pid);
        wchar_t cls[64]{};GetClassNameW(h,cls,64);
        if(pid==search.pid&&std::wstring(cls)==L"NoContentLauncher"&&!GetWindow(h,GW_OWNER)){search.window=h;return FALSE;}return TRUE;
    },reinterpret_cast<LPARAM>(&search));
    if(!search.window)return false;AllowSetForegroundWindow(processId);return PostMessageW(search.window,WM_APP+71,0,0)!=0;
}
bool captureSessionPreview(const std::filesystem::path& file){
    HWND h=GetForegroundWindow();DWORD pid=0;GetWindowThreadProcessId(h,&pid);if(pid!=GetCurrentProcessId()||IsIconic(h))return false;
    RECT r{};if(!GetClientRect(h,&r)||r.right<=0||r.bottom<=0)return false;POINT p{0,0};ClientToScreen(h,&p);
    DwmFlush();HDC screen=GetDC(nullptr),mem=CreateCompatibleDC(screen);HBITMAP bitmap=CreateCompatibleBitmap(screen,480,270);auto old=SelectObject(mem,bitmap);SetStretchBltMode(mem,HALFTONE);
    const bool copied=StretchBlt(mem,0,0,480,270,screen,p.x,p.y,r.right,r.bottom,SRCCOPY|CAPTUREBLT)!=0;SelectObject(mem,old);DeleteDC(mem);ReleaseDC(nullptr,screen);
    bool saved=false;if(copied){Gdi gdi;Gdiplus::Bitmap image(bitmap,nullptr);UINT n=0,bytes=0;Gdiplus::GetImageEncodersSize(&n,&bytes);std::vector<unsigned char> data(bytes);auto codecs=reinterpret_cast<Gdiplus::ImageCodecInfo*>(data.data());Gdiplus::GetImageEncoders(n,bytes,codecs);for(UINT i=0;i<n;++i)if(std::wstring(codecs[i].MimeType)==L"image/png"){saved=image.Save(file.c_str(),&codecs[i].Clsid,nullptr)==Gdiplus::Ok;break;}}
    DeleteObject(bitmap);return saved;
}
void verifyLauncher(SessionStore& store,const ModRegistry& catalog,const std::filesystem::path& modsPath,const std::filesystem::path& exe,const std::filesystem::path& output) {
    Gdi gdi;INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};InitCommonControlsEx(&cc);
    GameSettings settings;Ui ui(&store,settings,&catalog);ui.exe=exe;ui.modsPath=modsPath;ui.presets=SessionStore::presets(catalog,ui.warnings);
    std::filesystem::create_directories(output);
    auto require=[](bool condition,const char* message){if(!condition)throw std::runtime_error(message);};
    for(const RECT work: {RECT{0,0,1024,728},RECT{0,0,1280,680},RECT{0,0,1920,1040},
                          RECT{-2560,0,0,1392},RECT{0,0,3440,1392},RECT{0,0,3840,2100},RECT{0,0,1080,1880}}){
        for(UINT dpi:{96u,120u,144u,192u,240u}){
            const auto frame=frameInsets(WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,dpi);
            const auto size=fitMenuSize(work,frame,640,980,dpi);
            const auto clientWidth=size.width-(frame.right-frame.left),clientHeight=size.height-(frame.bottom-frame.top);
            require(size.width<=work.right-work.left&&size.height<=work.bottom-work.top,"settings exceeds available monitor area");
            require(std::abs(clientWidth-640*size.scale)<.51&&std::abs(clientHeight-980*size.scale)<.51,"menu scaled unevenly");
        }
    }
    auto capture=[&](Window& w,const wchar_t* name){
        ShowWindow(w.h,SW_SHOW);SetForegroundWindow(w.h);RedrawWindow(w.h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
        RECT rect{};GetClientRect(w.h,&rect);require(rect.right==w.px(w.w)&&rect.bottom==w.px(w.hgt),"launcher client size mismatch");
        HDC dc=GetDC(w.h),mem=CreateCompatibleDC(dc);auto bitmap=CreateCompatibleBitmap(dc,rect.right,rect.bottom);auto old=SelectObject(mem,bitmap);
        BitBlt(mem,0,0,rect.right,rect.bottom,dc,0,0,SRCCOPY);SelectObject(mem,old);DeleteDC(mem);ReleaseDC(w.h,dc);
        {Gdiplus::Bitmap image(bitmap,nullptr);UINT n=0,bytes=0;Gdiplus::GetImageEncodersSize(&n,&bytes);std::vector<unsigned char> data(bytes);auto codecs=reinterpret_cast<Gdiplus::ImageCodecInfo*>(data.data());Gdiplus::GetImageEncoders(n,bytes,codecs);bool saved=false;for(UINT i=0;i<n;++i)if(std::wstring(codecs[i].MimeType)==L"image/png"){saved=image.Save((output/name).c_str(),&codecs[i].Clsid,nullptr)==Gdiplus::Ok;break;}require(saved,"launcher screenshot failed");}DeleteObject(bitmap);
    };
    ui.main();auto& main=*ui.windows.back();
    RECT mainBounds{};GetWindowRect(main.h,&mainBounds);
    const UINT actualDpi=windowDpi(main.h),otherDpi=actualDpi==144?96:144;
    const auto checkDpi=[&](UINT dpi){
        SendMessageW(main.h,WM_DPICHANGED,MAKEWPARAM(dpi,dpi),reinterpret_cast<LPARAM>(&mainBounds));
        RECT child{};GetWindowRect(main.controls.at(103),&child);
        POINT position{child.left,child.top};ScreenToClient(main.h,&position);
        const auto& layout=main.controlLayout.at(103);
        require(position.x==main.px(layout.x)&&position.y==main.px(layout.y)&&
                child.right-child.left==main.px(layout.x+layout.width)-main.px(layout.x)&&
                child.bottom-child.top==main.px(layout.y+layout.height)-main.px(layout.y),
                "menu controls did not follow DPI change");
    };
    checkDpi(otherDpi);checkDpi(actualDpi);
    capture(main,L"menu.png");
    for(int id=100;id<=104;++id){
        const auto button=main.controls.at(id);
        SendMessageW(button,WM_MOUSEMOVE,0,MAKELPARAM(main.px(180),main.px(15)));
        require(main.hoveredButton==button,"button hitbox did not highlight");
        SendMessageW(button,WM_MOUSEMOVE,0,MAKELPARAM(main.px(15),main.px(15)));
        require(main.hoveredButton==button,"highlight dropped over caption");
        if(id==101)capture(main,L"menu-hover.png");
        SendMessageW(button,WM_MOUSELEAVE,0,0);
        require(!main.hoveredButton,"menu highlight stuck after mouse leave");
    }
    ui.setup(main.h);auto& create=*ui.windows.back();SendMessageW(create.controls[11],CB_SETCURSEL,1,0);create.command(11,CBN_SELCHANGE);SetWindowTextW(create.controls[10],L"A room of nothing");SetWindowTextW(create.controls[12],L"20");SetWindowTextW(create.controls[13],L"6");SetWindowTextW(create.controls[14],L"24");capture(create,L"create-session.png");
    const auto list=create.controls.at(30);
    RECT listArea{};GetClientRect(list,&listArea);
    const auto rowHeight=SendMessageW(list,LB_GETITEMHEIGHT,0,0);
    require(rowHeight>0&&listArea.bottom/rowHeight==5,"create session must show five mod rows");
    require(SendMessageW(list,LB_GETCOUNT,0,0)>5,"scroll test needs at least six mods");
    SendMessageW(list,LB_SETTOPINDEX,0,0);
    SetFocus(create.controls.at(10));
    POINT inList{create.px(30),create.px(30)};
    ClientToScreen(list,&inList);
    MSG wheel{create.controls.at(10),WM_MOUSEWHEEL,MAKEWPARAM(0,-WHEEL_DELTA),MAKELPARAM(inList.x,inList.y)};
    require(ui.routeModWheel(wheel)&&SendMessageW(list,LB_GETTOPINDEX,0,0)>0,"mod list did not scroll with focus in name field");
    wheel.wParam=MAKEWPARAM(0,WHEEL_DELTA);
    require(ui.routeModWheel(wheel)&&SendMessageW(list,LB_GETTOPINDEX,0,0)==0,"mod list did not scroll back");
    for(int id:{40,41,45}){
        const auto button=create.controls.at(id);
        SendMessageW(button,WM_MOUSEMOVE,0,MAKELPARAM(create.px(4),create.px(4)));
        require((create.hoveredButton==button)==(id!=45),"unexpected create session hover");
        SendMessageW(button,WM_MOUSELEAVE,0,0);
        require(!create.hoveredButton,"create session hover stuck");
    }
    create.command(41,BN_CLICKED);
    require(ui.selected&&ui.selected->room.x==20&&ui.selected->room.y==6&&ui.selected->room.z==24,"create controls not persisted");auto id=ui.selected->id;ui.done=false;create.close();
    ui.sessionList(main.h);auto& sessions=*ui.windows.back();capture(sessions,L"sessions.png");
    RECT history{};GetClientRect(sessions.controls.at(20),&history);
    const auto sessionRow=SendMessageW(sessions.controls.at(20),LB_GETITEMHEIGHT,0,0);
    require(sessionRow>0&&history.bottom/sessionRow==5,"session history must fit five rows");sessions.command(42,BN_CLICKED);auto& edit=*ui.windows.back();SendMessageW(edit.controls[16],CB_SETCURSEL,1,0);SendMessageW(edit.controls[30],LB_SETSEL,FALSE,-1);for(std::size_t i=0;i<edit.modIds.size();++i)if(edit.modIds[i]=="physics")SendMessageW(edit.controls[30],LB_SETSEL,TRUE,i);edit.command(41,BN_CLICKED);
    const auto changed=store.read(id);require(changed.autosaveMinutes==10&&changed.mods==std::vector<std::string>{"physics"},"session gear changes not persisted");sessions.close();
    ui.modChooser(main.h);auto& mods=*ui.windows.back();require(!IsWindowEnabled(mods.controls[11]),"Workshop must be unavailable");capture(mods,L"mods.png");mods.close();
    ui.settingsWindow(main.h);auto& prefs=*ui.windows.back();capture(prefs,L"settings.png");
    SendMessageW(prefs.controls[28],BM_CLICK,0,0);
    for(int id:{40,41,42}){
        const auto button=prefs.controls.at(id);
        SendMessageW(button,WM_MOUSEMOVE,0,MAKELPARAM(prefs.px(4),prefs.px(4)));
        require(prefs.hoveredButton==button,"settings button did not highlight");
        SendMessageW(button,WM_MOUSELEAVE,0,0);
        require(!prefs.hoveredButton,"settings hover stuck");
    }
    prefs.command(42,BN_CLICKED);auto& performance=*ui.windows.back();require(GetUpdateRect(performance.h,nullptr,FALSE)!=FALSE,"performance captions were not queued for painting");
    require(SendMessageW(performance.controls[10],CB_GETCOUNT,0,0)==metrics::maxRenderRadiusChunks+1,"draw distance options missing");
    SendMessageW(performance.controls[10],CB_SETCURSEL,8,0);
    SendMessageW(performance.controls[11],CB_SETCURSEL,3,0);
    SendMessageW(performance.controls[15],BM_SETCHECK,BST_CHECKED,0);
    capture(performance,L"performance.png");performance.command(41,BN_CLICKED);
    require(store.settings().performance.renderDistanceChunks==-1,"performance saved before the settings Apply button");
    prefs.command(22,BN_CLICKED);SendMessageW(prefs.controls[20],TBM_SETPOS,TRUE,500);prefs.command(20,0);require(value(prefs.controls[24]).rfind(L"500+ rays:",0)==0,"500-ray CPU warning missing");SendMessageW(prefs.controls[20],TBM_SETPOS,TRUE,499);prefs.command(20,0);require(value(prefs.controls[24]).rfind(L"500+ rays:",0)!=0,"499-ray CPU warning triggered too early");SendMessageW(prefs.controls[20],TBM_SETPOS,TRUE,8000);prefs.command(20,0);require(value(prefs.controls[21])==L"8000","ray slider endpoint missing");if(gi::hardwareRTSupport().available){prefs.command(23,BN_CLICKED);require(SendMessageW(prefs.controls[23],BM_GETCHECK,0,0)==BST_CHECKED&&SendMessageW(prefs.controls[22],BM_GETCHECK,0,0)==BST_UNCHECKED,"CPU and RT selectors are not exclusive");capture(prefs,L"settings-rt.png");}SendMessageW(prefs.controls[20],TBM_SETPOS,TRUE,16);prefs.command(22,BN_CLICKED);SendMessageW(prefs.controls[10],TBM_SETPOS,TRUE,23);SendMessageW(prefs.controls[11],CB_SETCURSEL,1,0);SetWindowTextW(prefs.controls[12],L"1.75");prefs.command(41,BN_CLICKED);
    auto performanceSettings=store.settings().performance;
    require(performanceSettings.renderDistanceChunks==8&&performanceSettings.renderScale==75&&performanceSettings.showFps,"performance controls not persisted");
    require(!store.settings().supersampling&&store.settings().volume==23&&store.settings().sensitivity==1.75&&store.settings().language=="ru","settings controls not persisted");require(value(main.controls[100])==L"ПРОДОЛЖИТЬ","language not applied");
    ui.setup(main.h);capture(*ui.windows.back(),L"create-session-ru.png");ui.windows.back()->close();
    auto selectCollision=[&](Window& window){auto it=std::find(window.modIds.begin(),window.modIds.end(),"collision");require(it!=window.modIds.end(),"manager lists playable mods");SendMessageW(window.controls[31],LB_SETCURSEL,std::distance(window.modIds.begin(),it),0);ui.modDetails(window);};
    ui.modManager(main.h);auto& manager=*ui.windows.back();selectCollision(manager);capture(manager,L"mod-manager.png");manager.command(43,BN_CLICKED);auto& options=*ui.windows.back();SetWindowTextW(options.controls[101],L"333");SendMessageW(options.controls[103],BM_SETCHECK,BST_UNCHECKED,0);capture(options,L"mod-options.png");options.command(41,BN_CLICKED);
    ui.ownedCatalog.diagnostics.push_back({"broken","manifest","load_error","Fixture: incompatible API version","mods/broken/manifest.json","broken",1});manager.command(45,BN_CLICKED);auto& diagnostics=*ui.windows.back();require(value(diagnostics.controls[10]).find(L"incompatible API")!=std::wstring::npos,"diagnostic window exposes actual cause and file");capture(diagnostics,L"mod-errors.png");diagnostics.close();manager.command(42,BN_CLICKED);
    require(std::get<double>(store.modProfile().options.at("collision").at("power"))==333&&!std::get<bool>(store.modProfile().options.at("collision").at("auto_fuse")),"global mod options controls persist");
    auto existingSession=store.read(id);ui.setup(main.h,&existingSession);auto& sessionOptions=*ui.windows.back();sessionOptions.command(45,BN_CLICKED);auto& sessionManager=*ui.windows.back();selectCollision(sessionManager);sessionManager.command(43,BN_CLICKED);auto& perSession=*ui.windows.back();SetWindowTextW(perSession.controls[101],L"222");perSession.command(41,BN_CLICKED);sessionManager.command(42,BN_CLICKED);sessionOptions.command(41,BN_CLICKED);
    require(std::get<double>(store.read(id).modOptions.at("collision").at("power"))==222&&std::get<double>(store.modProfile().options.at("collision").at("power"))==333,"session settings are independent of global defaults");
    for(auto choice:{PauseChoice::resume,PauseChoice::menu,PauseChoice::exit}){SetForegroundWindow(main.h);require(showPause(settings,choice)==choice,"pause action mismatch");require(IsWindowEnabled(main.h),"pause must re-enable the game owner");}
    ui.persistent=true;ui.persistentTest=true;settings.fullscreen=false;settings.width=960;settings.height=540;settings.backend=exe.parent_path().parent_path().filename().string();
    if(!packageRoot(exe.parent_path()).empty())settings.backend=exe.parent_path()==packageRoot(exe.parent_path())?"gl":"vk";
    require(std::any_of(catalog.ordered.begin(),catalog.ordered.end(),[](const ModManifest& mod){return mod.id=="terminal"&&std::find(mod.capabilities.begin(),mod.capabilities.end(),"session_files")!=mod.capabilities.end();}),"Terminal must be discoverable with session_files capability");
    auto terminalSession=store.read(id);terminalSession.mods={"physics","terminal"};store.save(terminalSession);
    const HWND originalMain=main.h;
    for(int run=0;run<2;++run){
        // Model a menu catalog captured before the mod was installed. Play must rescan disk.
        ui.ownedCatalog.ordered.erase(std::remove_if(ui.ownedCatalog.ordered.begin(),ui.ownedCatalog.ordered.end(),[](const ModManifest& mod){return mod.id=="terminal";}),ui.ownedCatalog.ordered.end());
        ui.choose(store.read(id),main.h);
        require(main.h==originalMain&&IsWindow(main.h)&&IsWindowVisible(main.h)&&IsWindowEnabled(main.h),"main menu must stay open during game launch");
        bool duplicateBlocked=false;try{ui.choose(store.read(id),main.h);}catch(const std::exception&){duplicateBlocked=true;}
        require(duplicateBlocked,"second game launch is blocked until the running game exits");
        const auto start=GetTickCount64();
        while(ui.game&&GetTickCount64()-start<20000){MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}ui.pollGame();Sleep(10);}
        require(!ui.game&&ui.lastGameExit==0,"launched game must finish successfully");
        require(main.h==originalMain&&IsWindowVisible(main.h)&&store.read(id).hasSnapshot,"same menu survives game exit and allows another launch");
        const auto saved=store.read(id);require(std::find(saved.mods.begin(),saved.mods.end(),"terminal")!=saved.mods.end()&&std::filesystem::is_directory(store.directory(id)/"terminal"),"Terminal must load and keep its workspace through normal launcher launches");
    }
    std::ofstream(output/"terminal-launch.txt")<<"PASS Terminal discovered with session_files, stale catalog refreshed, normal session launched twice, workspace persisted\n";
    store.erase(id);main.close();
}
}
