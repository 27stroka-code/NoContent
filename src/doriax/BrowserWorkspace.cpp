#include "BrowserWorkspace.h"
#include "../session/SessionStore.h"
#include "../../components/your-browser/Address.h"
#include "../../components/your-browser/Protocol.h"
#include "Shape.h"
#include "component/MeshComponent.h"
#include "texture/TextureData.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <filesystem>
#include <iostream>
#include <string_view>
#include <tuple>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <imm.h>
#endif

namespace nc {
using namespace browser;
namespace {
using doriax::Vector3;
using doriax::Quaternion;
constexpr float border=.047f;
constexpr float toolbarHeight=.14f;
constexpr int toolbarPixels=66;
constexpr double pixelsPerMetre=465.;
constexpr unsigned browserCloseTimeoutMs=3000;
constexpr int leftEdge=1,rightEdge=2,bottomEdge=4,topEdge=8;
using Control=BrowserWorkspace::Control;
constexpr Control controls[]={Control::back,Control::forward,Control::reload,Control::address,Control::go,Control::close};
int chromeWidth(double width){return std::clamp(int((width-2*border)*pixelsPerMetre),300,maxWidth);}
WorkspaceRect controlRect(int width,Control control){
    switch(control){
    case Control::back:    return {8,8,42,50};
    case Control::forward: return {56,8,42,50};
    case Control::reload:  return {104,8,46,50};
    case Control::address: return {158,8,double(width-266),50};
    case Control::go:      return {double(width-101),8,47,50};
    case Control::close:   return {double(width-48),8,40,50};
    default: return {};
    }
}
std::pair<int,int> pageSize(Position size){
    const double w=size.x-2*border,h=size.y-2*border-toolbarHeight;
    const double scale=std::min({pixelsPerMetre,maxViewWidth/w,maxViewHeight/h});
    return {std::max(1,int(w*scale)),std::max(1,int(h*scale))};
}
Vector3 vector(Position p){return {float(p.x),float(p.y),float(p.z)};}
Position position(Vector3 v){return {v.x,v.y,v.z};}
Quaternion rotation(const EntityMetadata& body){
    const auto& q=body.rotation;
    return {float(q[0]),float(q[1]),float(q[2]),float(q[3])};
}
std::filesystem::path browserPath(){
#ifdef _WIN32
    std::error_code error;
    const auto root=std::filesystem::current_path(error)/"components"/"your-browser";
    if(!error&&std::filesystem::is_regular_file(root/"YourBrowser.exe",error)&&
       std::filesystem::is_regular_file(root/"YourBrowser.dll",error)&&
       std::filesystem::is_regular_file(root/"libcef.dll",error))return root;
#endif
    return {};
}

void screenMesh(doriax::Shape& shape){
    shape.createBox(.03f,.03f,.03f);
    auto& mesh=shape.getComponent<doriax::MeshComponent>();
    mesh.buffer.clearAll();
    mesh.indices.clear();
    mesh.submeshes[0].attributes.clear();
    mesh.buffer.addAttribute(doriax::AttributeType::POSITION,3);
    mesh.buffer.addAttribute(doriax::AttributeType::NORMAL,3);
    mesh.buffer.addAttribute(doriax::AttributeType::TEXCOORD1,2);
    for(const auto point:{Vector3{-.5f,-.5f,0},Vector3{.5f,-.5f,0},Vector3{.5f,.5f,0},
                          Vector3{-.5f,-.5f,0},Vector3{.5f,.5f,0},Vector3{-.5f,.5f,0}}){
        mesh.buffer.addVector3(doriax::AttributeType::POSITION,point);
        mesh.buffer.addVector3(doriax::AttributeType::NORMAL,{0,0,1});
        mesh.buffer.addVector2(doriax::AttributeType::TEXCOORD1,{point.x+.5f,.5f-point.y});
    }
    mesh.vertexCount=mesh.submeshes[0].vertexCount=6;
    mesh.needUpdateAABB=mesh.needUpdateBuffer=true;
    shape.setReceiveLights(false);
    shape.setReceiveShadows(false);
    shape.setCastShadows(false);
}

std::unique_ptr<doriax::Shape> texturedPanel(doriax::Scene& scene,const char* id){
    auto shape=std::make_unique<doriax::Shape>(&scene);
    screenMesh(*shape);
    static unsigned char placeholder[4]={23,30,44,255};
    doriax::TextureData data(1,1,4,doriax::ColorFormat::RGBA,4,placeholder);
    data.setDataOwned(false);
    shape->setTexture(id,data);
    shape->setColor(1,1,1);
    auto& texture=shape->getComponent<doriax::MeshComponent>().submeshes[0].material.baseColorTexture;
    texture.setReleaseDataAfterLoad(false);
    texture.load();
    return shape;
}
bool upload(doriax::Shape& shape,const char* label,int w,int h,int& lastW,int& lastH,
            const unsigned char* data,std::size_t size){
    auto& mesh=shape.getComponent<doriax::MeshComponent>().submeshes[0];
    auto* texture=mesh.material.baseColorTexture.getRender();
    if(!texture)return false;
    if(w!=lastW||h!=lastH){
        texture->destroyTexture();
#ifdef NC_DORIAX_LEGACY
        texture->createDynamicTexture(label,w,h,true);
#else
        texture->createDynamicTexture(label,w,h,doriax::ColorFormat::RGBA,
            doriax::TextureFilter::LINEAR,doriax::TextureWrap::CLAMP_TO_EDGE);
#endif
        mesh.needUpdateTexture=true;
        lastW=w;lastH=h;
    }
    texture->updateTexture(data,size);
    return true;
}

#ifdef _WIN32
class ChromePainter {
public:
    ~ChromePainter(){
        if(dc_)DeleteDC(dc_);
        if(bitmap_)DeleteObject(bitmap_);
        if(ui_)DeleteObject(ui_);
        if(mono_)DeleteObject(mono_);
        if(small_)DeleteObject(small_);
    }
    bool prepare(int width){
        if(!dc_){
            dc_=CreateCompatibleDC(nullptr);
            ui_=font(L"Segoe UI",30);
            mono_=font(L"Consolas",25);
            small_=font(L"Segoe UI",17);
        }
        if(!dc_||!ui_||!mono_||!small_)return false;
        if(width==width_)return pixels_!=nullptr;
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=width;
        info.bmiHeader.biHeight=-toolbarPixels;
        info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;
        void* pixels=nullptr;
        const auto bitmap=CreateDIBSection(dc_,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
        if(!bitmap||!pixels)return false;
        SelectObject(dc_,bitmap);
        if(bitmap_)DeleteObject(bitmap_);
        bitmap_=bitmap;
        pixels_=static_cast<unsigned char*>(pixels);
        width_=width;
        SetBkMode(dc_,TRANSPARENT);
        return true;
    }
    void draw(int width,const std::string& address,const std::string& status,
              bool editing,Control hovered,Control pressed,TextBuffer& editor){
        fill({0,0,double(width),toolbarPixels},RGB(35,43,57));
        for(auto control:controls){
            const auto box=controlRect(width,control);
            if(control==Control::address){
                fill(box,editing?RGB(53,124,186):RGB(70,84,105));
                fill({box.x+1,box.y+1,box.w-2,box.h-2},RGB(15,22,34));
                const auto old=SelectObject(dc_,mono_);
                SIZE extent{};
                GetTextExtentPoint32W(dc_,L"M",1,&extent);
                editor.cellWidth=std::max(1L,extent.cx);
                if(editing){
                    editor.reveal(address,box.w,box.h);
                    for(const auto& band:editor.selectionBoxes(address,box.w,box.h))
                        fill({box.x+band[0],box.y+12,band[2],26},RGB(48,87,131));
                    const double caret=box.x+8+(double(editor.location(address).second)-editor.firstColumn)*editor.cellWidth;
                    if(caret<box.x+box.w-5)fill({caret,box.y+12,2,26},RGB(170,219,255));
                }
                SelectObject(dc_,old);
                const auto visible=editing?editor.visible(address,box.w,box.h):address;
                const auto detail=editing?std::string{}:status;
                text(visible,{box.x+8,box.y+(detail.empty()?0:1),box.w-16,detail.empty()?box.h:28},
                    mono_,RGB(242,247,255),DT_LEFT|DT_END_ELLIPSIS);
                if(!detail.empty())
                    text(detail,{box.x+8,box.y+29,box.w-16,20},small_,RGB(173,198,224),DT_LEFT|DT_END_ELLIPSIS);
                continue;
            }
            const auto base=control==Control::close?RGB(67,48,61):RGB(42,57,77);
            fill(box,control==pressed?RGB(75,108,143):control==hovered?RGB(58,82,109):base);
            const char* glyph=control==Control::back?"‹":control==Control::forward?"›":
                control==Control::reload?"↻":control==Control::go?"Go":"×";
            text(glyph,box,control==Control::go?mono_:ui_,RGB(236,246,255),DT_CENTER);
        }
        GdiFlush();
        for(std::size_t i=0;i<size();i+=4){std::swap(pixels_[i],pixels_[i+2]);pixels_[i+3]=255;}
    }
    const unsigned char* pixels()const{return pixels_;}
    std::size_t size()const{return std::size_t(width_)*toolbarPixels*4;}
private:
    static HFONT font(const wchar_t* family,int size){
        return CreateFontW(-size,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,FF_DONTCARE,family);
    }
    static RECT rect(WorkspaceRect r){return {LONG(r.x),LONG(r.y),LONG(r.x+r.w),LONG(r.y+r.h)};}
    void fill(WorkspaceRect r,COLORREF color){
        const auto bounds=rect(r);
        const auto brush=CreateSolidBrush(color);
        if(brush){FillRect(dc_,&bounds,brush);DeleteObject(brush);}
    }
    void text(std::string_view value,WorkspaceRect box,HFONT font,COLORREF color,UINT align){
        if(value.empty())return;
        wchar_t wide[512];
        const auto length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),int(value.size()),wide,512);
        if(!length)return;
        auto bounds=rect(box);
        const auto old=SelectObject(dc_,font);
        SetTextColor(dc_,color);
        DrawTextW(dc_,wide,length,&bounds,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|align);
        SelectObject(dc_,old);
    }
    HDC dc_=nullptr;
    HBITMAP bitmap_=nullptr;
    HFONT ui_=nullptr,mono_=nullptr,small_=nullptr;
    unsigned char* pixels_=nullptr;
    int width_=0;
};
#endif

template<class T>T field(const EventData& data,const char* name) {
    const auto it=data.find(name);
    if(it!=data.end())if(const auto* value=std::get_if<T>(&it->second))return *value;
    return {};
}
int keyCode(int key) {
    if((key>=65&&key<=90)||(key>=48&&key<=57))return key;
    if(key>=290&&key<=313)return 112+key-290; // Doriax F1–F24 to Windows virtual keys.
    if(key>=320&&key<=329)return 96+key-320;
    switch(key){
    case 32:return 32;
    case 39:return 222;
    case 44:return 188;
    case 45:return 189;
    case 46:return 190;
    case 47:return 191;
    case 59:return 186;
    case 61:return 187;
    case 91:return 219;
    case 92:return 220;
    case 93:return 221;
    case 96:return 192;
    case 257:return 13;
    case 258:return 9;
    case 259:return 8;
    case 260:return 45;
    case 261:return 46;
    case 262:return 39;
    case 263:return 37;
    case 264:return 40;
    case 265:return 38;
    case 266:return 33;
    case 267:return 34;
    case 268:return 36;
    case 269:return 35;
    case 330:return 110;
    case 331:return 111;
    case 332:return 106;
    case 333:return 109;
    case 334:return 107;
    case 335:return 13;
    case 340:case 344:return 16;
    case 341:case 345:return 17;
    case 342:case 346:return 18;
    default:return 0;
    }
}
}

