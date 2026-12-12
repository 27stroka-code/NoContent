#include "EngineVisibility.h"
#include "WorkspaceView.h"
#include "BrowserWorkspace.h"
#include "Engine.h"
#include "platform/Launcher.h"
#include "platform/LauncherPalette.h"
#include "platform/GraphicsCapabilities.h"
#include "platform/ModLocalization.h"
#include "subsystem/RenderSystem.h"
#include "texture/TextureData.h"
#include "pool/TextureDataPool.h"
#include "pool/TexturePool.h"
#include "component/UIComponent.h"
#include <algorithm>
#include <cstring>
#include <set>
#include <iostream>
#include <cstdlib>
#include <cmath>

namespace nc {
namespace {
constexpr auto background = launcherPalette::background;
constexpr auto hover = launcherPalette::hover;

std::array<float, 3> launcherTone(float emphasis=0.f) {
    std::array<float, 3> color{};
    for (std::size_t channel=0; channel<color.size(); ++channel) {
        color[channel]=(background[channel]+(hover[channel]-background[channel])*emphasis)/255.f;
    }
    return color;
}

float ease(float t){return t*t*(3-2*t);}
float toward(float value,float target,float amount){
    return value<target?std::min(value+amount,target):std::max(value-amount,target);
}
float colorByte(int color,int shift){return float((color>>shift)&255)/255.f;}
}
WorkspaceView::WorkspaceView(Workspace& workspace,const ModRegistry& mods,World& world,doriax::Scene& scene,WorkspaceGlass& glass):glass_(glass),ws_(workspace),mods_(mods),world_(world),worldScene_(scene){
    const auto& policy=graphicsPolicy();
    level_=policy.legacy?0:(policy.shadowSize<=2048?1:2);
    if(auto value=std::getenv("NC_WORKSPACE_GLASS");value&&!policy.legacy){
        const std::string mode(value);
        if(mode=="legacy")level_=0;
        if(mode=="performance")level_=1;
        if(mode=="quality")level_=2;
    }
    // These scenes only draw Workspace's model. Doriax's Image hit testing must
    // not consume native mouse events before main.cpp routes them to Workspace.
    for(auto* layer:{&windowsScene_,&dockScene_,&tooltipScene_}){layer->setEnableUIEvents(false);layer->load();}
    dockShadow_=node(dockScene_);dockShadow_.image->setTexture("ui/workspace-dock-shadow.png");dockShadow_.image->setPatchMargin(18);
    dock_=node(dockScene_);dockSurface_=node(dockScene_,dock_.image.get());handle_=node(dockScene_,nullptr,26);tooltip_=node(tooltipScene_,nullptr,15);
    dockSurface_.image->setTexture("ui/workspace-dock.png");dockSurface_.image->setPatchMargin(14);rounded(handle_,dockScene_);rounded(tooltip_,tooltipScene_,8);tooltip_.text->setIgnoreScissor(true);tooltip_.text->setFixedSize(true);
    for(int i=0;i<3;++i){dots_[i]=std::make_unique<doriax::Image>(&dockScene_);dots_[i]->createImage();dots_[i]->setSize(3,3);dots_[i]->setColor(.9f,.92f,.95f,1);dots_[i]->setAnchorPreset(doriax::AnchorPreset::TOP_LEFT);dots_[i]->setPositionOffset({14,9.f+7*i});handle_.image->addChild(dots_[i].get());}
    update();
}
WorkspaceView::~WorkspaceView(){doriax::Engine::removeScene(&terminalScene_);terminalSurface_.reset();for(auto* layer:{&windowsScene_,&dockScene_,&tooltipScene_})doriax::Engine::removeScene(layer);}
void WorkspaceView::rounded(Node& n,doriax::Scene& scene,unsigned margin){
    // Nine-patch margins alter Doriax's child anchors and clipping. Keep the
    // rounded skin separate so drawing and pointer coordinates stay aligned.
    n.surface=std::make_unique<doriax::Image>(&scene);
    n.surface->createImage();
    n.surface->setAnchorPreset(doriax::AnchorPreset::TOP_LEFT);
    n.surface->setTexture("ui/workspace-rounded.png");
    n.surface->setPatchMargin(margin);
    setLocalVisible(n.surface,false);
    n.image->addChild(n.surface.get());
    n.surface->moveToBottom();
}
WorkspaceView::Node WorkspaceView::node(doriax::Scene& scene,doriax::Image* parent,int font){
    Node n;n.font=font;n.image=std::make_unique<doriax::Image>(&scene);n.image->setAnchorPreset(doriax::AnchorPreset::TOP_LEFT);n.image->createImage();
    setLocalVisible(n.image,false);
    if(parent)parent->addChild(n.image.get());
    n.text=std::make_unique<doriax::Text>(&scene);n.text->setFont(hudFont());n.text->setFontSize(font);n.text->setMaxTextSize(512);n.text->setMultiline(false);n.text->setColor(.93f,.94f,.96f,1);n.text->setAnchorPreset(doriax::AnchorPreset::TOP_LEFT);n.image->addChild(n.text.get());n.text->setPositionOffset({8,5});
    n.physical=&scene==&terminalScene_;
    if(n.physical)n.text->setFlipY(false);
    setLocalVisible(n.text,false);
    return n;
}
void WorkspaceView::layout(Node& n,WorkspaceRect r,const std::string& text,bool visible,float red,float green,float blue,float alpha){
    const std::array<float,4> color{red,green,blue,alpha};
    if(!n.initialized||n.rect.x!=r.x||n.rect.y!=r.y)n.image->setPositionOffset({float(r.x),float(r.y)});
    if(!n.initialized||n.rect.w!=r.w||n.rect.h!=r.h)n.image->setSize(unsigned(std::max(1.,r.w)),unsigned(std::max(1.,r.h)));
    if(n.surface){
        if(!n.initialized)n.image->setColor(0,0,0,0);
        if(!n.initialized||n.rect.w!=r.w||n.rect.h!=r.h)n.surface->setSize(n.image->getWidth(),n.image->getHeight());
        if(!n.initialized||n.color!=color)n.surface->setColor(red,green,blue,alpha);
        setLocalVisible(n.surface,visible&&alpha>0);
    }else if(!n.initialized||n.color!=color)n.image->setColor(red,green,blue,alpha);
    if(!n.initialized||n.shown!=visible)setLocalVisible(n.image,visible);
    if(!n.initialized||n.label!=text)n.text->setText(text);
    setLocalVisible(n.text,visible&&!text.empty());
    if(visible&&!text.empty()){
        const float raster=n.physical?3.f:rasterScale_;
        const unsigned font=unsigned(std::max(8.f,std::round(n.font*raster)));
        const unsigned width=unsigned(std::max(1.,(r.w-n.textInset)*raster));
        const unsigned height=unsigned(std::max(1.,(r.h-5)*raster));
        if(n.text->getFontSize()!=font)n.text->setFontSize(font);
        if(n.text->getWidth()!=width||n.text->getHeight()!=height)n.text->setSize(width,height);
        const float inverse=1/raster;
        n.text->setScale(doriax::Vector3(inverse,inverse,1));
    }n.initialized=true;n.shown=visible;n.rect=r;n.label=text;n.color=color;
}
void WorkspaceView::update(){
    ws_.viewport(doriax::Engine::getCanvasWidth(),doriax::Engine::getCanvasHeight());
    if(!browser_)browser_=std::make_unique<BrowserWorkspace>(ws_,world_,worldScene_);
    browser_->update();
    const auto terminalBody=world_.get(ws_.terminalScreen());
    if(terminalBody){
        if(!terminalCamera_){
            terminalScene_.setEnableUIEvents(false);
            terminalScene_.setBackgroundColor(.095f,.110f,.142f);
            terminalCamera_=std::make_unique<doriax::Camera>(&terminalScene_);
            terminalCamera_->setRenderToTexture(true);
            terminalCamera_->setPosition({0,0,1});
            terminalCamera_->setTarget({0,0,0});
            terminalScene_.setCamera(terminalCamera_.get());
            terminalScene_.load();
        }
        if(!terminalSurface_){
            terminalSurface_=std::make_unique<doriax::Shape>(&worldScene_);
            terminalSurface_->createWall(1.9f,1.12f);
            terminalSurface_->setReceiveLights(false);
            terminalSurface_->setReceiveShadows(false);
            terminalSurface_->setCastShadows(false);
            terminalSurface_->setFaceCulling(false);
            terminalSurface_->setTexture(terminalCamera_->getFramebuffer());
            doriax::Engine::addSceneLayer(&terminalScene_);
        }
        const auto& q=terminalBody->rotation;
        const auto& p=terminalBody->position;
        doriax::Quaternion rotation{float(q[0]),float(q[1]),float(q[2]),float(q[3])};
        const auto size=terminalBody->physics.colliders.front().size;
        terminalSurface_->setScale({float(size.x/1.9),float(size.y/1.12),1});
        terminalSurface_->setRotation(rotation);
        terminalSurface_->setPosition(doriax::Vector3(float(p.x),float(p.y),float(p.z))+rotation*doriax::Vector3(0,0,.031f));
    }else if(terminalSurface_){
        terminalSurface_.reset();
        doriax::Engine::removeScene(&terminalScene_);
    }
    updateSelection();
    const auto viewport=doriax::Engine::getViewRect();
    const float pixelScale=std::clamp(float(viewport.getWidth()/ws_.width()),.5f,4.f);
    const bool rasterChanged=std::abs(pixelScale-rasterScale_)>.001f;
    rasterScale_=pixelScale;
    const auto translations=modLocalization::revision();
    if(revision_==ws_.revision()&&translationRevision_==translations&&!animating_&&!rasterChanged)return;
    translationRevision_=translations;
    revision_=ws_.revision();
    animating_=false;
    const bool active=ws_.active();
    const bool motion=ws_.motional()&&!std::getenv("NC_WORKSPACE_REDUCE_MOTION");
    const float dt=std::max(0.f,doriax::Engine::getDeltatime());
    glass_.begin(float(ws_.width()),float(ws_.height()),level_);
    animating_|=handleMotion_.advance(active?1.f:0.f,motion::dock,dt,motion);
    animating_|=dockMotion_.advance(active&&ws_.expanded()?1.f:0.f,motion::dock,dt,motion);
    const auto handle=ws_.handleRect();
    std::set<std::string> windowKeys;
    std::vector<std::string> order;
    for(const auto& w:ws_.windows())order.push_back(Workspace::keyOf(w.owner,w.id));
    const bool reorder=order!=windowOrder_;
    windowOrder_=std::move(order);
    // A covered widget cannot receive a click or show hover feedback.
    const WorkspaceWindow* hovered=nullptr;
    const auto mx=ws_.mouseX(),my=ws_.mouseY();
    if(active&&!handle.contains(mx,my)&&!(ws_.expanded()&&ws_.dockRect().contains(mx,my))){
        for(const auto& w:ws_.windows())
            if(w.open&&!w.minimized&&w.rect.contains(mx,my)&&
               !(terminalBody&&w.owner=="terminal"&&w.id=="files"))hovered=&w;
    }
    bool visibleWindows=false;
    std::vector<WorkspaceRect> lower;
    for(const auto& w:ws_.windows()){
        const auto workspaceKey=Workspace::keyOf(w.owner,w.id);
        const bool physical=terminalBody&&w.owner=="terminal"&&w.id=="files";
        const auto key=physical?workspaceKey+":screen":workspaceKey;
        auto& renderScene=physical?terminalScene_:windowsScene_;
        if(physical&&(int(w.rect.w)!=terminalWidth_||int(w.rect.h)!=terminalHeight_)){
            terminalWidth_=int(w.rect.w);terminalHeight_=int(w.rect.h);
            terminalCamera_->setOrtho(0,float(terminalWidth_),float(terminalHeight_),0,.01f,100);
            terminalCamera_->setFramebufferSize(terminalWidth_*3,terminalHeight_*3);
        }
        windowKeys.insert(key);
        const bool terminal=w.owner=="terminal"&&w.id=="files";
        auto it=windows_.find(key);
        if(it==windows_.end()){
            WindowView v;
            v.body=node(renderScene);
            rounded(v.body,renderScene,terminal?8:10);
            v.header=node(renderScene,v.body.image.get(),16);
            if(!terminal)rounded(v.header,renderScene,8);
            v.header.text->setFixedSize(true);
            v.header.textInset=76;
            v.rule=node(renderScene,v.body.image.get());
            v.minimize=node(renderScene,v.header.image.get(),17);
            v.close=node(renderScene,v.header.image.get(),17);
            v.maximize=node(renderScene,v.header.image.get(),16);
            v.resize=node(renderScene,v.body.image.get(),14);
            if(terminal){
                v.header.font=13.53f;
                v.header.text->setPositionOffset({8.07f,0});
                v.close.font=12.9f;v.close.text->setPositionOffset({9,0});
                v.maximize.font=10.52f;v.maximize.text->setPositionOffset({10,0});
                v.resize.text->setPositionOffset({8,3});
            }
            it=windows_.emplace(key,std::move(v)).first;
        }
        auto& v=it->second;
        const bool open=(active||physical)&&w.open&&!w.minimized,focused=ws_.focus()==workspaceKey;
        const auto rect=w.rect;
        const bool animate=motion&&!physical;
        const auto tool=std::find_if(ws_.tools().begin(),ws_.tools().end(),[&](const auto& item){
            return item.owner==w.owner&&item.spec.window==w.id;
        });
        const bool linked=tool!=ws_.tools().end()&&!terminal;
        const auto origin=linked?ws_.iconRect(std::size_t(tool-ws_.tools().begin())):handle;
        animating_|=v.appear.advance(open?1.f:0.f,motion::pane,dt,animate);
        animating_|=v.front.advance(focused?1.f:0.f,motion::focus,dt,animate);
        v.focus=v.front.x;
        const bool moved=v.initialized&&(v.drawn.x!=rect.x||v.drawn.y!=rect.y||
                         v.drawn.w!=rect.w||v.drawn.h!=rect.h);
        if(v.initialized&&w.maximized!=v.maximized)v.resizing=true;
        v.maximized=w.maximized;
        v.initialized=true;
        // Only maximize/restore interpolates bounds. During a drag the pointer owns them.
        const bool tween=animate&&v.resizing;
        bool moving=v.x.advance(float(rect.x),motion::geometry,dt,tween);
        moving|=v.y.advance(float(rect.y),motion::geometry,dt,tween);
        moving|=v.width.advance(float(rect.w),motion::geometry,dt,tween);
        moving|=v.height.advance(float(rect.h),motion::geometry,dt,tween);
        animating_|=moving;
        v.resizing=moving;
        v.drawn=moving?WorkspaceRect{v.x.x,v.y.x,v.width.x,v.height.x}:rect;
        animating_|=v.activity.advance(moved?1.f:0.f,motion::focus,dt,animate);
        const bool show=open||v.appear.x>0;
        visibleWindows|=show&&!physical;
        if(!show){
            if(v.body.shown){v.body.image->setVisible(false);v.body.shown=false;}
            continue;
        }
        const float opacity=physical?1.f:v.appear.x;
        const float travel=(1-opacity)*(linked?.22f:.025f);
        const float scale=1-travel;
        const double left=physical?0:v.drawn.x+(origin.x+origin.w*.5-v.drawn.x)*travel;
        const double top=physical?0:v.drawn.y+(origin.y+origin.h*.5-v.drawn.y)*travel;
        const bool glass=level_&&!terminal;
        if(glass)glass_.add(float(left),float(top),float(v.drawn.w)*scale,float(v.drawn.h)*scale,
                            8,opacity,v.focus,v.activity.x);
        const bool overlap=std::any_of(lower.begin(),lower.end(),[&](WorkspaceRect r){
            return r.x<left+v.drawn.w && left<r.x+r.w && r.y<top+v.drawn.h && top<r.y+r.h;
        });
        if(!physical)lower.push_back({left,top,v.drawn.w,v.drawn.h});
        animating_|=v.cover.advance(overlap?1.f:0.f,motion::focus,dt,animate&&glass);
        const float freeAlpha=.80f-.14f*v.focus-.06f*v.activity.x;
        const float bodyAlpha=terminal?.985f:!glass?.99f:freeAlpha+(.935f-freeAlpha)*v.cover.x;
        const auto [red, green, blue]=launcherTone();
        layout(v.body,{left,top,rect.w,rect.h},"",true,
               terminal?.095f:red,terminal?.110f:green,terminal?.142f:blue,bodyAlpha*opacity);
        v.body.image->setScale(doriax::Vector3(physical?1.f:float(v.drawn.w/rect.w)*scale,physical?1.f:float(v.drawn.h/rect.h)*scale,1));
        const double headerHeight=terminal?21.031361:32;
        if(!terminal){
            // Leave room for the workspace handle in the top-left corner.
            const float pad=w.maximized?50.f:14.f;
            v.header.text->setPositionOffset({pad,7});
            v.header.textInset=pad+(linked?102.f:70.f);
        }
        const auto [headerRed, headerGreen, headerBlue]=launcherTone(.15f+.65f*v.focus);
        layout(v.header,{0,0,rect.w,headerHeight},terminal?w.title:modLocalization::display(w.title),show,
               terminal?43.f/255:headerRed,terminal?51.f/255:headerGreen,
               terminal?66.f/255:headerBlue,(terminal?1.f:.59f)*opacity);
        const float ink=.76f+.21f*v.focus;
        v.header.text->setColor(terminal?.95f:ink,terminal?.96f:ink,terminal?.99f:ink+.02f,opacity);
        layout(v.rule,{0,headerHeight-1,rect.w,1},"",!terminal,.92f,.94f,.99f,(.09f+.16f*v.focus)*opacity);
        const bool pointer=open&&(physical||hovered==&w);
        const auto titleControl=[&](Node& control,WorkspaceRect r,const char* glyph,bool close){
            const float target=pointer&&r.contains(ws_.mouseX()-rect.x,ws_.mouseY()-rect.y)?1.f:0.f;
            animating_|=control.hot.advance(target,motion::button,dt,animate);
            control.hover=control.hot.x;
            layout(control,r,glyph,show,close?.60f:.29f,close?.29f:.40f,close?.35f:.54f,control.hover*.72f*opacity);
            control.text->setColor(.9f,.93f,.98f,opacity);
        };
        if(linked)titleControl(v.minimize,{rect.w-96,0,32,headerHeight},"_",false);
        else layout(v.minimize,{0,0,1,1},"",false,0,0,0,0);
        titleControl(v.close,{rect.w-32,0,32,headerHeight},"×",true);
        titleControl(v.maximize,{rect.w-(terminal?59.064:64),0,terminal?27.064:32,headerHeight},w.maximized?"−":"□",false);
        layout(v.resize,{rect.w-18,rect.h-18,18,18},w.maximized?"":"/",show,.22f,.26f,.32f,w.maximized?0.f:.5f*opacity);
        v.resize.text->setColor(.66f,.73f,.83f,opacity);
        std::set<std::string> widgetKeys;
        for(const auto& widget:w.widgets){
            widgetKeys.insert(widget.id);
            auto c=v.widgets.find(widget.id);
            const bool editor=widget.kind=="editor",input=widget.kind=="input"||editor;
            const bool minimap=widget.kind=="minimap";
            const bool button=widget.kind=="button",panel=widget.kind=="panel",splitter=widget.kind=="splitter";
            if(c==v.widgets.end()){
                auto n=node(renderScene,v.body.image.get());
                n.text->setFixedSize(true);
                if((button||panel||input||minimap)&&widget.radius>0)
                    rounded(n,renderScene,unsigned(std::round(widget.radius)));
                n.reveal=motion&&(button||widget.tone=="notice")?0.f:1.f;
                c=v.widgets.emplace(widget.id,std::move(n)).first;
            }
            auto& n=c->second;
            auto r=widget.rect;
            r.y+=32;
            const bool editing=input&&widget.enabled&&focused&&ws_.edit()==widget.id;
            const bool over=pointer&&widget.enabled&&r.contains(ws_.mouseX()-rect.x,ws_.mouseY()-rect.y);
            const bool pressed=button&&over&&ws_.pressed(w,widget);
            const float target=(button||splitter)?(pressed?1.f:over?.56f:widget.selected?.8f:0.f):0.f;
            animating_|=n.hot.advance(target,motion::button,dt,animate);
            n.hover=n.hot.x;
            const float emphasis=editing?1.f:0.f;
            animating_|=n.attention.advance(emphasis,motion::focus,dt,animate);
            n.emphasis=n.attention.x;
            n.fadeOnRemove=button&&widget.tone=="quiet"&&n.surface!=nullptr;
            const auto caption=!input&&w.owner!="terminal"&&(button||widget.kind=="label")
                ? modLocalization::display(widget.text) : widget.text;
            if(n.initialized&&widget.tone=="quiet"&&button&&n.label!=caption&&motion)n.reveal=0;
            n.reveal=toward(n.reveal,1,motion?dt/.14f:1.f);
            animating_|=n.hover!=target||n.reveal!=1||n.emphasis!=emphasis;
            n.font=editor?14:(widget.tone=="muted"||widget.tone=="notice"?13:15);
            if(widget.fontSize>0)n.font=float(widget.fontSize);
            const bool standard=widget.background<0&&!terminal&&widget.fontSize==0&&widget.textY==5;
            const float baseline=standard&&(button||input&&!editor)?std::max(2.f,(float(r.h)-n.font)*.5f-1):float(widget.textY);
            n.text->setPositionOffset({float(widget.textX),baseline});
            n.textInset=widget.fontSize>0?float(widget.textX+4):14.f;
            if(n.mono!=editor||n.uiFont!=widget.uiFont){
                n.mono=editor;
                n.text->setMultiline(editor);
                n.uiFont=widget.uiFont;
#ifdef _WIN32
                n.text->setFont(n.uiFont?"C:/Windows/Fonts/segoeui.ttf":hudFont(editor));
#else
                n.text->setFont(hudFont(editor));
#endif
                n.text->setMaxTextSize(editor?8192:512);
            }
            float red=.255f,green=.265f,blue=.305f,alpha=button?1.f:0.f;
            if(widget.tone=="accent"){red=.285f;green=.365f;blue=.395f;}
            if(widget.tone=="quiet"){red=.16f;green=.23f;blue=.31f;alpha=.24f+.76f*n.hover;}
            if(widget.tone=="danger"){red=.30f;green=.19f;blue=.25f;}
            if(panel){red=.117f;green=.139f;blue=.181f;alpha=1;}
            if(input){red=.091f+.04f*n.emphasis;green=.095f+.04f*n.emphasis;blue=.116f+.05f*n.emphasis;alpha=1;}
            if(splitter){red=.36f;green=.61f;blue=.73f;alpha=.12f+.58f*n.hover;}
            if(button){red+=.09f*n.hover;green+=.12f*n.hover;blue+=.14f*n.hover;if(!widget.enabled)alpha*=.42f;}
            if(widget.background>=0){
                const float highlight=button&&widget.enabled?.10f*n.hover:0.f;
                red=colorByte(widget.background,16)+highlight;
                green=colorByte(widget.background,8)+highlight;
                blue=colorByte(widget.background,0)+highlight;
                alpha=widget.opacity;
            }
            const float itemOpacity=opacity*ease(n.reveal);
            layout(n,r,editor?widget.editor.visible(widget.text,r.w,r.h):caption+(editing?" |":""),show,
                   red,green,blue,alpha*itemOpacity);
            if(input&&!editor&&widget.background<0){
                if(!n.mark){
                    n.mark=std::make_unique<doriax::Image>(&renderScene);n.mark->createImage();
                    n.mark->setAnchorPreset(doriax::AnchorPreset::TOP_LEFT);n.image->addChild(n.mark.get());
                }
                n.mark->setSize(unsigned(r.w),1);
                n.mark->setPositionOffset({0,float(r.h-1)});
                n.mark->setColor(.85f,.91f,.92f,itemOpacity*n.emphasis);
                setLocalVisible(n.mark,show&&n.emphasis>0);
            }else if(n.mark)setLocalVisible(n.mark,false);
            if(widget.foreground>=0)n.text->setColor(colorByte(widget.foreground,16),colorByte(widget.foreground,8),colorByte(widget.foreground,0),itemOpacity);
            else if(widget.tone=="notice")n.text->setColor(1.f,.70f,.67f,itemOpacity);
            else if(widget.tone=="muted")n.text->setColor(.73f,.76f,.81f,itemOpacity);
            else if(widget.tone=="heading")n.text->setColor(.68f,.82f,.91f,itemOpacity);
            else n.text->setColor(widget.enabled?.92f:.51f,widget.enabled?.95f:.56f,widget.enabled?.98f:.64f,itemOpacity);
            if(minimap){
                const auto* source=ws_.widget(w.owner,w.id,widget.target);
                if(source){
                    // One strip per sampled line, bounded by the minimap pixel height.
                    const auto& text=source->text;
                    const auto lines=std::size_t(std::count(text.begin(),text.end(),'\n'))+1;
                    const auto visible=std::max(1.,std::floor((source->rect.h-10)/source->editor.lineHeight));
                    const auto samples=std::min(lines,std::size_t(std::max(1.,(r.h-8)/2)));
                    const double step=lines>visible?(r.h-8)/samples:std::min(4.,(r.h-8)/samples);
                    const double viewportHeight=std::min(r.h-8,step*std::min(visible,double(lines)));
                    const double position=double(source->editor.firstLine)/std::max(1.,lines-visible);
                    if(!n.caret){
                        n.caret=std::make_unique<doriax::Image>(&renderScene);
                        n.caret->createImage();
                        n.caret->setAnchorPreset(doriax::AnchorPreset::TOP_LEFT);
                        n.image->addChild(n.caret.get());
                    }
                    const double travel=std::max(0., step*samples-viewportHeight);
                    n.caret->setPositionOffset({3,4+float(travel*std::clamp(position,0.,1.))});
                    n.caret->setSize(unsigned(r.w-6),unsigned(text.empty()?54:std::max(3.,viewportHeight)));
                    n.caret->setColor(19.f/255,24.f/255,35.f/255,itemOpacity);
                    setLocalVisible(n.caret,show);
                    std::size_t line=0,start=0;
                    for(std::size_t i=0;i<std::max(samples,n.selection.size());++i){
                        if(i>=n.selection.size()){
                            auto strip=std::make_unique<doriax::Image>(&renderScene);
                            strip->createImage();strip->setAnchorPreset(doriax::AnchorPreset::TOP_LEFT);
                            n.image->addChild(strip.get());n.selection.push_back(std::move(strip));
                        }
                        auto& strip=n.selection[i];
                        if(i>=samples||text.empty()){setLocalVisible(strip,false);continue;}
                        const auto targetLine=i*lines/samples;
                        for(;line<targetLine;++line)start=text.find('\n',start)+1;
                        auto end=text.find('\n',start);
                        if(end==std::string::npos)end=text.size();
                        std::size_t indent=0;
                        while(start+indent<end&&(text[start+indent]==' '||text[start+indent]=='\t'))++indent;
                        const double inset=6+std::min(30.,indent*.68);
                        const double width=std::min(r.w-inset-5.,(end-start-indent)*.68);
                        setLocalVisible(strip,show&&width>0);
                        strip->setPositionOffset({float(inset),float(5+i*step)});
                        strip->setSize(unsigned(std::max(1.,width)),step>=4?2:1);
                        strip->setColor(106.f/255,119.f/255,137.f/255,itemOpacity);
                    }
                }
            }else if(editor){
                ws_.editorMetrics(w.owner,w.id,widget.id,n.text->getCharWidth('M')/(physical?3.f:rasterScale_),n.text->getLineHeight()/(physical?3.f:rasterScale_));
                const auto boxes=widget.editor.selectionBoxes(widget.text,r.w,r.h);
                while(n.selection.size()<boxes.size()){
                    auto item=std::make_unique<doriax::Image>(&renderScene);
                    item->createImage();item->setAnchorPreset(doriax::AnchorPreset::TOP_LEFT);
                    n.image->addChild(item.get());n.selection.push_back(std::move(item));
                }
                for(std::size_t i=0;i<n.selection.size();++i){
                    setLocalVisible(n.selection[i],show&&editing&&i<boxes.size());
                    if(i<boxes.size()){
                        n.selection[i]->setColor(.3f,.55f,.85f,.30f*opacity);
                        n.selection[i]->setPositionOffset({float(boxes[i][0]),float(boxes[i][1])});
                        n.selection[i]->setSize(unsigned(boxes[i][2]),unsigned(boxes[i][3]));
                    }
                }
                if(!n.caret){
                    n.caret=std::make_unique<doriax::Image>(&renderScene);
                    n.caret->createImage();n.caret->setSize(1,17);
                    n.caret->setAnchorPreset(doriax::AnchorPreset::TOP_LEFT);
                    n.image->addChild(n.caret.get());
                }
                const auto pos=widget.editor.location(widget.text);
                const auto x=(double(pos.second)-double(widget.editor.firstColumn))*widget.editor.cellWidth+8;
                const auto y=(double(pos.first)-double(widget.editor.firstLine))*widget.editor.lineHeight+5;
                n.caret->setColor(.6f,.8f,1,opacity);
                n.caret->setPositionOffset({float(x),float(y)});
                setLocalVisible(n.caret,show&&editing&&x>=8&&x<r.w-8&&y>=5&&y<r.h-17);
            }else{
                if(n.caret)setLocalVisible(n.caret,false);
                for(auto& item:n.selection)setLocalVisible(item,false);
            }
        }
        for(auto c=v.widgets.begin();c!=v.widgets.end();){
            if(widgetKeys.count(c->first)){++c;continue;}
            auto& n=c->second;
            if(!motion||!open||!n.fadeOnRemove||n.reveal<=dt/.14f){
                c=v.widgets.erase(c);
                continue;
            }
            const float lastAlpha=ease(n.reveal);
            n.reveal=toward(n.reveal,0,dt/.14f);
            const float factor=ease(n.reveal)/lastAlpha;
            const auto foreground=n.text->getColor();
            const auto background=n.surface->getColor();
            n.text->setColor(foreground.x,foreground.y,foreground.z,foreground.w*factor);
            n.surface->setColor(background.x,background.y,background.z,background.w*factor);
            n.initialized=false;
            animating_=true;
            ++c;
        }
        v.resize.image->moveToTop();
        if(reorder)v.body.image->moveToTop();
    }
    for(auto i=windows_.begin();i!=windows_.end();)if(!windowKeys.count(i->first))i=windows_.erase(i);else ++i;
    const bool attach=active||visibleWindows||handleMotion_.x>0||dockMotion_.x>0;
    if(layersAttached_!=attach){
        layersAttached_=attach;
        for(auto* layer:{&windowsScene_,&dockScene_,&tooltipScene_}){
            if(attach)doriax::Engine::addSceneLayer(layer);
            else doriax::Engine::removeScene(layer);
        }
    }
    auto panel=ws_.dockRect();
    const float appear=dockMotion_.x;
    const bool dockVisible=appear>0;
    panel.x-=12*(1-appear);
    panel.y-=16*(1-appear);
    glass_.add(float(panel.x),float(panel.y),float(panel.w),float(panel.h),13,appear,1,1-appear);
    layout(dockShadow_,{panel.x-3,panel.y-3,panel.w+8,panel.h+8},"",dockVisible,0,0,0,.24f*appear);
    layout(dock_,panel,"",dockVisible,1,1,1,0);
    const auto [red, green, blue]=launcherTone();
    layout(dockSurface_,{0,0,panel.w,panel.h},"",dockVisible,red,green,blue,(level_?.61f:.94f)*appear);
    std::set<std::string> toolKeys;
    for(std::size_t index=0;index<ws_.tools().size();++index){const auto& tool=ws_.tools()[index];const auto key=Workspace::keyOf(tool.owner,tool.spec.id);toolKeys.insert(key);
        auto it=icons_.find(key);if(it==icons_.end()){auto n=node(dockScene_,dock_.image.get(),22);rounded(n,dockScene_);n.mark=std::make_unique<doriax::Image>(&dockScene_);n.mark->createImage();n.mark->setSize(3,3);n.mark->setTexture("ui/workspace-dot.png");n.mark->setColor(1,1,1,.85f);n.mark->setAnchorPreset(doriax::AnchorPreset::TOP_LEFT);dock_.image->addChild(n.mark.get());it=icons_.emplace(key,std::move(n)).first;}
        auto& n=it->second;const auto rect=ws_.iconRect(index);const auto dock=ws_.dockRect();const bool show=dockVisible&&rect.y+rect.h>dock.y&&rect.y<dock.y+dock.h;
        const bool image=tool.spec.icon.size()>8;std::string glyph=image?"?":tool.spec.icon;
        if(n.resource!=tool.spec.icon){
            n.icon.reset();n.textured=false;n.resource=tool.spec.icon;
            if(image)try{
                auto mod=std::find_if(mods_.ordered.begin(),mods_.ordered.end(),[&](const auto& m){return m.id==tool.owner;});
                if(mod!=mods_.ordered.end()){
                    auto bytes=mod->files->readBytes(tool.spec.icon);
                    auto u32=[&](std::size_t p){return (unsigned(bytes[p])<<24)|(unsigned(bytes[p+1])<<16)|(unsigned(bytes[p+2])<<8)|unsigned(bytes[p+3]);};
                    if(bytes.size()>=24&&bytes.size()<=256*1024&&std::memcmp(bytes.data(),"\x89PNG\r\n\x1a\n",8)==0&&u32(16)>0&&u32(16)<=128&&u32(20)>0&&u32(20)<=128){
                        const auto textureKey="workspace:"+key+":"+tool.spec.icon;
                        n.icon=std::make_unique<doriax::Image>(&dockScene_);n.icon->createImage();n.icon->setSize(26,26);n.icon->setAnchorPreset(doriax::AnchorPreset::TOP_LEFT);n.icon->setPositionOffset({7,7});n.image->addChild(n.icon.get());
                        if(auto cached=doriax::TextureDataPool::get(textureKey)){auto pixels=cached->at(0);pixels.setDataOwned(false);n.icon->setTexture(textureKey,pixels);}
                        else{doriax::TextureData texture(bytes.data(),unsigned(bytes.size()));n.icon->setTexture(textureKey,texture);if(auto stored=doriax::TextureDataPool::get(textureKey))stored->at(0).setDataOwned(true);}n.textured=true;
                    }
                }
            }catch(const std::exception&){} // Missing/bad resource is an inert icon, not a game failure.
        }
        if(n.textured)glyph.clear();
        const float target=show&&ws_.expanded()&&rect.contains(ws_.mouseX(),ws_.mouseY())?1.f:0.f;
        animating_|=n.hot.advance(target,motion::button,dt,motion);
        n.hover=n.hot.x;
        const float scale=1+.045f*n.hover;
        layout(n,{rect.x-dock.x-(scale-1)*20,rect.y-dock.y-(scale-1)*20,rect.w,rect.h},glyph,show,
               .89f,.91f,.94f,(.075f+.17f*n.hover)*appear);
        n.image->setScale(doriax::Vector3(scale,scale,1));
        n.text->setColor(.96f,.97f,.99f,appear);
        if(n.icon){n.icon->setColor(1,1,1,appear);setLocalVisible(n.icon,show);}
        const auto* win=ws_.window(tool.owner,tool.spec.window);
        const bool current=win&&ws_.focus()==Workspace::keyOf(tool.owner,win->id);
        n.mark->setSize(3,current?14:win&&win->minimized?7:3);
        n.mark->setPositionOffset({3,float(rect.y-dock.y+(current?13:18))});
        n.mark->setColor(1,1,1,.91f*appear);
        setLocalVisible(n.mark,show&&win&&win->open);
    }
    for(auto i=icons_.begin();i!=icons_.end();)if(!toolKeys.count(i->first))i=icons_.erase(i);else ++i;
    const float h=handleMotion_.x;
    glass_.add(float(handle.x),float(handle.y),float(handle.w),float(handle.h),8,h,1,1-h);
    layout(handle_,handle,"",h>0,red,green,blue,(level_?.69f:.95f)*h);
    for(int i=0;i<3;++i){
        auto& dot=dots_[i];
        dot->setPositionOffset({14.f+(i-1)*7*appear,16.f+(i-1)*7*(1-appear)});
        dot->setColor(.94f,.95f,.97f,h);
        setLocalVisible(dot,h>0);
    }
    const auto tip=modLocalization::display(ws_.tooltip());
    animating_|=tipMotion_.advance(active&&!tip.empty()?1.f:0.f,motion::tooltip,dt,motion);
    const auto& caption=tip.empty()?tooltip_.label:tip;
    const double tipWidth=std::clamp(double(caption.size())*8+20,60.,std::min(420.,ws_.width()-16));
    const float reveal=tipMotion_.x;
    auto tipRect=tooltip_.rect;
    if(!tip.empty())tipRect={std::clamp(68.+4*reveal,8.,ws_.width()-tipWidth-8),std::clamp(ws_.mouseY()-8,8.,ws_.height()-34),tipWidth,30};
    layout(tooltip_,tipRect,caption,reveal>0,red,green,blue,.96f*reveal);
    tooltip_.text->setColor(.95f,.96f,.98f,reveal);

}
void WorkspaceView::updateSelection(){
    const auto entity=world_.get(ws_.held()?ws_.held():ws_.selected());const bool visible=ws_.active()&&bool(entity);
    if(!visible){for(auto& s:selection_)setLocalVisible(s,false);return;}
    if(selection_.empty())for(int i=0;i<12;++i){auto s=std::make_unique<doriax::Shape>(&worldScene_);s->createBox(1,1,1);s->setReceiveLights(false);s->setCastShadows(false);s->setReceiveShadows(false);s->setColor(.35f,.8f,1,.8f);selection_.push_back(std::move(s));}
    Position lo{0,0,0},hi{0,0,0};for(const auto& c:entity->physics.colliders){lo.x=std::min(lo.x,c.offset.x-c.size.x*.5);lo.y=std::min(lo.y,c.offset.y-c.size.y*.5);lo.z=std::min(lo.z,c.offset.z-c.size.z*.5);hi.x=std::max(hi.x,c.offset.x+c.size.x*.5);hi.y=std::max(hi.y,c.offset.y+c.size.y*.5);hi.z=std::max(hi.z,c.offset.z+c.size.z*.5);}
    const doriax::Vector3 size(float(hi.x-lo.x+.03),float(hi.y-lo.y+.03),float(hi.z-lo.z+.03)),center(float((hi.x+lo.x)*.5),float((hi.y+lo.y)*.5),float((hi.z+lo.z)*.5));
    const doriax::Quaternion rot(float(entity->rotation[0]),float(entity->rotation[1]),float(entity->rotation[2]),float(entity->rotation[3]));int i=0;
    for(int axis=0;axis<3;++axis)for(int a:{-1,1})for(int b:{-1,1}){
        doriax::Vector3 offset=axis==0?doriax::Vector3(0,a*size.y*.5f,b*size.z*.5f):axis==1?doriax::Vector3(a*size.x*.5f,0,b*size.z*.5f):doriax::Vector3(a*size.x*.5f,b*size.y*.5f,0);
        auto& s=selection_[i++];setLocalVisible(s,true);s->setScale(axis==0?doriax::Vector3(size.x,.012f,.012f):axis==1?doriax::Vector3(.012f,size.y,.012f):doriax::Vector3(.012f,.012f,size.z));s->setRotation(rot);s->setPosition(doriax::Vector3(float(entity->position.x),float(entity->position.y),float(entity->position.z))+rot*(center+offset));
    }
}
bool WorkspaceView::ready(){
    if(!ws_.active())return true;
    if(animating_)return false;
    static unsigned checks=0;const bool diagnostic=std::getenv("NC_WORKSPACE_DIAGNOSTIC")&&(++checks<10||checks%120==0);
    auto loaded=[&](doriax::UILayout* object){if(!object||!object->isVisible())return true;const auto& ui=object->getComponent<doriax::UIComponent>();bool ready=ui.color.w<=0||ui.loaded||std::max(ui.buffer.getSize(),std::size_t(ui.minBufferCount)*ui.buffer.getStride())==0;
        if(!ready&&diagnostic)std::cout<<"[WORKSPACE_WAIT] entity="<<object->getEntity()<<" vertices="<<ui.vertexCount<<" buffer="<<ui.buffer.getSize()<<" alpha="<<ui.color.w<<" called="<<ui.loadCalled<<'\n';return ready;};
    auto nodeLoaded=[&](Node& n){if(!loaded(n.image.get())||!loaded(n.surface.get())||!loaded(n.icon.get())||!loaded(n.text.get())||!loaded(n.caret.get()))return false;for(auto& item:n.selection)if(!loaded(item.get()))return false;return true;};
    for(auto& pair:windows_){auto& w=pair.second;if(!nodeLoaded(w.body)||!nodeLoaded(w.header)||!nodeLoaded(w.close)||!nodeLoaded(w.maximize)||!nodeLoaded(w.resize))return false;for(auto& c:w.widgets)if(!nodeLoaded(c.second))return false;}
    for(auto& pair:icons_)if(!nodeLoaded(pair.second))return false;
    for(auto& dot:dots_)if(!loaded(dot.get()))return false;
    return nodeLoaded(dock_) && nodeLoaded(dockSurface_) && nodeLoaded(handle_) && nodeLoaded(tooltip_);
}
}
