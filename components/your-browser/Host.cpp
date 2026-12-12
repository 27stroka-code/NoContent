#include "Protocol.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include "include/cef_app.h"
#include "include/cef_client.h"
#include "include/cef_cookie.h"
#include "include/cef_parser.h"
#include "include/cef_sandbox_win.h"
#include "include/wrapper/cef_stream_resource_handler.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

namespace {
using namespace nc::browser;
constexpr char home[]="https://your-browser.invalid/";
constexpr char page[]=u8R"HTML(<!doctype html><meta charset=utf-8><title>Your Browser · Test page</title>
<style>body{font:18px system-ui;background:#17212d;color:#fff;padding:24px}a{color:#9cd8ff}input{font:inherit}</style>
<h1>Your Browser</h1><p>Unicode: Привет · 日本語</p>
<input placeholder="Type here / Введи текст" oninput="document.title=this.value||'Your Browser · Test page'">
<button onclick="window.open('https://example.com/')">Popup</button>
<button onclick="navigator.geolocation.getCurrentPosition(()=>{},()=>this.textContent='Denied')">Location</button>
<p><a href="https://example.com/">Example Domain</a> · <a href="/second">Local second page</a></p>
<div style="height:1100px;background:linear-gradient(#263b4a,#356d7b)"></div>
<script>window.addEventListener('scroll',()=>document.title=scrollY?'Scrolled page':
document.querySelector('input').value||'Your Browser · Test page');</script>)HTML";
constexpr char second[]="<!doctype html><meta charset=utf-8><title>Second page</title><h1>Second page</h1><a href='/'>Home</a>";
CefRange noReplacement(){return CefRange(UINT32_MAX,UINT32_MAX);}

bool allowed(const CefString& url) {
    CefURLParts p;
    if(!CefParseURL(url,p) || CefString(&p.scheme)!="https" ||
       p.username.length || p.password.length) return false;
    const auto host=CefString(&p.host).ToString();
    if(host.find('.')==std::string::npos || host.find(':')!=std::string::npos || host.back()=='.')return false;
    if(host.find_first_not_of("0123456789.")==std::string::npos)return false;
    for(const auto suffix:{".localhost",".local",".internal",".lan",".home"}) {
        const std::string tail=suffix;
        if(host.size()>=tail.size()&&host.compare(host.size()-tail.size(),tail.size(),tail)==0)return false;
    }
    return true;
}

bool publicAddress(const CefString& value){
    const auto address=value.ToString();
    IN_ADDR ipv4{};
    if(InetPtonA(AF_INET,address.c_str(),&ipv4)==1){
        const unsigned first=ipv4.S_un.S_un_b.s_b1,octet=ipv4.S_un.S_un_b.s_b2;
        return first>0 && first<224 && first!=10 && first!=127 &&
               !(first==100&&octet>=64&&octet<128) &&
               !(first==169&&octet==254) && !(first==172&&octet>=16&&octet<=31) &&
               !(first==192&&(octet==0||octet==168));
    }
    IN6_ADDR ipv6{};
    return InetPtonA(AF_INET6,address.c_str(),&ipv6)==1 && (ipv6.u.Byte[0]&0xe0)==0x20 &&
           !(ipv6.u.Byte[0]==0x20&&ipv6.u.Byte[1]==0x02);
}

class ResolvePublicHost final : public CefResolveCallback {
public:
    explicit ResolvePublicHost(CefRefPtr<CefCallback> callback):callback_(std::move(callback)){}
    void OnResolveCompleted(cef_errorcode_t result,const std::vector<CefString>& addresses) override{
        if(result==ERR_NONE&&!addresses.empty()&&std::all_of(addresses.begin(),addresses.end(),publicAddress))
            callback_->Continue();
        else callback_->Cancel();
    }
private:
    CefRefPtr<CefCallback> callback_;
    IMPLEMENT_REFCOUNTING(ResolvePublicHost);
};

class BrowserApp final : public CefApp {
public:
    void OnBeforeCommandLineProcessing(const CefString& processType,
                                       CefRefPtr<CefCommandLine> command) override{
        if(!processType.empty())return;
        command->AppendSwitch("enable-low-end-device-mode");
        // History still works. Discard the previous page's renderer state to
        // keep a sequence of large sites within NoContent's fixed job budget.
        command->AppendSwitch("disable-back-forward-cache");
        auto disabled=command->GetSwitchValue("disable-features").ToString();
        if(!disabled.empty())disabled+=',';
        command->AppendSwitchWithValue("disable-features",disabled+"Prerender2");
    }
private:
    IMPLEMENT_REFCOUNTING(BrowserApp);
};

template<std::size_t N>void text(char (&out)[N],const std::string& value) {
    auto length=std::min(N-1,value.size());
    while(length<value.size()&&(static_cast<unsigned char>(value[length])&0xc0)==0x80)--length;
    std::memcpy(out,value.data(),length);
    for(std::size_t i=0;i<length;++i)if(static_cast<unsigned char>(out[i])<32)out[i]=' ';
    out[length]=0;
}

class FlushBeforeNavigation final : public CefCompletionCallback {
public:
    FlushBeforeNavigation(CefRefPtr<CefBrowser> browser,bool close)
        :browser_(std::move(browser)),close_(close){}
    void OnComplete() override{
        if(!browser_->IsValid())return;
        if(close_)browser_->GetHost()->CloseBrowser(true);
        else browser_->Reload();
    }
private:
    CefRefPtr<CefBrowser> browser_;
    bool close_;
    IMPLEMENT_REFCOUNTING(FlushBeforeNavigation);
};

class Client final : public CefClient, public CefLifeSpanHandler, public CefRenderHandler,
    public CefDisplayHandler, public CefLoadHandler, public CefRequestHandler,
    public CefResourceRequestHandler, public CefPermissionHandler, public CefDialogHandler,
    public CefContextMenuHandler, public CefDownloadHandler {
public:
    Client(Shared& shared,HANDLE lock):shared_(shared),lock_(lock){}
    CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override{return this;}
    CefRefPtr<CefRenderHandler> GetRenderHandler() override{return this;}
    CefRefPtr<CefDisplayHandler> GetDisplayHandler() override{return this;}
    CefRefPtr<CefLoadHandler> GetLoadHandler() override{return this;}
    CefRefPtr<CefRequestHandler> GetRequestHandler() override{return this;}
    CefRefPtr<CefPermissionHandler> GetPermissionHandler() override{return this;}
    CefRefPtr<CefDialogHandler> GetDialogHandler() override{return this;}
    CefRefPtr<CefContextMenuHandler> GetContextMenuHandler() override{return this;}
    CefRefPtr<CefDownloadHandler> GetDownloadHandler() override{return this;}
    bool CanDownload(CefRefPtr<CefBrowser>,const CefString&,const CefString&) override{return false;}
    bool OnBeforeDownload(CefRefPtr<CefBrowser>,CefRefPtr<CefDownloadItem>,const CefString&,
        CefRefPtr<CefBeforeDownloadCallback>) override{return true;}
    bool GetScreenInfo(CefRefPtr<CefBrowser>,CefScreenInfo& info) override{
        info.device_scale_factor=pageScale;
        info.rect=info.available_rect=CefRect(0,0,width_,height_);
        return true;
    }
    void GetViewRect(CefRefPtr<CefBrowser>,CefRect& rect) override{rect=CefRect(0,0,width_,height_);}
    void OnAfterCreated(CefRefPtr<CefBrowser> browser) override{
        browser_=browser;
        publish([&]{shared_.initialized=1;});
    }
    void OnBeforeClose(CefRefPtr<CefBrowser>) override{
        browser_=nullptr;
        closed_=true;
        publish([&]{shared_.closed=1;});
    }
    bool OnBeforePopup(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, int, const CefString&,
        const CefString&, CefLifeSpanHandler::WindowOpenDisposition, bool, const CefPopupFeatures&, CefWindowInfo&,
        CefRefPtr<CefClient>&, CefBrowserSettings&, CefRefPtr<CefDictionaryValue>&, bool*) override{return true;}
    void OnBeforeContextMenu(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,CefRefPtr<CefContextMenuParams>,
        CefRefPtr<CefMenuModel> model) override{model->Clear();}
    bool OnFileDialog(CefRefPtr<CefBrowser>, FileDialogMode, const CefString&,const CefString&,
        const std::vector<CefString>&,const std::vector<CefString>&,const std::vector<CefString>&,
        CefRefPtr<CefFileDialogCallback> callback) override{callback->Cancel();return true;}
    bool OnRequestMediaAccessPermission(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,const CefString&,
        uint32_t,CefRefPtr<CefMediaAccessCallback> callback) override{callback->Cancel();return true;}
    bool OnShowPermissionPrompt(CefRefPtr<CefBrowser>,uint64_t,const CefString&,uint32_t,
        CefRefPtr<CefPermissionPromptCallback> callback) override{callback->Continue(CEF_PERMISSION_RESULT_DENY);return true;}
    bool OnBeforeBrowse(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,CefRefPtr<CefRequest> request,bool,bool) override{
        return !allowed(request->GetURL());
    }
    CefRefPtr<CefResourceRequestHandler> GetResourceRequestHandler(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,
        CefRefPtr<CefRequest>,bool,bool,const CefString&,bool&) override{return this;}
    ReturnValue OnBeforeResourceLoad(CefRefPtr<CefBrowser> browser,CefRefPtr<CefFrame>,CefRefPtr<CefRequest> request,
        CefRefPtr<CefCallback> callback) override{
        const auto url=request->GetURL();
        if(!allowed(url))return RV_CANCEL;
        if(url.ToString().rfind(home,0)==0)return RV_CONTINUE;
        CefURLParts parts;
        CefParseURL(url,parts);
        const auto context=browser?browser->GetHost()->GetRequestContext():CefRequestContext::GetGlobalContext();
        if(!context)return RV_CANCEL;
        context->ResolveHost(CefString(&parts.origin),new ResolvePublicHost(callback));
        return RV_CONTINUE_ASYNC;
    }
    CefRefPtr<CefResourceHandler> GetResourceHandler(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,
        CefRefPtr<CefRequest> request) override{
        const auto url=request->GetURL().ToString();
        if(url.rfind(home,0)!=0)return nullptr;
        const char* content=url==std::string(home)+"second"?second:page;
        if(std::getenv("NC_BROWSER_QA")){
            if(url==std::string(home)+"profile-write")
                content=R"(<title>Profile fixture</title><script>
document.cookie='nc_qa=stored; Secure; SameSite=Lax; Path=/';
localStorage.setItem('nc_qa','stored');
document.title='Profile written';
</script>)";
            else if(url==std::string(home)+"profile-cookie")
                content=R"(<title>Profile fixture</title><script>
document.title=document.cookie.split('; ').includes('nc_qa=stored') ? 'Cookie restored' : 'Cookie missing';
</script>)";
            else if(url==std::string(home)+"profile-read")
                content=R"(<title>Profile fixture</title><script>
document.title=document.cookie.split('; ').includes('nc_qa=stored') &&
    localStorage.getItem('nc_qa')==='stored' ? 'Profile restored' : 'Profile missing';
</script>)";
        }
        auto data=CefStreamReader::CreateForData(const_cast<char*>(content),std::strlen(content));
        return new CefStreamResourceHandler("text/html",data);
    }
    void OnAddressChange(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame> frame,const CefString& url) override{
        if(frame->IsMain())publish([&]{text(shared_.url,url.ToString());});
    }
    void OnTitleChange(CefRefPtr<CefBrowser>,const CefString& title) override{
        publish([&]{text(shared_.title,title.ToString());});
    }
    void OnLoadingStateChange(CefRefPtr<CefBrowser>,bool loading,bool,bool) override{
        loading_=loading;
        if(loading)status("Loading…");
        else if(!failed_){
            status("");
            if(browser_&&!closing_)flushCookies(browser_->GetHost());
        }
    }
    void OnLoadStart(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame> frame,TransitionType) override{
        if(frame->IsMain())failed_=false;
    }
    void OnLoadEnd(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame> frame,int) override{
        if(!frame->IsMain()||!std::getenv("NC_BROWSER_MEDIA_QA"))return;
        const auto url=frame->GetURL().ToString();
        if(url.rfind("https://www.youtube.com/watch?",0)!=0&&
           url!="https://interactive-examples.mdn.mozilla.net/media/cc0-videos/flower.webm")return;
        frame->ExecuteJavaScript(R"JS(setInterval(() => {
            const player = document.querySelector('#movie_player');
            const video = document.querySelector('video');
            if (!video) return;
            const status = player?.querySelector('.ytp-error-content-wrap-reason');
            document.title = 'NC media QA ' + JSON.stringify({
                time: video.currentTime, paused: video.paused,
                frames: video.getVideoPlaybackQuality().totalVideoFrames,
                width: video.videoWidth, ready: video.readyState, note: status?.innerText?.slice(0,80)
            });
        }, 500);)JS",url,0);
    }
    void OnLoadError(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame> frame,ErrorCode error,
        const CefString&,const CefString&) override{
        if(frame->IsMain() && error!=ERR_ABORTED){
            failed_=true;
            status("Page failed to load ("+std::to_string(error)+")");
        }
    }
    void OnRenderProcessTerminated(CefRefPtr<CefBrowser>,TerminationStatus,int,const CefString&) override{
        failed_=true;
        status("Page process stopped. Reload to retry.");
    }
    void OnImeCompositionRangeChanged(CefRefPtr<CefBrowser>,const CefRange&,
        const RectList& bounds) override{
        const CefRect caret=bounds.empty()?CefRect():bounds.back();
        publish([&]{
            shared_.caretX=caret.x+caret.width;
            shared_.caretY=caret.y;
            shared_.caretHeight=caret.height;
        });
    }
    void OnPaint(CefRefPtr<CefBrowser>,PaintElementType type,const RectList& dirty,
        const void* buffer,int w,int h) override{
        if(type!=PET_VIEW || hidden_ || !buffer || w<1 || h<1 || w>maxWidth || h>maxHeight)return;
        fullPaint_=!publish([&]{
            const auto* source=static_cast<const unsigned char*>(buffer);
            if(fullPaint_ || w!=shared_.width || h!=shared_.height || !shared_.frame) {
                std::memcpy(shared_.bgra,source,std::size_t(w)*h*4);
            } else for(const auto& r:dirty){
                const int x=std::clamp(r.x,0,w), end=std::clamp(r.x+r.width,x,w);
                for(int y=std::clamp(r.y,0,h);y<std::min(h,r.y+r.height);++y){
                    const auto start=(std::size_t(y)*w+x)*4;
                    std::memcpy(shared_.bgra+start,source+start,std::size_t(end-x)*4);
                }
            }
            shared_.width=w;
            shared_.height=h;
            ++shared_.frame;
        },0);
    }
    void tick(){
        if(!browser_)return;
        std::array<Command,queueSize> batch;
        unsigned n=0;
        publish([&]{
            while(shared_.read!=shared_.write && n<queueSize){
                batch[n++]=shared_.commands[shared_.read%queueSize];
                ++shared_.read;
            }
        },0);
        for(unsigned i=0;i<n;i++)command(batch[i]);
    }
    bool closed()const{return closed_;}