struct BrowserWorkspace::Impl {
    Impl(Workspace& ws,World& w,doriax::Scene& s):workspace(ws),world(w),scene(s){}
    Workspace& workspace;
    World& world;
    doriax::Scene& scene;
    std::filesystem::path component;
    EntityId entity=0;
    bool wasHeld=false;
    std::unique_ptr<doriax::Shape> frame,screen,chrome;
    unsigned uploaded=0,hover=0,buttons=0;
    int textureW=0,textureH=0,pointerX=0,pointerY=0;
    int chromeW=0,chromeH=0;
    Control chromeHover=Control::none,chromePressed=Control::none;
    Vector3 dragCentre,dragSize,previewCentre,previewSize,dragOrigin;
    Quaternion dragRotation;
    unsigned edges=0;
    std::vector<unsigned char> rgba;
    unsigned serial=0, copied=0;
    int w=0,h=0,requestedW=0,requestedH=0;
    bool outside=true,focused=false,editingAddress=false,stopping=false,attempted=false,memoryLimit=false;
    std::string address="https://your-browser.invalid/",url,status,title,resumeUrl;
    TextBuffer addressEditor;
    bool inputFocused()const{
        return (focused||editingAddress)&&entity&&workspace.active()&&!workspace.held()&&workspace.edit().empty();
    }
    bool pageFocused()const{
        return focused&&inputFocused();
    }
    std::string caption()const{
        return status.empty()&&entity&&!uploaded?"Preparing browser screen…":status;
    }
#ifdef _WIN32
    ChromePainter painter;
    using ChromeState=std::tuple<int,std::string,std::string,bool,Control,Control,std::size_t,std::size_t>;
    ChromeState lastChrome;
    HANDLE process=nullptr,job=nullptr,mapping=nullptr,mutex=nullptr,completion=nullptr;
    HWND inputWindow=nullptr;
    Shared* shared=nullptr;
    std::deque<Command> pending;
    ULONGLONG deadline=0;
    int caretX=0,caretY=0,caretHeight=0;
    ~Impl(){release();}
    void release(){
        if(inputWindow)RemoveWindowSubclass(inputWindow,inputProc,1);
        inputWindow=nullptr;
        if(job && process){
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION usage{};
            if(QueryInformationJobObject(job,JobObjectExtendedLimitInformation,&usage,sizeof usage,nullptr))
                std::cout<<"[BROWSER] peak_job_commit_bytes="<<usage.PeakJobMemoryUsed<<'\n';
        }
        if(shared)UnmapViewOfFile(shared);
        shared=nullptr;
        pending.clear();
        for(auto* h:{&job,&process,&mapping,&mutex,&completion})if(*h){CloseHandle(*h);*h=nullptr;}
        rgba.clear();rgba.shrink_to_fit();w=h=requestedW=requestedH=caretHeight=0;copied=0;
        title.clear();url.clear();
        address="https://your-browser.invalid/";
        stopping=memoryLimit=focused=editingAddress=false;outside=true;
    }
    bool lock(DWORD wait=0){
        const auto result=WaitForSingleObject(mutex,wait);
        return result==WAIT_OBJECT_0 || result==WAIT_ABANDONED;
    }
    bool start(){
        std::error_code profileError;
        const auto profile=std::filesystem::absolute(SessionStore::defaultRoot()/L"YourBrowser",
                                                     profileError).lexically_normal();
        if(profileError)return false;
        SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
        job=CreateJobObjectW(nullptr,nullptr);
        mutex=CreateMutexW(&sa,FALSE,nullptr);
        mapping=CreateFileMappingW(INVALID_HANDLE_VALUE,&sa,PAGE_READWRITE,0,sizeof(Shared),nullptr);
        completion=CreateIoCompletionPort(INVALID_HANDLE_VALUE,nullptr,0,1);
        if(!job||!mutex||!mapping||!completion)return false;
        shared=static_cast<Shared*>(MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared)));
        if(!shared)return false;
        shared->version=protocol;
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
        limit.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_JOB_MEMORY;
        limit.JobMemoryLimit=jobLimit;
        if(!SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limit,sizeof limit))return false;
        JOBOBJECT_ASSOCIATE_COMPLETION_PORT port{this,completion};
        if(!SetInformationJobObject(job,JobObjectAssociateCompletionPortInformation,&port,sizeof port))return false;
        SIZE_T bytes=0;
        InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
        std::vector<std::uintptr_t> storage((bytes+sizeof(std::uintptr_t)-1)/sizeof(std::uintptr_t));
        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb=sizeof startup;
        startup.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if(!InitializeProcThreadAttributeList(startup.lpAttributeList,1,0,&bytes))return false;
        HANDLE inherited[]={mapping,mutex};
        const auto exe=component/L"YourBrowser.exe";
        std::wstring command=L"\""+exe.wstring()+L"\" --nc-view="+
            std::to_wstring(reinterpret_cast<std::uintptr_t>(mapping))+L" --nc-mutex="+
            std::to_wstring(reinterpret_cast<std::uintptr_t>(mutex))+
            L" --nc-profile=\""+profile.wstring()+L"\"";
        PROCESS_INFORMATION pi{};
        const BOOL ok=UpdateProcThreadAttribute(startup.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
            inherited,sizeof inherited,nullptr,nullptr) &&
            CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,TRUE,
                EXTENDED_STARTUPINFO_PRESENT|CREATE_SUSPENDED|CREATE_NO_WINDOW,nullptr,component.c_str(),
                &startup.StartupInfo,&pi);
        DeleteProcThreadAttributeList(startup.lpAttributeList);
        if(!ok)return false;
        process=pi.hProcess;
        const bool assigned=AssignProcessToJobObject(job,process)!=FALSE;
        const bool started=assigned&&ResumeThread(pi.hThread)!=DWORD(-1);
        if(!started)TerminateProcess(process,1);
        CloseHandle(pi.hThread);
        if(started){
            inputWindow=FindWindowW(L"DoriaxGameWindow",nullptr);
            DWORD pid=0;
            if(!inputWindow||GetWindowThreadProcessId(inputWindow,&pid)!=GetCurrentThreadId()||
               !SetWindowSubclass(inputWindow,inputProc,1,reinterpret_cast<DWORD_PTR>(this)))inputWindow=nullptr;
            std::cout<<"[BROWSER] subprocess_started limit_commit_bytes="<<jobLimit<<" pid="<<pi.dwProcessId<<'\n';
        }
        return started;
    }
    void flush(){
        if(!shared||pending.empty()||!lock())return;
        while(!pending.empty()&&shared->write-shared->read<queueSize){
            shared->commands[shared->write%queueSize]=pending.front();
            pending.pop_front();
            ++shared->write;
        }
        ReleaseMutex(mutex);
    }
    bool send(Op op,int a=0,int b=0,int c=0,int d=0,const std::string& value={}){
        if(!shared)return false;
        if(op==Op::move&&!pending.empty()&&pending.back().op==op)pending.pop_back();
        if(pending.size()>=queueSize*2){
            const auto move=std::find_if(pending.begin(),pending.end(),
                [](const Command& command){return command.op==Op::move;});
            if(move==pending.end())return false;
            pending.erase(move);
        }
        Command out{op,a,b,c,d,{}};
        std::memcpy(out.text,value.data(),std::min(value.size(),sizeof(out.text)-1));
        pending.push_back(out);
        flush();
        return true;
    }
    void stop(){
        if(!process || stopping)return;
        send(Op::close);
        stopping=true;deadline=GetTickCount64()+browserCloseTimeoutMs;
    }
    void positionCandidate(HWND window,HIMC context)const{
        if(!entity)return;
        RECT client{};
        if(!GetClientRect(window,&client))return;
        const auto scale=std::min(client.right/workspace.width(),client.bottom/workspace.height());
        const double x=workspace.mouseX(),y=workspace.mouseY()+24;
        CANDIDATEFORM candidate{};
        candidate.dwStyle=CFS_CANDIDATEPOS;
        candidate.ptCurrentPos={LONG(x*scale+(client.right-workspace.width()*scale)*.5),
                                LONG(y*scale+(client.bottom-workspace.height()*scale)*.5)};
        ImmSetCandidateWindow(context,&candidate);
    }
    bool composition(HWND window,LPARAM flags){
        const HIMC context=ImmGetContext(window);
        if(!context)return false;
        positionCandidate(window,context);
        const auto transfer=[&](DWORD kind,Op action){
            const auto bytes=ImmGetCompositionStringW(context,kind,nullptr,0);
            wchar_t value[512];
            if(bytes<=0||bytes>sizeof(value))return false;
            if(ImmGetCompositionStringW(context,kind,value,bytes)!=bytes)return false;
            char utf8[2048];
            const int length=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value,bytes/sizeof(wchar_t),
                utf8,sizeof(utf8)-1,nullptr,nullptr);
            if(length<=0)return false;
            const int caret=kind==GCS_COMPSTR?ImmGetCompositionStringW(context,GCS_CURSORPOS,nullptr,0):0;
            return send(action,caret,0,0,0,std::string(utf8,length));
        };
        const bool result=(flags&GCS_RESULTSTR)&&transfer(GCS_RESULTSTR,Op::imeCommit);
        const bool preedit=(flags&GCS_COMPSTR)&&transfer(GCS_COMPSTR,Op::imeCompose);
        ImmReleaseContext(window,context);
        return result||preedit;
    }
    static LRESULT CALLBACK inputProc(HWND window,UINT message,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data){
        auto& state=*reinterpret_cast<Impl*>(data);
        if(message==WM_NCDESTROY){
            RemoveWindowSubclass(window,inputProc,id);
            state.inputWindow=nullptr;
        }
        if(message==WM_KILLFOCUS&&state.inputFocused()){
            state.blur();
        }
        if(state.pageFocused()){
            if(message==WM_IME_SETCONTEXT)l&=~ISC_SHOWUICOMPOSITIONWINDOW;
            if(message==WM_IME_COMPOSITION&&state.composition(window,l))return 0;
            if(message==WM_IME_ENDCOMPOSITION)state.send(Op::imeCancel);
        }
        return DefSubclassProc(window,message,w,l);
    }
    bool poll(bool visible){
        if(!process)return false;
        flush();
        DWORD message=0;ULONG_PTR key=0;OVERLAPPED* detail=nullptr;
        while(GetQueuedCompletionStatus(completion,&message,&key,&detail,0)){
            if(message!=JOB_OBJECT_MSG_JOB_MEMORY_LIMIT||stopping)continue;
            memoryLimit=true;
            stop();
            status="Browser memory limit reached. Saving browser data…";
        }
        if(WaitForSingleObject(process,0)==WAIT_OBJECT_0 || (stopping&&GetTickCount64()>deadline)){
            const bool limited=memoryLimit;
            const bool ordered=stopping&&!limited;
            if(!ordered&&!url.empty())resumeUrl=url;
            release();
            status=limited?"Browser memory limit reached. Reload to retry.":
                ordered?"":"Browser stopped. Reload to retry.";
            return true;
        }
        if(stopping || !lock())return false;
        const auto read=[](const auto& bytes){return std::string(bytes,std::find(std::begin(bytes),std::end(bytes),'\0'));};
        const auto newTitle=read(shared->title),newUrl=read(shared->url),newStatus=read(shared->status);
        const bool changed=newTitle!=title||newUrl!=url||newStatus!=status;
        title=newTitle;url=newUrl;status=newStatus;
        caretX=shared->caretX;caretY=shared->caretY;caretHeight=shared->caretHeight;
        const bool frame=visible&&shared->frame!=copied&&shared->width>0&&shared->height>0&&
            shared->width<=maxWidth&&shared->height<=maxHeight;
        if(frame){
            w=shared->width;h=shared->height;copied=shared->frame;
            rgba.assign(shared->bgra,shared->bgra+std::size_t(w)*h*4);
            ++serial;
        }
        ReleaseMutex(mutex);
        if(frame)for(std::size_t i=0;i<rgba.size();i+=4){std::swap(rgba[i],rgba[i+2]);rgba[i+3]=255;}
        return changed||frame;
    }
