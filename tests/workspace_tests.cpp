#include "client/ClientBridge.h"
#include "doriax/WorkspaceMotion.h"
#include "doriax/WorkspaceGlass.h"
#include <iostream>
#include <stdexcept>
#include <cmath>

namespace {
int checks=0;
void check(bool value,const char* message){++checks;if(!value)throw std::runtime_error(message);}
class Script final:public nc::ModFileSystem {
    std::string script_,source_="workspace-contract";
public:
    explicit Script(std::string s):script_(std::move(s)){}
    bool exists(const std::string&)const override{return true;}
    std::vector<std::uint8_t> readBytes(const std::string&)const override{return {script_.begin(),script_.end()};}
    std::vector<std::string> files()const override{return {"client/main.lua"};}
    const std::string& source()const override{return source_;}
};
class Physics final:public nc::PhysicsBackend {
public:
    std::map<nc::EntityId,nc::PhysicsState> state;
    int teleports=0,impulses=0;double maxImpulse=0;
    void create(nc::EntityId id,const nc::PhysicsProperties&,const nc::PhysicsState& s)override{state[id]=s;}
    void remove(nc::EntityId id)override{state.erase(id);}
    nc::PhysicsState read(nc::EntityId id)const override{return state.at(id);}
    void teleport(nc::EntityId id,nc::Position p)override{++teleports;state.at(id).position=p;}
    void impulse(nc::EntityId id,nc::Position p)override{++impulses;maxImpulse=std::max(maxImpulse,std::sqrt(p.x*p.x+p.y*p.y+p.z*p.z));auto& v=state.at(id).velocity;v.x+=p.x/2;v.y+=p.y/2;v.z+=p.z/2;}
    void velocity(nc::EntityId,nc::Position)override{throw std::runtime_error("hold changed velocity directly");}
    void wake(nc::EntityId)override{}
    std::vector<nc::PhysicsContact> takeContacts()override{return {};}
};
void click(nc::Workspace& ws,double x,double y){ws.move(x,y);ws.button(0,true);ws.button(0,false);}
}
int main(){try{
    nc::PrefabRegistry prefabs;nc::PhysicsProperties p;p.motion=nc::BodyMotion::dynamic;p.mass=2;
    check(prefabs.add({"fixture.box","Box",p}).empty(),"prefab");Physics physics;nc::World world(prefabs);world.attachPhysics(physics);nc::ClientBridge client(world);auto& ws=client.workspace();
    {
        nc::motion::Spring low,high,variable;
        for(int i=0;i<3;++i)low.advance(1,nc::motion::pane,1.f/30,true);
        for(int i=0;i<24;++i)high.advance(1,nc::motion::pane,1.f/240,true);
        for(float t:{.001f,.032f,.05f,.017f})variable.advance(1,nc::motion::pane,t,true);
        check(std::abs(low.x-high.x)<1e-5&&std::abs(low.x-variable.x)<1e-5,"FPS-independent opening");
        const auto start=high;
        high.advance(0,nc::motion::pane,0,true);
        check(high.x==start.x&&high.velocity==start.velocity,"reversal preserves velocity");
        for(int i=0;i<100;++i){
            high.advance(float(i%2),nc::motion::pane,.013f,true);
            check(high.x>=0&&high.x<=1,"spam never overshoots");
        }
        check(!high.advance(0,nc::motion::pane,.001f,false)&&!high.x&&!high.velocity,"reduced motion");
        nc::WorkspaceGlass glass;
        glass.begin(1000,562,2);
        for(int i=0;i<64;++i)glass.add(float(i),0,100,100,7,1,1,0);
        check(glass.data[3]==10&&glass.data[4]==54,"bounded backdrop keeps front surfaces");
        glass.begin(1000,562,0);glass.add(0,0,100,100,7,1,1,0);
        check(!glass.data[3],"legacy requests no backdrop");
        nc::Workspace trial(world);trial.viewport(1000,562);
        nc::WorkspaceWindow panel;panel.id="one";panel.title="First";panel.rect={100,100,300,200};
        trial.putWindow("studio",panel);trial.putTool("studio",{"tool","First","F","one",{}});
        trial.setActive(true);trial.openWindow("studio","one",true);
        click(trial,320,115);
        check(trial.expanded()&&trial.window("studio","one")->minimized&&trial.focus().empty(),"minimize to linked tool");
        const auto icon=trial.iconRect(0);click(trial,icon.x+5,icon.y+5);
        check(!trial.window("studio","one")->minimized&&!trial.focus().empty(),"restore from dock");
    }
    const char* source=R"(
        assert(nc.workspace.window{id='left',title='Left',x=0,y=0,width=480,height=360})
        assert(nc.workspace.widget('left',{id='field',kind='input',text='',x=20,y=60,width=160,height=30}))
        assert(nc.workspace.open('left'))
        assert(nc.workspace.tool{id='one',title='First tool',icon='A',window='left'})
        assert(nc.workspace.register_interaction('inspect'))
        assert(nc.workspace.activate_interaction('inspect'))
        assert(nc.events.on('workspace:cursor',function(e) assert(nc.workspace.select(e.data.entity)) end))
        assert(nc.events.on('workspace:widget',function(e) assert(e.data.window=='left') end))
        return {}
    )";
    check(client.loadMod("first",Script(source),"main.lua",{},{"ui_overlay","world_query"}).empty(),"Lua first mod registration");
    check(client.loadMod("second",Script(R"(
        assert(nc.workspace.window{id='right',title='Second',x=510,y=70,width=280,height=240})
        assert(nc.workspace.tool{id='two',title='Second tool',icon='B',window='right'})
        for i=1,14 do assert(nc.workspace.tool{id='extra'..i,title='Extra '..i,icon='+'}) end
        local value,err=nc.workspace.open('left');assert(value==nil and err=='workspace_rejected')
        local q,e=nc.workspace.cursor_hit();assert(q==nil and e=='capability_required')
        return {}
    )"),"main.lua",{},{"ui_overlay"}).empty(),"Lua second mod and ownership");
    check(client.loadMod("denied",Script("local x,e=nc.workspace.window{id='bad',title='Bad'};assert(x==nil and e=='capability_required');return {}"),"main.lua").empty(),"capability required");
    check(ws.windows().size()==2&&ws.tools().size()==16,"registered resources");
    ws.viewport(1280,720);ws.setActive(true);check(ws.active(),"enter");
    const auto original=ws.windows().front().rect;
    click(ws,20,24);check(ws.expanded(),"dock opens above covering window");
    ws.move(20,110);check(ws.tooltip()=="Second tool","tooltip above window");
    click(ws,20,110);check(!ws.expanded(),"tool collapses dock");
    int open=0;for(auto& w:ws.windows())open+=w.open;
    check(open==2,"second opens without closing first");
    for(auto& w:ws.windows())if(w.owner=="first")check(w.rect.x==original.x&&w.rect.y==original.y,"dock preserves position");
    click(ws,20,24);const auto before=ws.iconRect(0).y;ws.move(20,130);ws.scroll(0,-5);check(ws.iconRect(0).y<before,"dock scroll");
    const auto scrolled=ws.iconRect(0).y;ws.move(600,180);ws.scroll(0,2);check(ws.iconRect(0).y==scrolled,"window wheel not stolen");
    click(ws,1000,500);check(!ws.expanded(),"outside dismiss consumes click");
    click(ws,110,104);ws.text(0x416);check(ws.windows().back().widgets.front().text=="Ж","UTF-8 text routed to focused field");
    ws.key(259,true);check(ws.windows().back().widgets.front().text.empty(),"UTF-8 backspace removes complete codepoint");
    ws.text('X');ws.setActive(false);ws.setActive(true);check(ws.windows().back().widgets.front().text=="X","toggle preserves input/window state");
    ws.move(150,16);ws.button(0,true);ws.move(230,80);ws.button(0,false);check(ws.windows().back().rect.x==80&&ws.windows().back().rect.y==64,"drag");
    ws.viewport(640,360);for(const auto& w:ws.windows())check(w.rect.x>=0&&w.rect.x+w.rect.w<=640&&w.rect.y+w.rect.h<=360,"resize clamp");
    ws.viewport(1280,720);ws.openWindow("first","left",false);ws.openWindow("second","right",false);
    auto spawn=world.spawn({"fixture.box",{0,1,3},"first"});check(bool(spawn),"spawn body");
    ws.cursorRay=[](double x,double){return nc::CursorRay{{0,1,0},{(x-640)/1000,0,1}};};
    ws.raycast=[&](nc::Position,nc::Position,double,nc::EntityId ignored){return ignored?nc::AimHit{}:nc::AimHit{true,spawn.id,{0,1,2.75},2.75,{0,0,-1}};};
    click(ws,640,400);client.pumpEvents();check(ws.selected()==spawn.id,"registered cursor action selects through Lua API");
    ws.move(640,400);ws.key(69,true);ws.button(0,true);ws.button(0,false);check(ws.held()==spawn.id,"E left grab");
    ws.key(69,false);check(ws.held()==spawn.id,"release E keeps hold");ws.move(900,400);ws.fixedUpdate(1./60);
    check(physics.impulses==1&&physics.teleports==0&&physics.maxImpulse<=50,"bounded authoritative impulse without teleport");
    ws.setActive(false);check(!ws.held(),"Q exit drops");ws.setActive(true);
    ws.move(640,400);ws.key(69,true);ws.button(0,true);ws.button(0,false);check(ws.held()!=0,"regrab");
    world.remove(spawn.id);check(ws.held()==0&&ws.selected()==0,"removal clears hold and selection");
    ws.openWindow("first","left",true);click(ws,20,24);ws.move(25,110);ws.key(69,true);click(ws,25,110);check(ws.held()==0,"UI does not grab world");
    const auto subscriptions=client.events().subscriptionCount();check(subscriptions>=2,"registered callbacks");
    client.disableMod("first","test","test","cleanup");client.disableMod("second","test","test","cleanup");
    check(ws.windows().empty()&&ws.tools().empty()&&client.events().subscriptionCount()==0,"unload removes all resources and handlers");
    check(!ws.activateInteraction("first","inspect"),"interaction removed");
    ws.setActive(true);click(ws,20,24);check(ws.expanded()&&ws.tooltip()=="No tools enabled in this session","empty dock opens with an explanation");click(ws,20,24);
    check(client.loadMod("roundtrip",Script(R"(
        local w=nc.workspace
        assert(w.window{id='one',title='First'})
        assert(w.open('one'))
        assert(w.widget('one',{id='label',text='Content'}))
        assert(w.remove_widget('one','label'))
        assert(w.tool{id='tool',title='Tool',icon='+'})
        assert(w.remove_tool('tool'))
        assert(w.window{id='one',title='Updated',width=400})
        assert(w.close('one'))
        assert(w.destroy('one'))
        assert(not w.open('one'))
        assert(not w.window{id='invalid id',title='Invalid'})
        assert(not w.tool{id='invalid',title='Invalid',icon='textures/../escape.png'})
        assert(nc.events.declare('integer'))
        assert(nc.events.on('custom:integer',function(e) assert(math.type(e.data.entity)=='integer' and e.data.entity==9007199254740993) end))
        assert(nc.events.emit('custom:integer',{entity=9007199254740993}))
        return {}
    )"),"main.lua",{},{"ui_overlay"}).empty(),"Lua update/remove/destroy and invalid path contracts");
    check(ws.windows().empty()&&ws.tools().empty(),"explicit removal released resources");
    client.pumpEvents();check(client.isEnabled("roundtrip"),"64 bit entity IDs survive event delivery exactly");
    client.shutdown();world.detachPhysics();check(client.memoryUsed()==0,"Lua references freed");
    std::cout<<"[WORKSPACE] "<<checks<<" checks PASS\n";return 0;
}catch(const std::exception& e){std::cerr<<"[WORKSPACE] FAIL "<<e.what()<<'\n';return 1;}}