private:
    template<class F>bool publish(F fn,DWORD wait=15) {
        const auto lock=WaitForSingleObject(lock_,wait);
        if(lock!=WAIT_OBJECT_0 && lock!=WAIT_ABANDONED)return false;
        fn();
        ReleaseMutex(lock_);
        return true;
    }
    static bool flushCookies(CefRefPtr<CefBrowserHost> host,
                             CefRefPtr<CefCompletionCallback> callback=nullptr){
        const auto manager=host->GetRequestContext()->GetCookieManager(nullptr);
        return manager&&manager->FlushStore(callback);
    }
    void status(const std::string& value){publish([&]{text(shared_.status,value);});}
    void command(const Command& c){
        if(!browser_||closing_)return;
        const auto host=browser_->GetHost();
        CefMouseEvent mouse;
        mouse.x=c.a;mouse.y=c.b;mouse.modifiers=mouseFlags_;
        switch(c.op){
        case Op::navigate: {
            const auto end=std::find(std::begin(c.text),std::end(c.text),0);
            const std::string url(c.text,end);
            if(allowed(url))browser_->GetMainFrame()->LoadURL(url);
            else status("Enter an HTTPS address. Local addresses and other schemes are blocked.");
            break;
        }
        case Op::back: if(browser_->CanGoBack())browser_->GoBack();break;
        case Op::forward: if(browser_->CanGoForward())browser_->GoForward();break;
        case Op::reload:
            if(loading_)browser_->StopLoad();
            else if(!flushCookies(host,new FlushBeforeNavigation(browser_,false)))browser_->Reload();
            break;
        case Op::resize:
            width_=std::clamp(c.a,1,maxViewWidth);height_=std::clamp(c.b,1,maxViewHeight);host->WasResized();break;
        case Op::hidden:
            hidden_=c.a!=0;
            fullPaint_=true;
            host->WasHidden(hidden_);
            break;
        case Op::focus: host->SetFocus(c.a!=0);break;
        case Op::move: host->SendMouseMoveEvent(mouse,c.c!=0);break;
        case Op::click: {
            if(c.c<0 || c.c>2)break;
            const unsigned flags[]={EVENTFLAG_LEFT_MOUSE_BUTTON,EVENTFLAG_RIGHT_MOUSE_BUTTON,EVENTFLAG_MIDDLE_MOUSE_BUTTON};
            const cef_mouse_button_type_t types[]={MBT_LEFT,MBT_RIGHT,MBT_MIDDLE};
            if(c.d){
                mouseFlags_|=flags[c.c];
                const auto now=GetTickCount64();
                const bool consecutive=c.c==lastButton_&&now-lastClick_<=GetDoubleClickTime()&&
                    std::abs(c.a-lastClickX_)<=GetSystemMetrics(SM_CXDOUBLECLK)&&
                    std::abs(c.b-lastClickY_)<=GetSystemMetrics(SM_CYDOUBLECLK);
                clickCount_=consecutive?clickCount_%3+1:1;
                lastButton_=c.c;
                lastClickX_=c.a;
                lastClickY_=c.b;
                lastClick_=now;
            }else mouseFlags_&=~flags[c.c];
            mouse.modifiers=mouseFlags_;
            host->SendMouseClickEvent(mouse,types[c.c],!c.d,clickCount_);break;
        }
        case Op::scroll: host->SendMouseWheelEvent(mouse,c.c,c.d);break;
        case Op::key: {
            CefKeyEvent key;
            key.type=c.b?KEYEVENT_RAWKEYDOWN:KEYEVENT_KEYUP;
            key.windows_key_code=c.a;
            key.native_key_code=1|(MapVirtualKeyW(c.a,MAPVK_VK_TO_VSC)<<16);
            if(!c.b)key.native_key_code|=int(0xc0000000u);
            key.modifiers=((c.c&1)?EVENTFLAG_SHIFT_DOWN:0)|((c.c&2)?EVENTFLAG_CONTROL_DOWN:0)|
                ((c.c&4)?EVENTFLAG_ALT_DOWN:0);
            host->SendKeyEvent(key);break;
        }
        case Op::text: {
            wchar_t chars[4]{};
            const int length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,c.text,-1,chars,4);
            for(int i=0;i<length-1;i++){
                CefKeyEvent key;
                key.type=KEYEVENT_CHAR;key.character=chars[i];key.unmodified_character=chars[i];
                key.windows_key_code=chars[i];key.native_key_code=1;
                host->SendKeyEvent(key);
            }
            break;
        }
        case Op::close:
            closing_=true;
            if(!flushCookies(host,new FlushBeforeNavigation(browser_,true)))host->CloseBrowser(true);
            break;
        case Op::imeCompose: {
            const CefString composition(c.text);
            const auto cursor=std::clamp(c.a,0,int(composition.length()));
            CefCompositionUnderline underline;
            underline.range=CefRange(0,int(composition.length()));
            underline.color=CefColorSetARGB(255,60,125,227);
            underline.thick=1;
            host->ImeSetComposition(composition,{underline},noReplacement(),CefRange(cursor,cursor));
            break;
        }
        case Op::imeCommit: host->ImeCommitText(CefString(c.text),noReplacement(),0);break;
        case Op::imeCancel: host->ImeCancelComposition();break;
        }
    }
    Shared& shared_;HANDLE lock_;
    CefRefPtr<CefBrowser> browser_;
    int width_=760,height_=440;
    bool hidden_=false,closed_=false,closing_=false,loading_=false,failed_=false,fullPaint_=true;
    unsigned mouseFlags_=0;
    ULONGLONG lastClick_=0;
    int lastButton_=-1,lastClickX_=0,lastClickY_=0,clickCount_=1;
    IMPLEMENT_REFCOUNTING(Client);
};