#else
    bool send(Op,int=0,int=0,int=0,int=0,const std::string& ={}){return false;}
    bool start(){return false;}
    void stop(){}
    void release(){}
    bool poll(bool){return false;}
#endif
    void spawnPanel(){
        if(entity&&world.entities().count(entity)){attempted=false;return;}
        if(!workspace.cursorRay||!workspace.raycast)return;
        const auto ray=workspace.cursorRay(workspace.width()*.5,workspace.height()*.5);
        const auto eye=vector(ray.origin);
        auto forward=vector(ray.direction);
        forward.y=0;
        if(forward.squaredLength()<.0001f)forward={0,0,-1};
        forward.normalize();
        const auto obstacle=workspace.raycast(ray.origin,position(forward),3.1,0);
        const double distance=obstacle.hit?std::min(1.95,obstacle.distance-.25):1.95;
        if(distance<1.05){status="Face an open space to place the browser.";return;}
        const auto result=world.spawn({prefab,position(eye+forward*float(distance)),owner});
        if(!result){status="Could not place the browser in this session.";return;}
        entity=result.id;
        const double yaw=std::atan2(-forward.x,-forward.z)*.5;
        world.setRotation(entity,{std::cos(yaw),0,std::sin(yaw),0},owner);
        attempted=false;
        status="Starting Chromium…";
    }
    void dismiss(){
        edges=hover=buttons=0;
        blur();
        if(entity)world.remove(entity,owner);
        entity=0;
        wasHeld=false;
        screen.reset();chrome.reset();frame.reset();
        textureW=textureH=chromeW=chromeH=0;uploaded=0;
        resumeUrl.clear();stop();attempted=false;
    }
    void blur(){
        editingAddress=false;
        if(!focused)return;
        for(int button=0;button<3;++button)
            if(buttons&(1u<<button))send(Op::click,pointerX,pointerY,button,0);
        buttons=0;
        send(Op::imeCancel);
        send(Op::focus,0);
        focused=false;
    }
    std::optional<Vector3> project(Vector3 centre,Quaternion orientation,float face,bool frontOnly)const{
        if(!workspace.cursorRay)return std::nullopt;
        const auto ray=workspace.cursorRay(workspace.mouseX(),workspace.mouseY());
        const auto local=orientation.unitInverse();
        const auto origin=local*(vector(ray.origin)-centre);
        const auto direction=local*vector(ray.direction);
        if(std::abs(direction.z)<.0001f||(frontOnly&&(origin.z<=face||direction.z>=0)))return std::nullopt;
        const float distance=(face-origin.z)/direction.z;
        if(distance<0||distance>24)return std::nullopt;
        return origin+direction*distance;
    }
    void dragPreview(){
        const auto point=project(dragCentre,dragRotation,dragSize.z*.5f,false);
        if(!point)return;
        const auto delta=*point-dragOrigin;
        const float dx=(edges&leftEdge)?-delta.x:(edges&rightEdge)?delta.x:0;
        const float dy=(edges&bottomEdge)?-delta.y:(edges&topEdge)?delta.y:0;
        previewSize={std::clamp(dragSize.x+dx,.75f,4.6f),std::clamp(dragSize.y+dy,.5f,3.f),dragSize.z};
        const float x=(previewSize.x-dragSize.x)*((edges&leftEdge)?-.5f:.5f);
        const float y=(previewSize.y-dragSize.y)*((edges&bottomEdge)?-.5f:.5f);
        previewCentre=dragCentre+dragRotation*Vector3{x,y,0};
    }
    bool pointer(WorkspaceWorldPointer phase,int button,double wheelX,double wheelY){
        if(phase==WorkspaceWorldPointer::cancel){
            edges=hover=0;
            chromeHover=chromePressed=Control::none;
            blur();
            return false;
        }
        if(phase==WorkspaceWorldPointer::pickup)
            return entity&&!edges&&!workspace.held()&&workspace.grab(entity);
        if(edges){
            if(phase==WorkspaceWorldPointer::move||phase==WorkspaceWorldPointer::up)dragPreview();
            if(phase==WorkspaceWorldPointer::up&&button==0){
                if(world.resizeOwnedBox(entity,position(previewSize),position(previewCentre),owner))
                    if(std::getenv("NC_BROWSER_QA"))
                        std::cout<<"[BROWSER_QA] resize_pass entity="<<entity<<" width="<<previewSize.x<<" height="<<previewSize.y<<'\n';
                edges=0;
            }
            return true;
        }
        const bool releasePage=phase==WorkspaceWorldPointer::up&&button>=0&&button<3&&
            (buttons&(1u<<button));
        if(!entity||workspace.held()){
            if(releasePage)blur();
            return releasePage;
        }
        const auto item=world.entities().find(entity);
        if(item==world.entities().end())return false;
        const auto& body=item->second;
        const auto size=vector(body.physics.colliders.front().size);
        const auto centre=vector(body.position);
        const auto orientation=rotation(body);
        const auto cursor=project(centre,orientation,size.z*.5f,true);
        const bool inside=cursor&&std::abs(cursor->x)<=size.x*.5f&&std::abs(cursor->y)<=size.y*.5f&&
            !workspace.pointerOverUI()&&workspace.cursorHit().entity==entity;
        hover=0;
        if(inside){
            // The outer rim remains available for resize grips on every edge.
            if(cursor->x<-size.x*.5f+border)hover|=leftEdge;
            if(cursor->x> size.x*.5f-border)hover|=rightEdge;
            if(cursor->y<-size.y*.5f+border)hover|=bottomEdge;
            if(cursor->y> size.y*.5f-border)hover|=topEdge;
        }
        if(phase==WorkspaceWorldPointer::down&&inside&&hover&&button==0){
            blur();
            edges=hover;
            dragCentre=previewCentre=centre;
            dragSize=previewSize=size;
            dragRotation=orientation;
            dragOrigin=*cursor;
            return true;
        }
        const auto width=chromeWidth(size.x);
        const bool onChrome=inside&&!hover&&cursor->y>=size.y*.5f-border-toolbarHeight;
        const double barX=onChrome?(.5+cursor->x/(size.x-2*border))*width:0;
        const double barY=onChrome?(size.y*.5f-border-cursor->y)*toolbarPixels/toolbarHeight:0;
        chromeHover=Control::none;
        if(onChrome)for(auto control:controls)
            if(controlRect(width,control).contains(barX,barY)){chromeHover=control;break;}
        if(phase==WorkspaceWorldPointer::up&&button==0&&chromePressed!=Control::none){
            const auto selected=chromePressed;
            chromePressed=Control::none;
            if(selected==chromeHover&&selected!=Control::address)activate(selected);
            else if(selected==Control::address&&!onChrome)blur();
            return true;
        }
        if(phase==WorkspaceWorldPointer::down&&onChrome){
            if(button==0){
                const bool wasEditing=editingAddress;
                if(chromeHover!=Control::go&&chromeHover!=Control::address)blur();
                chromePressed=chromeHover;
                if(chromePressed==Control::address){
                    if(!wasEditing)focusAddress();
                    else addressEditor.click(address,barX-controlRect(width,Control::address).x-8,0);
                }
            }
            return true;
        }
        if(phase==WorkspaceWorldPointer::move&&chromePressed==Control::address&&onChrome){
            addressEditor.click(address,barX-controlRect(width,Control::address).x-8,0,true);
            return true;
        }
        const bool page=inside&&!hover&&!onChrome&&requestedW>0&&requestedH>0;
        if(page){
            pointerX=std::clamp(int((.5f+cursor->x/(size.x-2*border))*requestedW),0,requestedW-1);
            const float fromPageTop=size.y*.5f-border-toolbarHeight-cursor->y;
            pointerY=std::clamp(int(fromPageTop/(size.y-2*border-toolbarHeight)*requestedH),0,requestedH-1);
        }
        if(phase==WorkspaceWorldPointer::move){
            if(page||!outside)send(Op::move,pointerX,pointerY,!page);
            outside=!page;
        }else if(phase==WorkspaceWorldPointer::down){
            if(!page){blur();return inside;}
            editingAddress=false;
            if(send(Op::focus,1))focused=true;
            if(button>=0&&button<3&&send(Op::click,pointerX,pointerY,button,1))buttons|=1u<<button;
        }else if(releasePage){
            send(Op::click,pointerX,pointerY,button,0);
            buttons&=~(1u<<button);
            return true;
        }else if(phase==WorkspaceWorldPointer::scroll&&page){
            send(Op::scroll,pointerX,pointerY,int(std::clamp(wheelX,-12.,12.)*85),
                 int(std::clamp(wheelY,-12.,12.)*85));
        }
        return inside;
    }
    void draw(const EntityMetadata& body){
        if(!frame){
            frame=std::make_unique<doriax::Shape>(&scene);
            frame->createBox(1,1,1);
            frame->setReceiveLights(false);
            frame->setCastShadows(false);
            frame->setReceiveShadows(false);
            screen=texturedPanel(scene,"NoContent:WorldBrowser");
            chrome=texturedPanel(scene,"NoContent:WorldBrowserChrome");
        }
        const auto c=edges?previewCentre:vector(body.position);
        const auto size=edges?previewSize:vector(body.physics.colliders.front().size);
        const auto rot=edges?dragRotation:rotation(body);
        frame->setPosition(c);
        frame->setScale(size);
        frame->setRotation(rot);
        if(edges)frame->setColor(.33f,.56f,.77f);
        else if(hover&&workspace.active())frame->setColor(.23f,.42f,.58f);
        else frame->setColor(.055f,.073f,.10f);
        const float innerWidth=size.x-2*border;
        const float z=size.z*.5f+.002f;
        screen->setPosition(c+rot*Vector3{0,-toolbarHeight*.5f,z});
        screen->setScale(Vector3{innerWidth,size.y-2*border-toolbarHeight,1});
        screen->setRotation(rot);
        chrome->setPosition(c+rot*Vector3{0,size.y*.5f-border-toolbarHeight*.5f,z});
        chrome->setScale(Vector3{innerWidth,toolbarHeight,1});
        chrome->setRotation(rot);
        if(!rgba.empty()&&uploaded!=serial&&upload(*screen,"Browser world screen",w,h,textureW,textureH,
                                                    rgba.data(),rgba.size())){
            if(std::getenv("NC_BROWSER_QA")&&!uploaded)
                std::cout<<"[BROWSER] world_frame_uploaded "<<w<<"x"<<h<<" entity="<<entity<<'\n';
            uploaded=serial;
        }
#ifdef _WIN32
        // Repaint the trusted browser controls only when their appearance changes.
        const auto width=chromeWidth(size.x);
        const auto shownAddress=editingAddress||url.empty()?address:url;
        const auto detail=caption();
        ChromeState current{width,shownAddress,detail,editingAddress,chromeHover,chromePressed,
                            addressEditor.caret,addressEditor.anchor};
        if((!chromeW||current!=lastChrome)&&painter.prepare(width)){
            painter.draw(width,shownAddress,detail,editingAddress,chromeHover,chromePressed,addressEditor);
            if(upload(*chrome,"Browser world toolbar",width,toolbarPixels,chromeW,chromeH,
                      painter.pixels(),painter.size())){
                if(!std::get<0>(lastChrome)&&std::getenv("NC_BROWSER_QA"))
                    std::cout<<"[BROWSER] world_toolbar_uploaded\n";
                lastChrome=std::move(current);
            }
        }
#endif
    }
    void focusAddress(){
        blur();
        if(!url.empty())address=url;
        addressEditor.reset(address);
        addressEditor.key(address,'A',2);
        editingAddress=true;
    }
    void navigate(){
        const auto destination=addressDestination(editingAddress||url.empty()?address:url);
        if(!destination.empty()&&send(Op::navigate,0,0,0,0,destination))blur();
    }
    void insertAddress(const std::string& value){
        const auto selected=addressEditor.selection(address).size();
        if(address.size()-selected+value.size()<=512&&validTextUtf8(value,false))
            addressEditor.insert(address,value);
    }
    void pasteAddress(){
#ifdef _WIN32
        if(!OpenClipboard(inputWindow))return;
        std::string value;
        if(const auto data=GetClipboardData(CF_UNICODETEXT)){
            if(const auto* begin=static_cast<const wchar_t*>(GlobalLock(data))){
                const auto limit=begin+std::min<std::size_t>(GlobalSize(data)/sizeof(wchar_t),513);
                const auto end=std::find(begin,limit,L'\0');
                char utf8[512];
                if(end!=limit&&end!=begin){
                    const int size=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,begin,int(end-begin),
                        utf8,sizeof(utf8),nullptr,nullptr);
                    if(size>0)value.assign(utf8,size);
                }
                GlobalUnlock(data);
            }
        }
        CloseClipboard();
        if(!value.empty())insertAddress(value);
