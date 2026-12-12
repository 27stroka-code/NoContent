#pragma once
#include <utility>
#include "EventHub.h"
#include "GameplayHost.h"
#include "server/World.h"
#include "TextBuffer.h"
#include <functional>

namespace nc {
struct WorkspaceRect {
    double x=0,y=0,w=0,h=0;
    bool contains(double px,double py)const{return px>=x&&py>=y&&px<x+w&&py<y+h;}
};
struct WorkspaceTool {std::string id,title,icon,window,interaction;};
struct WorkspaceWidget {std::string id,kind="label",text;WorkspaceRect rect{12,12,200,28};TextBuffer editor;bool selected=false,enabled=true;std::string tone;
    // Optional appearance supplied by the window's mod.
    int background=-1,foreground=-1;
    double opacity=1,radius=7,fontSize=0,textX=8,textY=5;
    bool uiFont=false;
    std::string target;
};
struct WorkspaceWindow {
    std::string owner,id,title;
    WorkspaceRect rect{80,60,360,240};
    double minWidth=160,minHeight=80;
    bool open=false;
    std::vector<WorkspaceWidget> widgets;
    bool maximized=false;
    WorkspaceRect normalRect;
    bool minimized=false;
};
struct WorkspaceToolEntry {std::string owner;WorkspaceTool spec;};
struct CursorRay {Position origin,direction;};
enum class WorkspaceWorldPointer {move,down,up,scroll,cancel,pickup};

// Client window/input state. World mutations are validated by World; it never owns
// renderer handles, Lua references, Jolt bodies or mod-specific applications.
class Workspace {
public:
    explicit Workspace(World& world):world_(world){}
    std::function<void(LuaEvent)> emit;
    std::function<bool(const std::string&,const std::string&,const EventData&)> nativeEvent;
    std::function<std::string()> nativeFocus;
    std::function<bool(WorkspaceWorldPointer,int,double,double)> nativeWorldPointer;
    EntityId terminalScreen() const{return terminalScreen_;}
    std::function<CursorRay(double,double)> cursorRay;
    std::function<AimHit(Position,Position,double,EntityId)> raycast;
    void viewport(double width,double height);
    void setActive(bool active);
    bool active()const{return active_;}
    bool expanded()const{return expanded_;}
    double width()const{return width_;} double height()const{return height_;}
    double mouseX()const{return mx_;} double mouseY()const{return my_;}
    std::uint64_t revision()const{return revision_;}
    const auto& windows()const{return windows_;}
    const auto& tools()const{return tools_;}
    const std::string& focus()const{return focus_;}
    const std::string& edit()const{return edit_;}
    bool inputFocused()const;
    bool pressed(const WorkspaceWindow& w,const WorkspaceWidget& c)const{
        return pressedWindow_==keyOf(w.owner,w.id)&&pressedWidget_==c.id;
    }
    bool motional()const{return motion_;}
    static constexpr double titleHeight=32;
    const WorkspaceWidget* widget(const std::string& owner,const std::string& window,const std::string& id)const;
    const WorkspaceWindow* window(const std::string& owner,const std::string& id)const;
    void editorMetrics(const std::string& owner,const std::string& window,const std::string& id,double cell,double line);
    WorkspaceRect handleRect()const{return {6,10,32,36};}
    WorkspaceRect dockRect()const;
    WorkspaceRect iconRect(std::size_t index)const;
    std::string tooltip()const;
    bool pointerOverUI()const;
    bool putWindow(const std::string& owner,WorkspaceWindow spec);
    bool openWindow(const std::string& owner,const std::string& id,bool open);
    bool destroyWindow(const std::string& owner,const std::string& id);
    bool putWidget(const std::string& owner,const std::string& window,WorkspaceWidget widget);
    bool removeWidget(const std::string& owner,const std::string& window,const std::string& id);
    bool putTool(const std::string& owner,WorkspaceTool tool);
    bool removeTool(const std::string& owner,const std::string& id);
    bool registerInteraction(const std::string& owner,const std::string& id);
    bool activateInteraction(const std::string& owner,const std::string& id);
    bool select(const std::string& owner,EntityId id);
    EntityId selected()const{return selected_;} EntityId held()const{return held_;}
    bool carryControlsActive() const { return active_ && held_ && !inputFocused(); }
    void addCarryMouseDelta(double dx,double dy);
    std::pair<double,double> carryLook(double dt);
    AimHit cursorHit();
    void move(double x,double y);
    void flushPointer();
    std::function<bool(EntityId)> worldClick;
    void button(int button,bool down); // 0=left, 1=right, 2=middle
    void scroll(double x,double y);
    void key(int key,bool down,int modifiers=0);
    void text(std::uint32_t codepoint);
    void cancelPointer();
    void drop();
    bool grab(EntityId id);
    bool grabNearbyOwned(const std::string& owner,EntityId id);
    void fixedUpdate(double dt);
    void removed(EntityId id);
    void cleanup(const std::string& owner);
    static std::string keyOf(const std::string& owner,const std::string& id){return owner+":"+id;}
private:
    void send(const std::string& owner,const char* event,EventData data={});
    void windowEvent(const WorkspaceWindow& window,const char* phase);
    void focusWindow(const std::string& key);
    void changed(WorkspaceWindow& window,WorkspaceWidget& widget);
    WorkspaceWindow* topWindow(double x,double y);
    void clampWindow(WorkspaceWindow& window);
    void toggleMaximize(WorkspaceWindow& window);
    void clampScroll();
    bool beginHold(const AimHit& hit);
    bool toggleTerminalScreen();
    struct ScreenResize {
        unsigned edges=0;
        Position center,size,right,up,normal;
        double x=0,y=0;
    } screenResize_;
    void finishScreenResize(double x,double y);
    EntityId terminalScreen_=0;
    bool terminalScreenInput_=false;
    double rawMouseX_=0,rawMouseY_=0;
    World& world_;
    bool active_=false,expanded_=false,eHeld_=false,pendingMove_=false,resizePending_=false,motion_=true;
    double width_=960,height_=540,mx_=480,my_=270,scroll_=0,dragX_=0,dragY_=0,holdDistance_=0;
    double carryDx_=0,carryDy_=0,carryBoostX_=0,carryBoostY_=0;
    std::uint64_t revision_=1;
    unsigned resizeEdges_=0;
    WorkspaceRect dragRect_;
    std::string lastTitle_;
    double lastTitleAt_=-1,lastTitleX_=0,lastTitleY_=0;
    std::vector<WorkspaceWindow> windows_; // back -> front
    std::vector<WorkspaceToolEntry> tools_;
    std::map<std::string,std::set<std::string>> interactions_;
    std::string focus_,drag_,edit_,pressedWindow_,pressedWidget_,interactionOwner_,interactionId_;
    EntityId selected_=0,held_=0;
    Position holdOffset_;
};
}
