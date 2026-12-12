#include "WorkspaceChecks.h"
#include "client/ClientBridge.h"
#include "doriax/WorldView.h"
#include "subsystem/PhysicsSystem.h"
#include "doriax/WorkspaceView.h"
#include "doriax/BrowserWorkspace.h"
#include "../../components/your-browser/Address.h"
#include "GraphicsCapture.h"
#include "pool/TextureDataPool.h"
#include "pool/TexturePool.h"
#include "Engine.h"
#include "Input.h"
#include <iostream>
#include <stdexcept>

namespace nc {
namespace {
void require(bool value,const char* message){if(!value)throw std::runtime_error(std::string("workspace_smoke: ")+message);}
const std::vector<std::uint8_t> testIcon={137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,32,0,0,0,32,8,6,0,0,0,115,122,122,244,0,0,0,87,73,68,65,84,120,156,237,214,49,10,0,32,12,67,209,222,255,146,94,192,213,89,79,32,85,40,38,224,31,58,21,205,91,2,141,214,71,40,71,26,110,9,152,135,179,251,240,250,189,45,32,11,40,219,3,0,96,11,144,215,80,6,120,62,0,0,216,1,228,53,180,1,100,1,101,123,0,0,108,1,242,26,114,15,252,3,88,84,239,255,166,136,235,178,58,0,0,0,0,73,69,78,68,174,66,96,130};
class Script final:public ModFileSystem {
    std::string script_,source_="temporary-workspace-fixture";
public:
    explicit Script(std::string s):script_(std::move(s)){}
    bool exists(const std::string& path)const override{return path=="client/main.lua"||path=="textures/tool.png";}
    std::vector<std::uint8_t> readBytes(const std::string& path)const override{if(path=="textures/tool.png")return testIcon;return {script_.begin(),script_.end()};}
    std::vector<std::string> files()const override{return {"client/main.lua"};}
    const std::string& source()const override{return source_;}
};
void click(Workspace& ws,double x,double y){ws.move(x,y);ws.button(0,true);ws.button(0,false);}
}
void verifyBrowserNative(Workspace& ws, const World& world, const WorldView& view, int frame){
    constexpr auto owner=BrowserWorkspace::owner;
    using Control=BrowserWorkspace::Control;
    static int stage=0;
    static int carriedSince=0;
    static int clickedSince=0;
    static Position carriedFrom;
    static std::pair<double,double> carryTarget;
    const auto tool=std::find_if(ws.tools().begin(),ws.tools().end(),[](const auto& entry){
        return entry.owner==BrowserWorkspace::modId;
    });
    if(frame==12){
        require(browser::addressDestination("NoContent game")=="https://www.google.com/search?q=NoContent%20game",
                "address bar did not route words to search");
        require(browser::addressDestination("\xd0\xb8\xd0\xb3\xd1\x80\xd0\xb0 & C++")==
                "https://www.google.com/search?q=%D0%B8%D0%B3%D1%80%D0%B0%20%26%20C%2B%2B",
                "search did not encode UTF-8 and reserved characters");
        require(browser::addressDestination("youtube.com/watch?v=jNQXAC9IVRw")==
                "https://youtube.com/watch?v=jNQXAC9IVRw","address bar changed a bare web URL");
        require(browser::addressDestination("file:///C:/example.txt")=="file:///C:/example.txt",
                "restricted local URL was redirected to search");
        if(const char* absent=std::getenv("NC_BROWSER_QA_ABSENT");absent&&*absent=='1'){
            require(tool==ws.tools().end(),"optional browser is visible without files");
            std::cout<<"[BROWSER_QA] absent_pass\n";
            stage=10;
            return;
        }
        require(tool!=ws.tools().end(),"browser dock tool");
        require(tool->spec.icon=="textures/browser.png","browser dock icon asset");
        require(!ws.window(owner,"view"),"browser installed a separate window");
        require(std::none_of(world.entities().begin(),world.entities().end(),[](const auto& item){
            return item.second.owner==BrowserWorkspace::owner;
        }),"browser panel spawned before the user opened it");
        std::cout<<"[BROWSER_QA] dormant_pass\n";
    }
    if(frame==40){
        if(stage==10)return;
        ws.setActive(true);
        click(ws,18,25);
        const auto box=ws.iconRect(std::distance(ws.tools().begin(),tool));
        click(ws,box.x+20,box.y+20);
        stage=1;
    }
    if(stage<1||stage==10)return;
    require(view.browser()!=nullptr,"browser view missing");
    const auto& browser=*view.browser();
    const auto status=browser.pageStatus();
    if(stage==1&&std::getenv("NC_BROWSER_QA_MISSING_RUNTIME")&&status.find("Install the Your Browser component")!=std::string::npos){
        std::cout<<"[BROWSER_QA] runtime_notice_pass\n";
        stage=10;
        return;
    }
    require(!ws.window(owner,"view"),"browser toolbar created a separate overlay");
    const auto panel=std::find_if(world.entities().begin(),world.entities().end(),[](const auto& item){
        return item.second.owner==BrowserWorkspace::owner;
    });
    require(panel!=world.entities().end(),"browser was not spawned as a world entity");
    const auto body=panel->second;
    const auto size=body.physics.colliders.front().size;
    const auto point=[&](double x,double y){
        using doriax::Vector3;
        const auto vec=[](Position p){return Vector3(float(p.x),float(p.y),float(p.z));};
        const auto& q=body.rotation;
        const doriax::Quaternion orientation{float(q[0]),float(q[1]),float(q[2]),float(q[3])};
        const auto ray=ws.cursorRay(ws.width()*.5,ws.height()*.5);
        const auto forward=vec(ray.direction);
        const auto angledRight=vec(ws.cursorRay(ws.width()*.75,ws.height()*.5).direction);
        const auto angledDown=vec(ws.cursorRay(ws.width()*.5,ws.height()*.75).direction);
        auto right=angledRight-forward*angledRight.dotProduct(forward);
        auto down=angledDown-forward*angledDown.dotProduct(forward);
        right.normalize();down.normalize();
        const auto target=vec(body.position)+orientation*Vector3(float(x),float(y),float(size.z*.5))-vec(ray.origin);
        const double depth=target.dotProduct(forward);
        return std::pair<double,double>{
            ws.width()*(.5+.25*target.dotProduct(right)/depth*
                angledRight.dotProduct(forward)/angledRight.dotProduct(right)),
            ws.height()*(.5+.25*target.dotProduct(down)/depth*
                angledDown.dotProduct(forward)/angledDown.dotProduct(down))};
    };
    if(stage==1&&status.find("Test page")!=std::string::npos){
        static int readyFrame=frame;
        if(frame==readyFrame)std::cout<<"[BROWSER_QA] page_ready\n";
        if(frame<readyFrame+20)return;
    }
    const auto pageClick=[&](int x,int y){
        const auto offset=BrowserWorkspace::pageOffset(size,x,y);
        const auto [sx,sy]=point(offset.x,offset.y);
        click(ws,sx,sy);
    };
    const auto button=[&](Control control){
        const auto offset=BrowserWorkspace::controlOffset(size,control);
        const auto [x,y]=point(offset.x,offset.y);
        click(ws,x,y);
    };
    const auto address=[&](std::string_view value){
        button(Control::address);
        require(ws.inputFocused(),"in-world address field did not take focus");
        ws.key(D_KEY_A,true,D_MODIFIER_CONTROL);
        ws.key(D_KEY_A,false,D_MODIFIER_CONTROL);
        for(const unsigned char codepoint:value)ws.text(codepoint);
    };
    if(stage==1&&status.find("Test page")!=std::string::npos){
        click(ws,18,25);
        pageClick(72,185);
        require(ws.inputFocused(),"the first page click after expanding Q did not take focus");
        std::cout<<"[BROWSER_QA] dock_click_pass\n";
        clickedSince=frame;
        stage=14;
    }else if(stage==14&&frame>=clickedSince+8){
        if(!ws.inputFocused()){
            pageClick(72,185);
            clickedSince=frame;
            return;
        }
        ws.text(0x42f);
        ws.text(0x65e5);
        stage=2;
    }else if(stage==2&&status=="\xd0\xaf\xe6\x97\xa5"){
        std::cout<<"[BROWSER_QA] unicode_pass\n";
        ws.scroll(0,-3);
        stage=15;
    }else if(stage==15&&status=="Scrolled page"){
        ws.scroll(0,12);
        stage=16;
    }else if(stage==16&&status=="\xd0\xaf\xe6\x97\xa5"){
        std::cout<<"[BROWSER_QA] scroll_pass\n";
        pageClick(245,231);
        stage=3;
    }else if(stage==3&&status=="Second page"){
        button(Control::back);
        stage=4;
    }else if(stage==4&&browser.pageUrl()=="https://your-browser.invalid/"){
        button(Control::forward);
        stage=5;
    }else if(stage==5&&status=="Second page"){
        button(Control::back);
        stage=6;
    }else if(stage==6&&browser.pageUrl()=="https://your-browser.invalid/"){
        address("https://your-browser.invalid/second");
        ws.key(D_KEY_ENTER,true);
        ws.key(D_KEY_ENTER,false);
        stage=17;
    }else if(stage==17&&status=="Second page"){
        address("https://your-browser.invalid/");
        button(Control::go);
        stage=18;
    }else if(stage==18&&browser.pageUrl()=="https://your-browser.invalid/"){
        std::cout<<"[BROWSER_QA] world_address_pass\n";
        if(std::getenv("NC_BROWSER_SEARCH_QA")){
            address("NoContent game");
            ws.key(D_KEY_ENTER,true);ws.key(D_KEY_ENTER,false);
            stage=19;
            return;
        }
        address("https://your-browser.invalid/second");
        button(Control::go);
        stage=22;
    }else if(stage==22&&status=="Second page"){
        stage=21;
    }else if(stage==19&&browser.pageUrl().find("https://www.google.com/search?q=NoContent%20game")==0&&
             status.find("NoContent game")!=std::string::npos){
        std::cout<<"[BROWSER_QA] search_pass\n";
        address("example.com");
        button(Control::go);
        stage=20;
    }else if(stage==20&&browser.pageUrl()=="https://example.com/"&&status=="Example Domain"){
        std::cout<<"[BROWSER_QA] bare_url_pass\n";
        stage=21;
    }else if(stage==21){
        const auto [x,y]=point(size.x*.5-.022,0);
        ws.move(x,y);
        ws.button(0,true);
        ws.move(x+38,y);
        ws.button(0,false);
        const auto resized=world.get(body.id);
        require(resized&&resized->physics.colliders.front().size.x>size.x+.08,"drag width and collider were not updated");
        stage=12;
    }else if(stage==12){
        const auto [x,y]=point(0,0);
        ws.move(x,y);
        ws.key(D_KEY_E,true);
        ws.key(D_KEY_E,false);
        require(ws.held()==body.id,"Q+E did not grab the browser entity");
        carriedFrom=body.position;
        carriedSince=frame;
        carryTarget={x-78,y+4};
        stage=13;
    }else if(stage==13&&frame<carriedSince+48){
        ws.move(carryTarget.first,carryTarget.second);
    }else if(stage==13){
        const double motion=std::hypot(body.position.x-carriedFrom.x,body.position.z-carriedFrom.z);
        require(motion>.08,"browser entity did not follow the cursor");
        ws.button(1,true);ws.button(1,false);
        require(!ws.held(),"browser entity did not release");
        ws.setActive(false);
        require(!ws.inputFocused()&&world.entities().count(body.id),"Q closed or kept input in the scene");
        button(Control::close);
        require(world.entities().count(body.id),"toolbar acted while Q was closed");
        ws.setActive(true);
        std::cout<<"[BROWSER_QA] q_only_input_pass\n";
        std::cout<<"[BROWSER_QA] carry_pass metres="<<motion<<'\n';
        std::cout<<"[BROWSER_QA] history_pass\n";
        stage=7;
    }else if(stage==7&&status.find("Browser stopped")!=std::string::npos){
        button(Control::reload);
        stage=8;
    }else if(stage==8&&browser.pageUrl()=="https://your-browser.invalid/second"&&status=="Second page"){
        std::cout<<"[BROWSER_QA] recovery_pass\n";
        stage=9;
    }else if((stage==7||stage==9)&&std::filesystem::exists("native-qa-browser-close.request")){
        button(Control::close);
        require(!world.entities().count(body.id),"in-world close button");
        std::cout<<"[BROWSER_QA] close_pass\n";
        stage=10;
    }
    if(frame==1100&&(stage<7||stage>10))throw std::runtime_error("Browser QA stage "+std::to_string(stage)+": "+status);
}
void addWorkspaceFixtures(ModRegistry& mods){
    PhysicsProperties p;p.motion=BodyMotion::dynamic;p.mass=2;p.gravity=0;p.restitution=0;p.colliders={{ColliderShape::box,{}, {.5,.5,.5}}};
    require(mods.prefabs.add({"workspace_a.box","Temporary test box",p}).empty(),"prefab");
    PrefabVisual visual;visual.parts.push_back({VisualShape::box,{}, {.5,.5,.5},{.3f,.7f,.8f},""});mods.visuals.emplace("workspace_a.box",visual);
    p.motion=BodyMotion::staticBody;p.colliders={{ColliderShape::box,{}, {.2,4,4}}};require(mods.prefabs.add({"workspace_a.barrier","Temporary collision test",p}).empty(),"barrier");
    auto add=[&](const char* id,const char* script){ModManifest m;m.id=id;m.name=id;m.version="1.0.0";m.apiVersion=1;m.clientEntry="client/main.lua";m.files=std::make_shared<Script>(script);m.capabilities={"ui_overlay","world_query"};mods.ordered.push_back(std::move(m));};
    add("workspace_a",R"(
        local ws=nc.workspace
        assert(ws.window{id='left',title='Temporary mod A',x=0,y=0,width=390,height=340})
        assert(ws.widget('left',{id='notice',text='Window stays open under the dock',x=16,y=16,width=354,height=28}))
        assert(ws.widget('left',{id='field',kind='input',text='Editable text',x=16,y=64,width=300,height=32}))
        assert(ws.widget('left',{id='button',kind='button',text='Test button',x=16,y=116,width=180,height=32}))
        assert(ws.open('left'))
        assert(ws.tool{id='first',title='Temporary mod A',icon='textures/tool.png',window='left'})
        for i=1,15 do assert(ws.tool{id='extra'..i,title='Temporary action '..i,icon='+'}) end
        assert(nc.events.on('workspace:widget',function(e) if e.data.widget=='button' then assert(ws.widget('left',{id='notice',text='Button event received',x=16,y=16,width=354,height=28})) end end))
        return {}
    )");
    add("workspace_b",R"(
        local ws=nc.workspace
        assert(ws.window{id='second',title='Temporary mod B',x=420,y=84,width=310,height=220})
        assert(ws.widget('second',{id='text',text='Independent window from another mod',x=12,y=16,width=286,height=28}))
        assert(ws.tool{id='second',title='Temporary mod B',icon='=' ,window='second'})
        return {}
    )");
}
void verifyWorkspaceUI(ClientBridge& client){
    auto& ws=client.workspace();require(ws.active(),"toggle active");const auto rect=ws.windows().front().rect;
    const auto width=ws.width(),height=ws.height();
    const auto viewport=doriax::Engine::getViewRect();
    const double scaleX=viewport.getWidth()/width,scaleY=viewport.getHeight()/height;
    require(scaleX>0&&scaleY>0&&std::abs(scaleX/scaleY-1)<.003,"workspace was stretched in one axis");
    std::cout<<"[WORKSPACE_SMOKE] viewport="<<viewport.getWidth()<<'x'<<viewport.getHeight()
             <<" canvas="<<width<<'x'<<height<<" proportional_scale_and_fit=PASS\n";
    ws.viewport(300,240);
    const auto compact=ws.windows().front().rect;
    require(compact.x+compact.w<=300&&compact.y+compact.h<=240,"workspace window exceeds compact viewport");
    ws.viewport(width,height);
    const auto restored=ws.windows().front().rect;
    require(restored.x==rect.x&&restored.y==rect.y&&restored.w==rect.w&&restored.h==rect.h,"workspace window lost its normal bounds after resize");
    click(ws,20,24);require(ws.expanded(),"dock above left window");
    ws.move(20,120);for(int i=0;i<4;++i)ws.scroll(0,-8); // second mod is last, intentionally beyond initial visible area
    const auto target=ws.iconRect(ws.tools().size()-1);ws.move(target.x+20,target.y+20);require(ws.tooltip()=="Temporary mod B","tooltip for scrolled tool");
    ws.button(0,true);ws.button(0,false);client.pumpEvents();
    int count=0;for(auto& w:ws.windows())count+=w.open;require(count==2,"second window keeps first");
    for(auto& w:ws.windows())if(w.owner=="workspace_a")require(w.rect.x==rect.x&&w.rect.y==rect.y,"overlay does not move window");
    click(ws,60,164);client.pumpEvents();bool button=false;for(auto& w:ws.windows())for(auto& c:w.widgets)if(c.text=="Button event received")button=true;require(button,"Lua button callback");
    click(ws,70,112);ws.text(0x416);ws.key(259,true);ws.text('!');client.pumpEvents();
    click(ws,20,24);ws.move(20,120);for(int i=0;i<4;++i)ws.scroll(0,8);ws.move(20,78);require(!ws.tooltip().empty(),"tooltip layer");
    std::cout<<"[WORKSPACE_SMOKE] dock_overlay_second_window_scroll_tooltip_text_button=PASS\n";
}
void verifyWorkspaceNativeDock(ClientBridge& client){
    auto& ws=client.workspace();require(ws.active()&&!ws.expanded(),"native dock initial state");
    require(doriax::Engine::isIgnoreEventsHandledByUI(),"global native UI routing policy must stay enabled");
    const auto handle=ws.handleRect();
    auto nativeClick=[&]{workspaceNativeClick(handle.x+handle.w*.5,handle.y+handle.h*.5);client.pumpEvents();};
    nativeClick();require(ws.expanded(),"native mouse click swallowed before dock toggle");
    nativeClick();require(!ws.expanded(),"native mouse second click did not close dock");
    std::cout<<"[WORKSPACE_SMOKE] engine_native_mouse_dock_toggle=PASS\n";
}
void workspaceNativeClick(double logicalX,double logicalY){
    const auto view=doriax::Engine::getViewRect();
    const float x=float(view.getX()+logicalX/doriax::Engine::getCanvasWidth()*view.getWidth());
    const float y=float(view.getY()+logicalY/doriax::Engine::getCanvasHeight()*view.getHeight());
    doriax::Engine::systemMouseMove(x,y,0);doriax::Engine::systemMouseDown(D_MOUSE_BUTTON_LEFT,x,y,0);doriax::Engine::systemMouseUp(D_MOUSE_BUTTON_LEFT,x,y,0);
}
void verifyWorkspacePhysics(WorldView& view,Workspace& ws){
    // Run against the same Jolt world and collision solver used by gameplay.
    const auto savedWindows=ws.windows();
    const float savedYaw=view.yaw_,savedPitch=view.pitch_;view.yaw_=3.14159265f;view.pitch_=0;view.updateCamera();
    for(const auto& w:std::vector<WorkspaceWindow>(ws.windows()))ws.openWindow(w.owner,w.id,false);
    if(ws.expanded())click(ws,20,24);
    const auto eye=view.camera_.getPosition();auto forward=view.camera_.getTarget()-eye;forward.normalize();auto right=forward.crossProduct(view.camera_.getUp());right.normalize();
    const auto origin=eye+forward*3;const auto barrier=origin+right*.9f;
    const auto body=view.world_.spawn({"workspace_a.box",{origin.x,origin.y,origin.z},"workspace_a"});require(bool(body),"body spawn");
    const auto wall=view.world_.spawn({"workspace_a.barrier",{barrier.x,barrier.y,barrier.z},"workspace_a"});require(bool(wall),"barrier spawn");
    WorkspaceWindow covering;covering.id="left";covering.title="Temporary mod A";covering.rect={ws.width()*.5-100,ws.height()*.5-80,300,220};
    require(ws.putWindow("workspace_a",covering)&&ws.openWindow("workspace_a","left",true),"cover physical body with window");
    ws.move(ws.width()*.5,ws.height()*.5);ws.key(69,true);ws.button(0,true);ws.button(0,false);require(ws.held()==0,"window consumes grab click over real body");ws.openWindow("workspace_a","left",false);
    ws.move(ws.width()*.5,ws.height()*.5);auto hit=ws.cursorHit();require(hit.entity==body.id,"cursor ray hits actual Jolt body");
    ws.key(69,true);ws.button(0,true);ws.button(0,false);require(ws.held()==body.id,"E left grab");ws.button(0,true);ws.button(0,false);require(ws.held()==body.id,"E click retains hold");ws.key(69,false);require(ws.held()==body.id,"release E retains hold");
    ws.move(ws.width()*.78,ws.height()*.5);
    for(int i=0;i<90;++i){view.world_.update(0);ws.fixedUpdate(1./60);view.physics_.prepareFixedStep();view.scene_.getSystem<doriax::PhysicsSystem>()->fixedUpdate(1./60);view.world_.update(1./60);}
    const auto after=view.world_.get(body.id);const doriax::Vector3 shift(float(after->position.x-origin.x),float(after->position.y-origin.y),float(after->position.z-origin.z));
    const float lateral=shift.dotProduct(right);require(lateral>.18f,"cursor force moved body");require(lateral<.62f,"held body collides with static barrier");require(after->physics.isDynamic()&&after->physics.colliders.size()==1,"physical body unchanged");
    const double step=1./60;
    const float startYaw=view.yaw_,startPitch=view.pitch_;
    ws.move(ws.width()*.5,ws.height()*.5);
    view.updateWorkspaceCarryLook(float(step));
    require(view.yaw_==startYaw&&view.pitch_==startPitch,"center leaves carry camera still");
    ws.move(ws.width()-1,1);
    view.updateWorkspaceCarryLook(float(step));
    require(view.yaw_<startYaw&&view.pitch_>startPitch,"screen edges turn held-object camera right and up");
    ws.move(ws.width(),ws.height()*.5);
    const auto baseTurn=ws.carryLook(step).first;
    ws.addCarryMouseDelta(5,0);
    const auto slowTurn=ws.carryLook(step).first;
    ws.addCarryMouseDelta(35,0);
    const auto fastTurn=ws.carryLook(step).first;
    require(baseTurn>0&&slowTurn>baseTurn&&fastTurn>slowTurn,"outward mouse speed accelerates edge turn");
    double settled=0;
    for(int i=0;i<75;++i)settled=ws.carryLook(step).first;
    require(settled>0&&std::abs(settled-baseTurn)<.005,"still mouse keeps the base edge turn");
    ws.move(ws.width()*.5,ws.height()*.5);
    ws.addCarryMouseDelta(80,0);
    require(ws.carryLook(step).first==0,"raw mouse does not turn away from an edge");
    std::cout<<"[WORKSPACE_SMOKE] raw_speed_boost_and_stationary_edge=PASS\n";
    view.yaw_=startYaw;view.pitch_=startPitch;view.updateCamera();

    view.world_.remove(wall.id);
    view.world_.update(0);
    ws.move(ws.width()*.5,ws.height()*.5);
    const auto startPlayer=view.playerContext().position;
    const auto startObject=view.world_.get(body.id)->position;
    doriax::Engine::systemKeyDown(D_KEY_W,false,0);
    for(int i=0;i<24;++i){
        view.world_.update(0);
        ws.fixedUpdate(step);
        view.fixedUpdatePlayer(float(step));
        view.scene_.getSystem<doriax::PhysicsSystem>()->fixedUpdate(step);
        view.world_.update(step);
        view.updateCamera();
    }
    doriax::Engine::systemKeyUp(D_KEY_W,false,0);
    require(view.playerContext().position.z<startPlayer.z-.45,"W walks while carrying with the cursor free");
    require(ws.held()==body.id&&view.world_.get(body.id)->position.z<startObject.z-.15,"held object follows player while walking");
    ws.setActive(false);require(ws.held()==0,"Q safely drops");ws.setActive(true);
    ws.move(ws.width()-1,1);
    view.updateWorkspaceCarryLook(float(step));
    require(view.yaw_==startYaw&&view.pitch_==startPitch,"no edge turn after dropping");
    doriax::Engine::systemKeyDown(D_KEY_W,false,0);
    require(view.playerContext().wish.z==0,"workspace blocks walking without a held object");
    doriax::Engine::systemKeyUp(D_KEY_W,false,0);
    ws.move(ws.width()*.63,ws.height()*.5);
    require(ws.cursorHit().entity!=body.id,"deferred furniture test misses exact cursor ray");
    require(!ws.grabNearbyOwned("workspace_b",body.id),"nearby grab enforces ownership");
    require(ws.grabNearbyOwned("workspace_a",body.id)&&ws.held()==body.id,"nearby furniture still grabbed after a cursor miss");
    ws.drop();
    std::cout<<"[WORKSPACE_SMOKE] deferred_furniture_grab=PASS\n";
    view.world_.remove(body.id);view.world_.update(0);require(ws.selected()==0,"removed selection cleared");
    std::cout<<"[WORKSPACE_SMOKE] carry_edge_look_walk_and_drop=PASS\n";
    view.yaw_=savedYaw;view.pitch_=savedPitch;view.updateCamera();
    for(const auto& w:savedWindows)ws.putWindow(w.owner,w);
    ws.openWindow("workspace_a","left",true);ws.openWindow("workspace_b","second",true);
    for(int i=1;i<=15;++i)ws.removeTool("workspace_a","extra"+std::to_string(i));
    click(ws,20,24);const auto icon=ws.iconRect(0);ws.move(icon.x+20,icon.y+20); // compact two-icon capture after testing overflow
    std::cout<<"[WORKSPACE_SMOKE] real_Jolt_cursor_ray_spring_force_collision_Q_drop_remove=PASS lateral="<<lateral<<'\n';
}
void verifyWorkspaceCleanup(WorldView& view){
    require(view.workspaceView_&&view.workspaceView_->resourceCount()==0,"renderer window/icon resources released");
    require(!doriax::TextureDataPool::get("workspace:workspace_a:first:textures/tool.png")&&!doriax::TexturePool::get("workspace:workspace_a:first:textures/tool.png"),"icon pixels and GPU texture released");
    std::cout<<"[WORKSPACE_SMOKE] renderer_resources_icon_CPU_GPU_cleanup=PASS\n";
}
}