#endif
    }
    void activate(Control control){
        switch(control){
        case Control::back: send(Op::back);break;
        case Control::forward: send(Op::forward);break;
        case Control::reload: if(stopping||!send(Op::reload))attempted=false;break;
        case Control::go: navigate();break;
        case Control::close: dismiss();break;
        default: break;
        }
    }
    void event(const std::string& name,const EventData& data){
        if(!workspace.active())return;
        if(name=="workspace:tool"){
            if(field<std::string>(data,"tool")=="browser")spawnPanel();
        }else if(name=="workspace:key"){
            const int key=int(field<double>(data,"key"));
            const int mods=int(field<double>(data,"modifiers"));
            const bool down=field<bool>(data,"down");
            if(down&&key==256){blur();return;}
            if(editingAddress){
                if(down&&key==257)navigate();
                else if(down&&key=='V'&&(mods&2))pasteAddress();
                else if(down&&key!=258)addressEditor.key(address,key,mods);
                return;
            }
            if(!pageFocused())return;
            if(key=='L'&&(mods&2)){
                if(down)focusAddress();
            }else if(key==294||(key=='R'&&(mods&2))){
                if(down)activate(Control::reload);
            }else if((mods&4)&&(key==263||key==262)){
                if(down)send(key==263?Op::back:Op::forward);
            }else if(const int code=keyCode(key))send(Op::key,code,down,mods);
        }else if(name=="workspace:text"){
            const auto value=field<std::string>(data,"text");
            if(editingAddress)insertAddress(value);
            else if(pageFocused())send(Op::text,0,0,0,0,value);
        }
    }
};

