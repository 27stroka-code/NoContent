#include "Workspace.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <string_view>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace nc {
namespace {
bool terminalWindow(const WorkspaceWindow& w){return w.owner=="terminal"&&w.id=="files";}

#ifdef _WIN32
struct Clipboard {
    bool opened = OpenClipboard(GetActiveWindow()) != 0;
    ~Clipboard(){if(opened)CloseClipboard();}
};
bool copyToClipboard(const std::string& text){
    if(text.empty())return false;
    std::string crlf;
    for(char c:text){if(c=='\n'&&(crlf.empty()||crlf.back()!='\r'))crlf+='\r';crlf+=c;}
    const auto size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,crlf.c_str(),-1,nullptr,0);
    if(!size)return false;
    HGLOBAL memory=GlobalAlloc(GMEM_MOVEABLE,size*sizeof(wchar_t));
    if(!memory)return false;
    auto* wide=static_cast<wchar_t*>(GlobalLock(memory));
    if(!wide){GlobalFree(memory);return false;}
    const int written=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,crlf.c_str(),-1,wide,size);
    GlobalUnlock(memory);
    Clipboard clipboard;
    if(written&&clipboard.opened&&EmptyClipboard()&&SetClipboardData(CF_UNICODETEXT,memory))return true;
    GlobalFree(memory);
    return false;
}
std::string readClipboard(){
    Clipboard clipboard;
    if(!clipboard.opened)return {};
    auto memory=GetClipboardData(CF_UNICODETEXT);
    if(!memory)return {};
    const auto* wide=static_cast<const wchar_t*>(GlobalLock(memory));
    if(!wide)return {};
    const auto capacity=std::min(GlobalSize(memory)/sizeof(wchar_t),TextBuffer::limit*2+1);
    const auto* end=std::find(wide,wide+capacity,L'\0');
    std::string value;
    if(end!=wide+capacity&&end!=wide){
        const auto len=int(end-wide);
        const int bytes=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,wide,len,nullptr,0,nullptr,nullptr);
        if(bytes>0&&bytes<=TextBuffer::limit*2){
            std::string raw(bytes,'\0');
            if(WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,wide,len,raw.data(),bytes,nullptr,nullptr)){
                for(std::size_t i=0;i<raw.size();++i){
                    if(raw[i]=='\r'){value+='\n';if(i+1<raw.size()&&raw[i+1]=='\n')++i;}
                    else value+=raw[i];
                }
            }
        }
    }
    GlobalUnlock(memory);
    return value;
}
#endif
bool terminalDirective(WorkspaceWidget& w){
    const auto caret=w.editor.caret;
    if(caret!=w.editor.anchor)return false;
    const auto previous=caret? w.text.rfind('\n',caret-1):std::string::npos;
    const auto start=previous==std::string::npos?0:previous+1;
    auto end=w.text.find('\n',caret);
    if(end==std::string::npos)end=w.text.size();
    std::string_view line(w.text.data()+start,end-start);
    const auto first=line.find_first_not_of(" \t\r");
    if(first==std::string_view::npos||line.substr(first,line.find_last_not_of(" \t\r")-first+1)!="+entity")return false;
    w.editor.anchor=start+first;w.editor.caret=end;
    return w.editor.insert(w.text,"");
}
void seekMinimap(WorkspaceWindow& w,const WorkspaceWidget& map,double pointerY){
    for(auto& editor:w.widgets)if(editor.id==map.target&&editor.kind=="editor"&&editor.enabled){
        const auto lines=std::count(editor.text.begin(),editor.text.end(),'\n')+1;
        const auto visible=std::max(1.,std::floor((editor.rect.h-10)/editor.editor.lineHeight));
        const double t=std::clamp((pointerY-w.rect.y-32-map.rect.y)/map.rect.h,0.,1.);
        editor.editor.firstLine=std::size_t(std::round(t*std::max(0.,lines-visible)));
        break;
    }
}
enum Edge : unsigned { left=1, right=2, top=4, bottom=8 };
unsigned edgesAt(const WorkspaceWindow& window,double x,double y){
    if(window.maximized)return 0;
    const auto r=window.rect;
    const double lx=x-r.x,ly=y-r.y;
    unsigned edges=0;
    const double margin=terminalWindow(window)?4:6;
    if(lx<margin)edges|=left;
    else if(r.w-lx<=margin)edges|=right;
    if(ly<4)edges|=top;
    else if(r.h-ly<=6)edges|=bottom;
    if(r.w-lx<=14&&r.h-ly<=14)edges|=right|bottom;
    return edges;
}
bool number(double n){return std::isfinite(n)&&std::abs(n)<=100000;}
bool rectValid(WorkspaceRect r){return number(r.x)&&number(r.y)&&number(r.w)&&number(r.h);}
Position add(Position a,Position b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
Position sub(Position a,Position b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
Position mul(Position a,double b){return {a.x*b,a.y*b,a.z*b};}
Position cross(Position a,Position b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
Position rotated(std::array<double,4> q,Position v,bool inverse=false){Position u{q[1],q[2],q[3]};if(inverse)u=mul(u,-1);return add(v,mul(add(mul(cross(u,v),q[0]),cross(u,cross(u,v))),2));}
double length(Position a){return std::sqrt(a.x*a.x+a.y*a.y+a.z*a.z);}
Position limited(Position a,double n){double l=length(a);return l>n?mul(a,n/l):a;}
bool shortText(const std::string& s,std::size_t max){return s.size()<=max&&s.find('\0')==std::string::npos;}
std::string utf8(std::uint32_t c){
    std::string s;
    if(c<128)s+=char(c);else if(c<2048){s+=char(0xc0|(c>>6));s+=char(0x80|(c&63));}
    else if(c<65536){s+=char(0xe0|(c>>12));s+=char(0x80|((c>>6)&63));s+=char(0x80|(c&63));}
    else{s+=char(0xf0|(c>>18));s+=char(0x80|((c>>12)&63));s+=char(0x80|((c>>6)&63));s+=char(0x80|(c&63));}return s;
}
}
void Workspace::send(const std::string& owner,const char* event,EventData data){
    if(nativeEvent&&nativeEvent(owner,event,data))return;
    if(emit&&!owner.empty())emit({event,owner,{},std::move(data)});
}
void Workspace::windowEvent(const WorkspaceWindow& w,const char* phase){send(w.owner,"workspace:window",{{"window",w.id},{"phase",std::string(phase)},{"x",w.rect.x},{"y",w.rect.y},{"width",w.rect.w},{"height",w.rect.h}});}
const WorkspaceWindow* Workspace::window(const std::string& owner,const std::string& id)const{for(auto& w:windows_)if(w.owner==owner&&w.id==id)return &w;return nullptr;}
const WorkspaceWidget* Workspace::widget(const std::string& owner,const std::string& id,const std::string& field)const{if(auto* w=window(owner,id))for(auto& c:w->widgets)if(c.id==field)return &c;return nullptr;}
void Workspace::editorMetrics(const std::string& owner,const std::string& id,const std::string& field,double cell,double line){if(cell<3||line<8||cell>40||line>80)return;for(auto& w:windows_)if(w.owner==owner&&w.id==id)for(auto& c:w.widgets)if(c.id==field&&(std::abs(c.editor.cellWidth-cell)>.01||std::abs(c.editor.lineHeight-line)>.01)){c.editor.cellWidth=cell;c.editor.lineHeight=line;++revision_;}}
bool Workspace::inputFocused()const{if(active_&&nativeFocus&&!nativeFocus().empty())return true;if(active_)for(auto& w:windows_)if(w.open&&keyOf(w.owner,w.id)==focus_)for(auto& c:w.widgets)if(c.id==edit_&&c.enabled&&(c.kind=="input"||c.kind=="editor"))return true;return false;}
void Workspace::changed(WorkspaceWindow& w,WorkspaceWidget& c){EventData data{{"window",w.id},{"widget",c.id},{"phase",std::string("change")}};if(c.kind=="editor")data.emplace("length",double(c.text.size()));else data.emplace("text",c.text);send(w.owner,"workspace:widget",std::move(data));++revision_;}
void Workspace::viewport(double w,double h){
    if(!number(w)||!number(h)||w<160||h<120|| (width_==w&&height_==h))return;
    width_=w;
    height_=h;
    mx_=std::clamp(mx_,0.,width_);
    my_=std::clamp(my_,0.,height_);
    for(auto& window:windows_){
        if(!window.maximized)window.rect=window.normalRect;
        clampWindow(window);
        if(resizeEdges_&&keyOf(window.owner,window.id)==drag_){
            dragRect_=window.rect;
            dragX_=mx_;
            dragY_=my_;
        }
        windowEvent(window,"resize");
    }
    resizePending_=false;
    clampScroll();
    ++revision_;
}
void Workspace::clampWindow(WorkspaceWindow& w){
    if(w.maximized){
        const auto marginX=std::min(8.,std::max(0.,(width_-w.minWidth)*.5));
        const auto marginY=std::min(8.,std::max(0.,(height_-w.minHeight)*.5));
        w.rect={marginX,marginY,std::min(1600.,width_-marginX*2),std::min(1200.,height_-marginY*2)};
        return;
    }
    w.rect.w=std::clamp(w.rect.w,std::min(w.minWidth,width_),std::min(1600.,width_));w.rect.h=std::clamp(w.rect.h,std::min(w.minHeight,height_),std::min(1200.,height_));
    w.rect.x=std::clamp(w.rect.x,0.,width_-w.rect.w);w.rect.y=std::clamp(w.rect.y,0.,height_-w.rect.h);
}
void Workspace::toggleMaximize(WorkspaceWindow& w){
    w.maximized=!w.maximized;
    if(!w.maximized)w.rect=w.normalRect;
    clampWindow(w);
    windowEvent(w,"resize");
    ++revision_;
}
void Workspace::setActive(bool value){
    if(!value)screenResize_.edges=0;
    if(active_==value)return;active_=value;expanded_=false;lastTitle_.clear();cancelPointer();eHeld_=false;if(!value)drop();++revision_;
    std::set<std::string> owners;for(const auto& w:windows_)owners.insert(w.owner);for(const auto& t:tools_)owners.insert(t.owner);for(const auto& i:interactions_)owners.insert(i.first);
    for(const auto& owner:owners)send(owner,"workspace:mode",{{"active",value}});
}
WorkspaceRect Workspace::dockRect()const{const double h=std::min(height_-80,std::max(60.,double(tools_.size())*46+12));return {8,std::max(58.,(height_-h)*.5),56,h};}
WorkspaceRect Workspace::iconRect(std::size_t i)const{const auto dock=dockRect();return {dock.x+8,dock.y+6+double(i)*46-scroll_,40,40};}
void Workspace::clampScroll(){scroll_=std::clamp(scroll_,0.,std::max(0.,double(tools_.size())*46-(dockRect().h-12)));}
std::string Workspace::tooltip()const{
    if(!active_)return {};if(expanded_&&tools_.empty())return "No tools enabled in this session";if(handleRect().contains(mx_,my_))return "Mods";
    if(expanded_&&dockRect().contains(mx_,my_))for(std::size_t i=0;i<tools_.size();++i)if(iconRect(i).contains(mx_,my_))return tools_[i].spec.title;
    return {};
}
bool Workspace::putWindow(const std::string& owner,WorkspaceWindow w){
    if(!validId(w.id)||!shortText(w.title,160)||!rectValid(w.rect)||!number(w.minWidth)||!number(w.minHeight)||w.minWidth<160||w.minWidth>1600||w.minHeight<80||w.minHeight>1200)return false;
    for(auto& old:windows_)if(old.owner==owner&&old.id==w.id){old.title=w.title;old.normalRect=w.rect;if(!old.maximized)old.rect=w.rect;old.minWidth=w.minWidth;old.minHeight=w.minHeight;clampWindow(old);++revision_;return true;}
    if(windows_.size()>=64||std::count_if(windows_.begin(),windows_.end(),[&](auto& a){return a.owner==owner;})>=8)return false;
    w.owner=owner;w.open=false;w.maximized=false;w.normalRect=w.rect;w.widgets.clear();clampWindow(w);windows_.push_back(std::move(w));++revision_;return true;
}
void Workspace::focusWindow(const std::string& key){
    auto it=std::find_if(windows_.begin(),windows_.end(),[&](auto& w){return keyOf(w.owner,w.id)==key&&w.open;});if(it==windows_.end())return;
    auto w=std::move(*it);windows_.erase(it);windows_.push_back(std::move(w));focus_=key;edit_.clear();++revision_;windowEvent(windows_.back(),"focus");
}
bool Workspace::openWindow(const std::string& owner,const std::string& id,bool open){
    for(auto& w:windows_)if(w.owner==owner&&w.id==id){w.minimized=false;w.open=open;windowEvent(w,open?"open":"close");const auto key=keyOf(owner,id);if(open)focusWindow(key);else{if(focus_==key){focus_.clear();edit_.clear();}if(drag_==key)cancelPointer();}++revision_;return true;}return false;
}
bool Workspace::destroyWindow(const std::string& owner,const std::string& id){
    auto i=std::find_if(windows_.begin(),windows_.end(),[&](auto& w){return w.owner==owner&&w.id==id;});if(i==windows_.end())return false;
    if(focus_==keyOf(owner,id)){focus_.clear();edit_.clear();}if(drag_==keyOf(owner,id)||pressedWindow_==keyOf(owner,id))cancelPointer();windows_.erase(i);++revision_;return true;
}
bool Workspace::putWidget(const std::string& owner,const std::string& id,WorkspaceWidget widget){
    if(!validId(widget.id)||!shortText(widget.text,widget.kind=="editor"?TextBuffer::limit:512)||!validTextUtf8(widget.text,widget.kind=="editor")||!rectValid(widget.rect)||widget.rect.x<0||widget.rect.y<0||widget.rect.w<12||widget.rect.h<12||widget.rect.w>1600||widget.rect.h>1200||
       (widget.kind!="label"&&widget.kind!="button"&&widget.kind!="input"&&widget.kind!="editor"&&widget.kind!="panel"&&widget.kind!="splitter"&&widget.kind!="minimap")||
       (widget.tone!=""&&widget.tone!="accent"&&widget.tone!="quiet"&&widget.tone!="danger"&&
        widget.tone!="heading"&&widget.tone!="muted"&&widget.tone!="notice"))return false;
    std::size_t bytes=widget.text.size();for(auto& w:windows_)if(w.owner==owner)for(auto& c:w.widgets)if(!(w.id==id&&c.id==widget.id))bytes+=c.text.size();if(bytes>512*1024)return false;
    for(auto& w:windows_)if(w.owner==owner&&w.id==id){for(auto& old:w.widgets)if(old.id==widget.id){if(old.kind==widget.kind&&old.text==widget.text)widget.editor=std::move(old.editor);else widget.editor.reset(widget.text);old=std::move(widget);++revision_;return true;}if(w.widgets.size()>=160)return false;widget.editor.reset(widget.text);w.widgets.push_back(std::move(widget));++revision_;return true;}return false;
}
bool Workspace::removeWidget(const std::string& owner,const std::string& window,const std::string& id){
    for(auto& w:windows_)if(w.owner==owner&&w.id==window){auto n=w.widgets.size();w.widgets.erase(std::remove_if(w.widgets.begin(),w.widgets.end(),[&](auto& a){return a.id==id;}),w.widgets.end());if(n==w.widgets.size())return false;if(edit_==id&&focus_==keyOf(owner,window))edit_.clear();++revision_;return true;}return false;
}
bool Workspace::putTool(const std::string& owner,WorkspaceTool tool){
    if(!validId(tool.id)||tool.title.empty()||!shortText(tool.title,160)||tool.icon.empty()||!shortText(tool.icon,240)||(!tool.window.empty()&&!validId(tool.window))||(!tool.interaction.empty()&&!validId(tool.interaction)))return false;
    for(auto& t:tools_)if(t.owner==owner&&t.spec.id==tool.id){t.spec=std::move(tool);++revision_;return true;}
    if(tools_.size()>=256||std::count_if(tools_.begin(),tools_.end(),[&](auto& t){return t.owner==owner;})>=16)return false;
    tools_.push_back({owner,std::move(tool)});++revision_;return true;
}
bool Workspace::removeTool(const std::string& owner,const std::string& id){auto n=tools_.size();tools_.erase(std::remove_if(tools_.begin(),tools_.end(),[&](auto& t){return t.owner==owner&&t.spec.id==id;}),tools_.end());clampScroll();++revision_;return n!=tools_.size();}
bool Workspace::registerInteraction(const std::string& owner,const std::string& id){if(!validId(id)||interactions_.size()>=64)return false;auto& set=interactions_[owner];if(set.size()>=16&&!set.count(id))return false;set.insert(id);return true;}
bool Workspace::activateInteraction(const std::string& owner,const std::string& id){if(!id.empty()&&!interactions_[owner].count(id))return false;drop();interactionOwner_=id.empty()?"":owner;interactionId_=id;return true;}
AimHit Workspace::cursorHit(){if(!active_||!cursorRay||!raycast||pointerOverUI())return {};auto ray=cursorRay(mx_,my_);return raycast(ray.origin,ray.direction,12,0);}
bool Workspace::select(const std::string& owner,EntityId id){
    if(!active_)return false;if(id&&(!world_.get(id)||cursorHit().entity!=id))return false;
    selected_=id;send(owner,"workspace:selection",{{"entity",id}});++revision_;return true;
}
WorkspaceWindow* Workspace::topWindow(double x,double y){for(auto i=windows_.rbegin();i!=windows_.rend();++i)if(i->open&&!i->minimized&&(terminalScreenInput_?terminalWindow(*i):(!terminalWindow(*i)||!terminalScreen_))&&i->rect.contains(x,y))return &*i;return nullptr;}
bool Workspace::pointerOverUI()const{
    if(!active_)return false;if(handleRect().contains(mx_,my_)||(expanded_&&dockRect().contains(mx_,my_)))return true;
    for(auto& w:windows_)if(w.open&&!w.minimized&&(!terminalWindow(w)||!terminalScreen_||terminalScreenInput_)&&w.rect.contains(mx_,my_))return true;return false;
}
void Workspace::addCarryMouseDelta(double dx,double dy) {
    if (!carryControlsActive()||!std::isfinite(dx)||!std::isfinite(dy)) return;
    carryDx_=std::clamp(carryDx_+dx,-256.,256.);
    carryDy_=std::clamp(carryDy_+dy,-256.,256.);
}
std::pair<double,double> Workspace::carryLook(double dt) {
    const double dx=std::exchange(carryDx_,0.),dy=std::exchange(carryDy_,0.);
    if (!carryControlsActive()||!std::isfinite(dt)||dt<=0) {
        carryBoostX_=carryBoostY_=0;
        return {};
    }
    const double band=std::clamp(std::min(width_,height_)*.075,18.,54.);
    const auto edge=[band](double coordinate,double size) {
        const double low=std::clamp(1-coordinate/band,0.,1.);
        const double high=std::clamp(1-(size-coordinate)/band,0.,1.);
        return high*high-low*low;
    };
    const double blend=1-std::exp(-dt/.085);
    const auto turn=[dt,blend](double atEdge,double mouseDelta,double& boost) {
        if (atEdge==0) { boost=0; return 0.; }
        const double rate=mouseDelta*(atEdge>0?1:-1)/dt;
        // Physical motion adds to the normal edge turn. A still mouse returns
        // smoothly to that base rate while the cursor stays at the edge.
        const double extra=std::clamp(rate/1000.,0.,1.25);
        if (rate<0) boost=0;
        boost+=(extra-boost)*blend;
        return atEdge*(1+boost);
    };
    return {turn(edge(mx_,width_),dx,carryBoostX_),turn(edge(my_,height_),dy,carryBoostY_)};
}

bool Workspace::toggleTerminalScreen(){
    if(terminalScreen_){
        if(held_==terminalScreen_)drop();
        world_.remove(terminalScreen_,"terminal");
        terminalScreen_=0;
        terminalScreenInput_=false;
        ++revision_;
        return true;
    }
    if(!cursorRay||!raycast)return false;
    const auto ray=cursorRay(width_*.5,height_*.5);
    const double yaw=std::atan2(-ray.direction.x,-ray.direction.z);
    const Position forward{-std::sin(yaw),0,-std::cos(yaw)};
    const auto obstacle=raycast(ray.origin,forward,2.3,0);
    if(obstacle.hit&&obstacle.distance<2.3)return false;
    const auto body=world_.spawn({"terminal.physical_screen",add(ray.origin,mul(forward,2.)), "terminal"});
    if(!body)return false;
    terminalScreen_=body.id;
    world_.setRotation(body.id,{std::cos(yaw*.5),0,std::sin(yaw*.5),0},"terminal");
    ++revision_;
    return true;
}

void Workspace::finishScreenResize(double x,double y){
    auto drag=std::exchange(screenResize_,{});
    if(!drag.edges||!terminalScreen_||!cursorRay)return;
    auto ray=cursorRay(x,y);
    const auto dot=[](Position a,Position b){return a.x*b.x+a.y*b.y+a.z*b.z;};
    const double facing=dot(ray.direction,drag.normal);
    if(facing>=-.01)return;
    const double distance=(dot(sub(drag.center,ray.origin),drag.normal)+drag.size.z*.5)/facing;
    if(distance<=0||distance>12)return;
    const auto local=sub(add(ray.origin,mul(ray.direction,distance)),drag.center);
    for(auto& w:windows_)if(terminalWindow(w)){
        const int horizontal=drag.edges&right?1:drag.edges&left?-1:0;
        const int vertical=drag.edges&top?1:drag.edges&bottom?-1:0;
        const auto dx=horizontal?(dot(local,drag.right)-drag.x)*horizontal:0.;
        const auto dy=vertical?(dot(local,drag.up)-drag.y)*vertical:0.;
        const double width=std::clamp(w.rect.w+dx*460.,w.minWidth,1450.);
        const double height=std::clamp(w.rect.h+dy*460.,w.minHeight,1050.);
        const Position size{drag.size.x+(width-w.rect.w)/460.,
                            drag.size.y+(height-w.rect.h)/460.,drag.size.z};
        const auto center=add(drag.center,add(mul(drag.right,horizontal*(size.x-drag.size.x)*.5),
                                             mul(drag.up,vertical*(size.y-drag.size.y)*.5)));
        if(world_.resizeOwnedBox(terminalScreen_,size,center,"terminal")){
            w.rect.w=w.normalRect.w=width;
            w.rect.h=w.normalRect.h=height;
            windowEvent(w,"resize");
            ++revision_;
        }
        return;
    }
}

void Workspace::move(double x,double y){
    if(!number(x)||!number(y))return;mx_=std::clamp(x,0.,width_);my_=std::clamp(y,0.,height_);if(!active_)return;
    rawMouseX_=mx_;rawMouseY_=my_;
    terminalScreenInput_=false;
    if(screenResize_.edges)return;
    if(terminalScreen_&&!world_.get(terminalScreen_))terminalScreen_=0;
    if(terminalScreen_&&!eHeld_&&!held_&&!expanded_&&cursorRay&&raycast&&!pointerOverUI()){
        const auto ray=cursorRay(mx_,my_);
        const auto hit=raycast(ray.origin,ray.direction,12,0);
        if(hit.entity==terminalScreen_){
            const auto body=world_.get(terminalScreen_);
            const auto& q=body->rotation;
            const Position normal{2*(q[1]*q[3]+q[0]*q[2]),2*(q[2]*q[3]-q[0]*q[1]),1-2*(q[1]*q[1]+q[2]*q[2])};
            const Position right{1-2*(q[2]*q[2]+q[3]*q[3]),2*(q[1]*q[2]+q[0]*q[3]),2*(q[1]*q[3]-q[0]*q[2])};
            const Position up{2*(q[1]*q[2]-q[0]*q[3]),1-2*(q[1]*q[1]+q[3]*q[3]),2*(q[2]*q[3]+q[0]*q[1])};
            const auto dot=[](Position a,Position b){return a.x*b.x+a.y*b.y+a.z*b.z;};
            if(dot(ray.direction,normal)<-.01){
                const auto local=sub(hit.position,body->position);
                if(const auto* window=this->window("terminal","files");window&&window->open){
                    terminalScreenInput_=true;
                    const auto size=body->physics.colliders.front().size;
                    mx_=window->rect.x+std::clamp(.5+dot(local,right)/size.x,0.,.9999)*window->rect.w;
                    my_=window->rect.y+std::clamp(.5-dot(local,up)/size.y,0.,.9999)*window->rect.h;
                    screenResize_={0,body->position,size,right,up,normal,dot(local,right),dot(local,up)};
                }
            }
        }
    }
    ++revision_; // visual hover, tooltip and cursor selection only; no GPU reconstruction
    if(!drag_.empty())for(auto& w:windows_)if(keyOf(w.owner,w.id)==drag_){
        if(resizeEdges_){
            const double dx=mx_-dragX_,dy=my_-dragY_;
            const auto r=dragRect_;
            const auto minW=std::min(w.minWidth,width_),minH=std::min(w.minHeight,height_);
            if(resizeEdges_&left){
                const double edge=r.x+r.w;
                w.rect.x=std::clamp(r.x+dx,std::max(0.,edge-1600),std::max(0.,edge-minW));
                w.rect.w=edge-w.rect.x;
            }
            if(resizeEdges_&right)w.rect.w=std::clamp(r.w+dx,minW,std::min(1600.,width_-r.x));
            if(resizeEdges_&top){
                const double edge=r.y+r.h;
                w.rect.y=std::clamp(r.y+dy,std::max(0.,edge-1200),std::max(0.,edge-minH));
                w.rect.h=edge-w.rect.y;
            }
            if(resizeEdges_&bottom)w.rect.h=std::clamp(r.h+dy,minH,std::min(1200.,height_-r.y));
            resizePending_=true;
        }else{w.rect.x=mx_-dragX_;w.rect.y=my_-dragY_;}
        clampWindow(w);
        w.normalRect.x=w.rect.x;
        w.normalRect.y=w.rect.y;
        if(resizeEdges_&(left|right))w.normalRect.w=w.rect.w;
        if(resizeEdges_&(top|bottom))w.normalRect.h=w.rect.h;
        return;
    }
    if(!pressedWindow_.empty()&&!pressedWidget_.empty())for(auto& w:windows_)if(keyOf(w.owner,w.id)==pressedWindow_)for(auto& c:w.widgets)if(c.id==pressedWidget_){
        if(c.kind=="editor"){c.editor.click(c.text,mx_-w.rect.x-c.rect.x-8,my_-w.rect.y-32-c.rect.y-5,true);c.editor.reveal(c.text,c.rect.w,c.rect.h);}
        if(c.kind=="minimap")seekMinimap(w,c,my_);
    }
    pendingMove_=true;
}
void Workspace::flushPointer(){
    if(resizePending_){
        resizePending_=false;
        for(const auto& w:windows_)if(keyOf(w.owner,w.id)==drag_)windowEvent(w,"resize");
    }
    if(!pendingMove_)return;pendingMove_=false;if(!active_||!drag_.empty())return;
    if(nativeWorldPointer&&nativeWorldPointer(WorkspaceWorldPointer::move,0,0,0))return;
    if(!pressedWindow_.empty())for(auto& w:windows_)if(w.open&&keyOf(w.owner,w.id)==pressedWindow_){send(w.owner,"workspace:pointer",{{"window",w.id},{"phase",std::string("move")},{"x",mx_-w.rect.x},{"y",my_-w.rect.y-32}});return;}
    if(handleRect().contains(mx_,my_)||(expanded_&&dockRect().contains(mx_,my_)))return;
    if(auto* w=topWindow(mx_,my_))send(w->owner,"workspace:pointer",{{"window",w->id},{"phase",std::string("move")},{"x",mx_-w->rect.x},{"y",my_-w->rect.y-32}});
}
void Workspace::button(int button,bool down){
    if(!active_)return;
    if(!down&&button==0&&screenResize_.edges){finishScreenResize(rawMouseX_,rawMouseY_);return;}
    flushPointer();
    if(!down){
        if(pressedWindow_.empty() && drag_.empty() && nativeWorldPointer &&
           nativeWorldPointer(WorkspaceWorldPointer::up,button,0,0))return;
        const auto window=pressedWindow_,widget=pressedWidget_;pressedWindow_.clear();pressedWidget_.clear();
        if(button==0&&!drag_.empty()){
            if(!resizeEdges_)for(const auto& w:windows_)if(keyOf(w.owner,w.id)==drag_)windowEvent(w,"move");
            drag_.clear();resizeEdges_=0;
        }
        ++revision_;
        for(auto& w:windows_)if(w.open&&keyOf(w.owner,w.id)==window){send(w.owner,"workspace:pointer",{{"window",w.id},{"phase",std::string("up")},{"button",double(button)},{"x",mx_-w.rect.x},{"y",my_-w.rect.y-32}});
            if(!widget.empty()&&w.rect.contains(mx_,my_))for(auto& c:w.widgets)if(c.id==widget&&c.kind=="button"&&c.enabled&&WorkspaceRect{w.rect.x+c.rect.x,w.rect.y+32+c.rect.y,c.rect.w,c.rect.h}.contains(mx_,my_))send(w.owner,"workspace:widget",{{"window",w.id},{"widget",c.id},{"phase",std::string("click")}});break;}return;
    }
    if(!terminalScreenInput_&&handleRect().contains(mx_,my_)){if(button==0){expanded_=!expanded_;++revision_;}return;}
    if(expanded_&&dockRect().contains(mx_,my_)){
        if(button==0)for(std::size_t i=0;i<tools_.size();++i)if(iconRect(i).contains(mx_,my_)){
            const auto tool=tools_[i];
            if(const auto* win=window(tool.owner,tool.spec.window);win&&win->minimized){
                openWindow(tool.owner,tool.spec.window,true);
                expanded_=false;++revision_;return;
            }
            if(terminalScreen_&&tool.owner=="terminal"&&tool.spec.window=="files")toggleTerminalScreen();if(!tool.spec.window.empty())openWindow(tool.owner,tool.spec.window,true);if(!tool.spec.interaction.empty())activateInteraction(tool.owner,tool.spec.interaction);
            send(tool.owner,"workspace:tool",{{"tool",tool.spec.id}});expanded_=false;++revision_;break;}return;
    }
    if(expanded_){
        expanded_=false;++revision_;
        if(!pointerOverUI()&&!held_&&(!eHeld_||button!=0)&&nativeWorldPointer)
            nativeWorldPointer(WorkspaceWorldPointer::down,button,0,0);
    }
    else if(auto* w=topWindow(mx_,my_)){
        if(nativeWorldPointer)nativeWorldPointer(WorkspaceWorldPointer::cancel,0,0,0);
        const auto key=keyOf(w->owner,w->id);focusWindow(key);w=&windows_.back();
        if(button==0){
            const double localX=mx_-w->rect.x,localY=my_-w->rect.y;
            const bool terminal=terminalWindow(*w);
            const double header=terminal?21.031361:titleHeight;
            const auto resize=edgesAt(*w,mx_,my_);
            if(terminalScreenInput_&&terminal&&resize){
                screenResize_.edges=resize;
                return;
            }
            if(terminalScreenInput_&&terminal&&localY<header){
                if(localX>=w->rect.w-32)toggleTerminalScreen();
                return;
            }
            if(!terminalScreenInput_&&localY>=4&&localY<header&&(!terminal||!resize)){
                if(localX>=w->rect.w-32){lastTitle_.clear();openWindow(w->owner,w->id,false);return;}
                if(localX>=w->rect.w-(terminal?59.064:64)){lastTitle_.clear();toggleMaximize(*w);return;}
                if(!terminal && localX>=w->rect.w-96 && std::any_of(tools_.begin(),tools_.end(),
                    [&](const auto& t){return t.owner==w->owner&&t.spec.window==w->id;})){
                    lastTitle_.clear();cancelPointer();focus_.clear();edit_.clear();
                    w->minimized=true;expanded_=true;++revision_;return;
                }
            }
            if(const auto edges=terminalScreenInput_?0:resize){
                lastTitle_.clear();drag_=key;resizeEdges_=edges;dragRect_=w->rect;dragX_=mx_;dragY_=my_;return;
            }
            if(localY<header){
                const double now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
                if(lastTitle_==key&&now-lastTitleAt_<=.32&&std::hypot(mx_-lastTitleX_,my_-lastTitleY_)<=5){
                    lastTitle_.clear();toggleMaximize(*w);return;
                }
                lastTitle_=key;lastTitleAt_=now;lastTitleX_=mx_;lastTitleY_=my_;
                if(!w->maximized){drag_=key;dragX_=localX;dragY_=localY;}
                return;
            }
            lastTitle_.clear();
        }
        pressedWindow_=key;
        if(button==0)for(auto it=w->widgets.rbegin();it!=w->widgets.rend();++it)if(WorkspaceRect{w->rect.x+it->rect.x,w->rect.y+32+it->rect.y,it->rect.w,it->rect.h}.contains(mx_,my_)&&it->kind!="label"&&it->kind!="panel"){
            if(!it->enabled)break;pressedWidget_=it->id;if(it->kind=="minimap")seekMinimap(*w,*it,my_);if(it->kind=="input"||it->kind=="editor"){edit_=it->id;if(it->kind=="editor")it->editor.click(it->text,mx_-w->rect.x-it->rect.x-8,my_-w->rect.y-32-it->rect.y-5);}break;}
        send(w->owner,"workspace:pointer",{{"window",w->id},{"phase",std::string("down")},{"button",double(button)},{"x",mx_-w->rect.x},{"y",my_-w->rect.y-32}});return;
    }else{
        focus_.clear();edit_.clear();++revision_;
        if(!held_&&(!eHeld_||button!=0)&&nativeWorldPointer&&
           nativeWorldPointer(WorkspaceWorldPointer::down,button,0,0))return;
        if(button==1){drop();return;}
        if(button!=0)return;
        if(held_){if(!eHeld_)drop();return;}
        auto hit=cursorHit();selected_=hit.entity;
        if(eHeld_){if(nativeWorldPointer)nativeWorldPointer(WorkspaceWorldPointer::cancel,0,0,0);beginHold(hit);return;}
        if(hit.entity&&worldClick&&worldClick(hit.entity))return;
        if(!interactionOwner_.empty())send(interactionOwner_,"workspace:cursor",{{"interaction",interactionId_},{"entity",hit.entity},{"hit",hit.hit},{"x",hit.position.x},{"y",hit.position.y},{"z",hit.position.z},{"button",double(button)}});
    }
}
void Workspace::scroll(double x,double y){
    if(!active_||!number(x)||!number(y))return;
    if(!terminalScreenInput_&&handleRect().contains(mx_,my_))return;
    if(expanded_&&dockRect().contains(mx_,my_)){scroll_-=std::clamp(y,-8.,8.)*46;clampScroll();++revision_;return;}
    if(auto* w=topWindow(mx_,my_)){for(auto& c:w->widgets)if(c.kind=="editor"&&WorkspaceRect{w->rect.x+c.rect.x,w->rect.y+32+c.rect.y,c.rect.w,c.rect.h}.contains(mx_,my_)){c.editor.scroll(c.text,x,y,c.rect.w,c.rect.h);++revision_;return;}send(w->owner,"workspace:pointer",{{"window",w->id},{"phase",std::string("scroll")},{"scroll_x",x},{"scroll_y",y},{"x",mx_-w->rect.x},{"y",my_-w->rect.y-32}});return;}
    if(held_)holdDistance_=std::clamp(holdDistance_+y*.35,1.,8.);
    else if(nativeWorldPointer)nativeWorldPointer(WorkspaceWorldPointer::scroll,0,x,y);
}
void Workspace::key(int key,bool down,int modifiers){
    if(!active_)return;
    if(down&&key==77&&(modifiers&6)==6){motion_=!motion_;++revision_;return;}
    if(key==69){eHeld_=down&&!inputFocused();if(eHeld_&&terminalScreenInput_){terminalScreenInput_=false;mx_=rawMouseX_;my_=rawMouseY_;}}
    if(nativeFocus){
        const auto owner=nativeFocus();
        if(!owner.empty()){
            send(owner,"workspace:key",{{"key",double(key)},{"down",down},{"modifiers",double(modifiers)}});
            return;
        }
    }
    if(down&&key==69&&!inputFocused()&&!pointerOverUI()){
        if(nativeWorldPointer&&nativeWorldPointer(WorkspaceWorldPointer::pickup,0,0,0))return;
        if(!interactionOwner_.empty())send(interactionOwner_,"workspace:key",{{"window",std::string()},{"key",69.},{"down",true}});
        return;
    }
    if(down&&key==256){if(expanded_){expanded_=false;++revision_;return;}if(!edit_.empty()){edit_.clear();++revision_;return;}if(held_){drop();return;}if(terminalScreen_&&focus_==keyOf("terminal","files")){toggleTerminalScreen();return;}if(!focus_.empty()){for(const auto& w:windows_)if(keyOf(w.owner,w.id)==focus_){openWindow(w.owner,w.id,false);return;}}}
    for(auto& w:windows_)if(w.open&&keyOf(w.owner,w.id)==focus_){
        bool editor=false;
        for(auto& c:w.widgets)if(c.kind=="editor"&&c.enabled&&c.id==edit_){
            editor=true;
            if(!down)continue;
            const bool terminal=terminalWindow(w)&&c.id=="source";
#ifdef _WIN32
            if(terminal&&(modifiers&2)&&(key==67||key==86||key==88)){
                bool updated=false;
                if(key==86){
                    const auto pasted=readClipboard();
                    if(!pasted.empty())updated=c.editor.insert(c.text,pasted);
                }else if(copyToClipboard(c.editor.selection(c.text))&&key==88){
                    updated=c.editor.insert(c.text,"");
                }
                if(updated){c.editor.reveal(c.text,c.rect.w,c.rect.h);changed(w,c);++revision_;}
                return;
            }
#endif
            const bool directive=terminal&&key==257&&terminalDirective(c);
            if(directive||c.editor.key(c.text,key,modifiers))changed(w,c);
            c.editor.reveal(c.text,c.rect.w,c.rect.h);++revision_;
            if(directive){
                send(w.owner,"workspace:widget",{{"window",w.id},{"widget",c.id},{"phase",std::string(toggleTerminalScreen()?"entity_changed":"entity_unavailable")}});
                return;
            }
        }
        if(down&&key==258&&!editor){std::vector<std::string> fields;for(auto& c:w.widgets)if(c.kind=="input"&&c.enabled)fields.push_back(c.id);if(!fields.empty()){auto it=std::find(fields.begin(),fields.end(),edit_);edit_=it==fields.end()||++it==fields.end()?fields.front():*it;++revision_;}}
        if(down&&key==259)for(auto& c:w.widgets)if(c.kind=="input"&&c.enabled&&c.id==edit_&&!c.text.empty()){std::size_t p=c.text.size()-1;while(p&&(static_cast<unsigned char>(c.text[p])&0xc0)==0x80)--p;c.text.resize(p);changed(w,c);}
        send(w.owner,"workspace:key",{{"window",w.id},{"key",double(key)},{"down",down},{"modifiers",double(modifiers)}});return;
    }
}
void Workspace::text(std::uint32_t codepoint){
    if(!active_||codepoint<32||codepoint==127||codepoint>0x10ffff||(codepoint>=0xd800&&codepoint<=0xdfff))return;
    const auto s=utf8(codepoint);
    if(nativeFocus){
        const auto owner=nativeFocus();
        if(!owner.empty()){send(owner,"workspace:text",{{"text",s}});return;}
    }
    for(auto& w:windows_)if(w.open&&keyOf(w.owner,w.id)==focus_){for(auto& c:w.widgets)if(c.enabled&&c.id==edit_){
        if(c.kind=="input"&&c.text.size()+s.size()<=512){c.text+=s;changed(w,c);}
        else if(c.kind=="editor"&&c.editor.insert(c.text,s)){c.editor.reveal(c.text,c.rect.w,c.rect.h);changed(w,c);}
    }
        send(w.owner,"workspace:text",{{"window",w.id},{"text",s}});return;}
}
void Workspace::cancelPointer(){drag_.clear();pressedWindow_.clear();pressedWidget_.clear();pendingMove_=false;resizePending_=false;resizeEdges_=0;
    if(nativeWorldPointer)nativeWorldPointer(WorkspaceWorldPointer::cancel,0,0,0);
}
bool Workspace::beginHold(const AimHit& hit){
    if(!hit.hit||!hit.entity||!cursorRay||hit.distance>8||hit.distance<.2)return false;
    auto e=world_.get(hit.entity);if(!e||!e->physics.isDynamic()||e->physics.mass>200)return false;
    if(world_.wake(hit.entity)!=EntityError::none)return false;
    held_=hit.entity;holdDistance_=std::clamp(hit.distance,1.,8.);holdOffset_=rotated(e->rotation,sub(hit.position,e->position),true);++revision_;return true;
}
bool Workspace::grab(EntityId id){auto hit=cursorHit();return hit.entity==id&&beginHold(hit);}
bool Workspace::grabNearbyOwned(const std::string& owner,EntityId id){
    if(!active_||held_||inputFocused()||pointerOverUI()||!cursorRay||!raycast)return false;
    const auto entity=world_.get(id);
    if(!entity||entity->owner!=owner||!entity->physics.isDynamic()||entity->physics.colliders.empty())return false;
    if(grab(id))return true;
    const auto& parts=entity->physics.colliders;
    const auto largest=std::max_element(parts.begin(),parts.end(),[](const ColliderPart& a,const ColliderPart& b){
        return colliderVolume(a)<colliderVolume(b);
    });
    const auto target=add(entity->position,rotated(entity->rotation,largest->offset,false));
    const auto ray=cursorRay(mx_,my_);
    const auto delta=sub(target,ray.origin);
    const double distance=length(delta);
    if(!std::isfinite(distance)||distance<.2||distance>8)return false;
    const auto direction=mul(delta,1./distance);
    const double alignment=direction.x*ray.direction.x+direction.y*ray.direction.y+direction.z*ray.direction.z;
    // A new prop may be thinner than the world region the cursor first hit.
    if(alignment<.72||raycast(ray.origin,direction,distance-.06,id).hit)return false;
    return beginHold({true,id,target,distance,{}});
}

void Workspace::drop(){if(!held_)return;held_=0;holdDistance_=0;carryDx_=carryDy_=carryBoostX_=carryBoostY_=0;++revision_;}
void Workspace::fixedUpdate(double dt){
    if(!held_)return;auto e=world_.get(held_);if(!active_||!e||!e->physics.isDynamic()||!cursorRay||!number(dt)||dt<=0){drop();return;}
    const auto ray=cursorRay(mx_,my_);auto d=ray.direction;double n=length(d);if(n<.9||!std::isfinite(n)){drop();return;}d=mul(d,1/n);
    if(length(sub(e->position,ray.origin))>14){drop();return;}
    double distance=holdDistance_;
    if(raycast){const auto obstruction=raycast(ray.origin,d,distance,held_);if(obstruction.hit)distance=std::max(.5,obstruction.distance-.35);}
    const auto target=sub(add(ray.origin,mul(d,distance)),rotated(e->rotation,holdOffset_));
    // Critically damped spring, mass-scaled but acceleration AND absolute force
    // capped. No teleport, velocity assignment, gravity/shape/motion changes.
    auto acceleration=sub(mul(sub(target,e->position),100),mul(e->velocity,20));acceleration.y+=9.81*e->physics.gravity;
    const auto force=limited(mul(limited(acceleration,45),e->physics.mass),3000);
    if(world_.applyImpulse(held_,mul(force,std::min(dt,1./30)))!=EntityError::none)drop();
}
void Workspace::removed(EntityId id){if(held_==id)drop();if(selected_==id){selected_=0;++revision_;}}
void Workspace::cleanup(const std::string& owner){
    auto held=world_.get(held_);if(held&&held->owner==owner)drop();
    windows_.erase(std::remove_if(windows_.begin(),windows_.end(),[&](auto& w){return w.owner==owner;}),windows_.end());
    tools_.erase(std::remove_if(tools_.begin(),tools_.end(),[&](auto& t){return t.owner==owner;}),tools_.end());
    interactions_.erase(owner);if(interactionOwner_==owner){interactionOwner_.clear();interactionId_.clear();drop();}
    if(focus_.rfind(owner+":",0)==0){focus_.clear();edit_.clear();}if(drag_.rfind(owner+":",0)==0||pressedWindow_.rfind(owner+":",0)==0)cancelPointer();clampScroll();++revision_;
}
}
