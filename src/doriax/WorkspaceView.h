#pragma once
#include "client/Workspace.h"
#include "WorkspaceGlass.h"
#include "WorkspaceMotion.h"
#include "mods/ModRegistry.h"
#include "Scene.h"
#include "object/ui/Image.h"
#include "object/ui/Text.h"
#include "Shape.h"
#include "object/Camera.h"
#include <memory>

namespace nc {
class BrowserWorkspace;
// Uses Doriax's UI renderer. Independent scene layers make the dock and tooltip
// ordering unconditional; mod windows can only reorder inside the window layer.
class WorkspaceView {
public:
    WorkspaceView(Workspace& workspace,const ModRegistry& mods,World& world,doriax::Scene& scene,WorkspaceGlass& glass);
    ~WorkspaceView();
    void update();
    bool ready();
    const BrowserWorkspace* browser()const{return browser_.get();}
    std::size_t resourceCount()const{return windows_.size()+icons_.size();}
private:
    struct Node {motion::Spring hot,attention;std::unique_ptr<doriax::Image> image,surface,icon,mark,caret;std::vector<std::unique_ptr<doriax::Image>> selection;std::unique_ptr<doriax::Text> text;std::string resource;bool textured=false,initialized=false,shown=false;WorkspaceRect rect;std::string label;std::array<float,4> color{};float hover=0,reveal=1,emphasis=0;float font=16,textInset=14;bool uiFont=false,mono=false,physical=false,fadeOnRemove=false;};
    struct WindowView {
        Node body,header,close,maximize,minimize,resize,rule;
        std::map<std::string,Node> widgets;
        WorkspaceRect drawn;
        motion::Spring appear,front,x,y,width,height,activity,cover;
        float focus=0;
        bool resizing=false;
        bool initialized=false,maximized=false;
    };
    Node node(doriax::Scene& scene,doriax::Image* parent=nullptr,int font=16);
    void layout(Node& node,WorkspaceRect rect,const std::string& text,bool visible,float r,float g,float b,float a=1);
    void rounded(Node& node,doriax::Scene& scene,unsigned margin=0);
    void updateSelection();
    WorkspaceGlass& glass_;
    int level_=0;
    motion::Spring handleMotion_,dockMotion_,tipMotion_;
    Workspace& ws_;const ModRegistry& mods_;World& world_;doriax::Scene& worldScene_;
    std::unique_ptr<BrowserWorkspace> browser_;
    doriax::Scene windowsScene_,dockScene_,tooltipScene_;
    doriax::Scene terminalScene_;
    std::unique_ptr<doriax::Camera> terminalCamera_;
    std::unique_ptr<doriax::Shape> terminalSurface_;
    int terminalWidth_=0,terminalHeight_=0;
    std::map<std::string,WindowView> windows_;
    std::map<std::string,Node> icons_;
    Node dockShadow_,dock_,dockSurface_,handle_,tooltip_;
    std::array<std::unique_ptr<doriax::Image>,3> dots_;
    std::vector<std::string> windowOrder_;
    std::vector<std::unique_ptr<doriax::Shape>> selection_;
    std::uint64_t revision_=0,translationRevision_=0;
    bool animating_=false;
    bool layersAttached_=false;
    float rasterScale_=1;
};
}