BrowserWorkspace::BrowserWorkspace(Workspace& workspace,World& world,doriax::Scene& scene)
    :impl_(std::make_unique<Impl>(workspace,world,scene)){
#ifdef _WIN32
    if(!world.prefabs().find(prefab))return;
    impl_->component=browserPath();
    workspace.putTool(modId,{"browser","Your Browser","textures/browser.png","",""});
    workspace.nativeEvent=[this](const std::string& route,const std::string& event,const EventData& data){
        if(route!=owner&&(route!=modId||event!="workspace:tool"||field<std::string>(data,"tool")!="browser"))return false;
        impl_->event(event,data);return true;
    };
    workspace.nativeFocus=[this]{return impl_->inputFocused()?std::string(owner):std::string{};};
    workspace.nativeWorldPointer=[this](WorkspaceWorldPointer phase,int button,double x,double y){
        return impl_->pointer(phase,button,x,y);
    };
#endif
}
BrowserWorkspace::~BrowserWorkspace(){
    if(!available())return;
    impl_->workspace.nativeEvent={};
    impl_->workspace.nativeFocus={};
    impl_->workspace.nativeWorldPointer={};
    impl_->stop();
#ifdef _WIN32
    if(impl_->process)WaitForSingleObject(impl_->process,browserCloseTimeoutMs);
#endif
}
bool BrowserWorkspace::available()const{return supported()&&impl_->world.prefabs().find(prefab);}
bool BrowserWorkspace::supported(){
#ifdef _WIN32
    return true;
#else
    return false;
#endif
}
PhysicsProperties BrowserWorkspace::panelPhysics(){
    PhysicsProperties config;
    config.motion=BodyMotion::dynamic;
    config.gravity=0;
    config.mass=3;
    config.restitution=0;
    config.colliders={{ColliderShape::box,{},panelSize}};
    return config;
}
std::string BrowserWorkspace::pageStatus()const{
    const auto detail=impl_->caption();
    return detail.empty()?impl_->title:detail;
}
const std::string& BrowserWorkspace::pageUrl()const{return impl_->url;}
Position BrowserWorkspace::controlOffset(Position size,Control control){
    const auto width=chromeWidth(size.x);
    const auto box=controlRect(width,control);
    return {((box.x+box.w*.5)/width-.5)*(size.x-2*border),
            size.y*.5-border-(box.y+box.h*.5)*toolbarHeight/toolbarPixels,size.z*.5};
}
Position BrowserWorkspace::pageOffset(Position size,int x,int y){
    const auto [w,h]=pageSize(size);
    return {(double(x)/w-.5)*(size.x-2*border),
            size.y*.5-border-toolbarHeight-double(y)/h*(size.y-2*border-toolbarHeight),size.z*.5};
}
void BrowserWorkspace::update(){
    if(!available())return;
    auto& p=*impl_;auto& ws=p.workspace;
    if(p.entity&&std::none_of(ws.tools().begin(),ws.tools().end(),
        [](const auto& tool){return tool.owner==modId&&tool.spec.id=="browser";}))p.dismiss();
    auto panel=p.world.entities().find(p.entity);
    if(p.entity&&panel==p.world.entities().end())p.dismiss();
    const bool placed=panel!=p.world.entities().end();
    const bool held=placed&&ws.held()==p.entity;
    if(placed&&p.wasHeld&&!held)p.world.setPosition(p.entity,panel->second.position,owner);
    p.wasHeld=held;
    p.poll(placed);
#ifdef _WIN32
    if(placed&&!p.attempted&&!p.process){
        p.attempted=true;
        p.component=browserPath();
        if(p.component.empty())p.status="Install the Your Browser component beside NoContent.exe.";
        else if(!p.start()){p.release();p.status="Could not start the sandboxed browser component.";}
        else {
            p.status="Starting Chromium…";
            if(!p.resumeUrl.empty())p.send(Op::navigate,0,0,0,0,p.resumeUrl);
            p.resumeUrl.clear();
        }
    }
    if(p.process&&!p.stopping){
        if((p.focused||p.editingAddress)&&!p.inputFocused())p.blur();
        if(placed&&!p.edges){
            const auto [width,height]=pageSize(panel->second.physics.colliders.front().size);
            if((width!=p.requestedW||height!=p.requestedH)&&p.send(Op::resize,width,height)){
                p.requestedW=width;p.requestedH=height;
            }
        }
    }
#endif
    if(placed)p.draw(panel->second);
}
}