HANDLE handle(CefRefPtr<CefCommandLine> args,const char* name) {
    const auto value=args->GetSwitchValue(name).ToString();
    if(value.empty() || value.find_first_not_of("0123456789")!=std::string::npos)return nullptr;
    const auto h=reinterpret_cast<HANDLE>(std::strtoull(value.c_str(),nullptr,10));
    if(!SetHandleInformation(h,HANDLE_FLAG_INHERIT,0))return nullptr;
    return h;
}
}

int RunConsoleMain(int, char*[], void* sandbox_info, cef_version_info_t*) {
    // The official bootstrap supplies sandbox info in every Chromium process.
    if(!sandbox_info)return 3;
    auto args=CefCommandLine::CreateCommandLine();
    args->InitFromString(GetCommandLineW());
    if(args->HasSwitch("no-sandbox"))return 4;
    CefMainArgs main(GetModuleHandleW(nullptr));
    const int child=CefExecuteProcess(main,nullptr,sandbox_info);
    if(child>=0)return child;
    const auto mapping=handle(args,"nc-view"), mutex=handle(args,"nc-mutex");
    if(!mapping || !mutex)return 4;
    auto* shared=static_cast<Shared*>(MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared)));
    if(!shared || shared->version!=protocol)return 5;
    CefSettings settings;
    settings.windowless_rendering_enabled=true;
    settings.no_sandbox=false;
    settings.command_line_args_disabled=true;
    settings.log_severity=LOGSEVERITY_DISABLE;
    std::error_code ec;
    const std::filesystem::path profile(args->GetSwitchValue("nc-profile").ToWString());
    std::filesystem::path scratch;
    if(profile.empty()){
        const auto temp=std::filesystem::temp_directory_path(ec);
        if(ec)return 6;
        scratch=temp/("NoContent-YourBrowser-"+std::to_string(GetCurrentProcessId())+
            "-"+std::to_string(GetTickCount64()));
        if(!std::filesystem::create_directory(scratch,ec))return 6;
        CefString(&settings.root_cache_path)=scratch.wstring();
    }else{
        if(!profile.is_absolute())return 6;
        std::filesystem::create_directories(profile,ec);
        if(ec)return 6;
        CefString(&settings.root_cache_path)=profile.wstring();
        CefString(&settings.cache_path)=profile.wstring();
        settings.persist_session_cookies=true;
    }
    if(!CefInitialize(main,settings,new BrowserApp,sandbox_info)){
        const auto error=CefGetExitCode();
        if(!scratch.empty())std::filesystem::remove_all(scratch,ec);
        return error;
    }
    {
        CefRefPtr<Client> client=new Client(*shared,mutex);
        CefWindowInfo window;
        window.SetAsWindowless(nullptr);
        CefBrowserSettings options;
        options.javascript_access_clipboard=STATE_DISABLED;
        options.javascript_dom_paste=STATE_DISABLED;
        options.windowless_frame_rate=24;
        if(CefBrowserHost::CreateBrowser(window,client,home,options,nullptr,nullptr)){
            while(!client->closed()){
                CefDoMessageLoopWork();
                client->tick();
                Sleep(5);
            }
        }
    }
    CefShutdown();
    if(!scratch.empty())std::filesystem::remove_all(scratch,ec);
    UnmapViewOfFile(shared);
    return 0;
}
