#include "session/SessionStore.h"
#include "client/ClientBridge.h"
#include <iostream>
#include <fstream>
#include <algorithm>
#include <cmath>
namespace {
int count=0;void check(bool b,const char* text){if(!b)throw std::runtime_error(text);++count;}
template<class F>void rejects(F f,const char* text){try{f();}catch(const std::exception&){++count;return;}throw std::runtime_error(text);}
struct Script: nc::ModFileSystem{
    std::string text,origin="platform-fixture";explicit Script(std::string s):text(std::move(s)){}
    bool exists(const std::string&)const override{return true;}std::vector<std::uint8_t> readBytes(const std::string&)const override{return {text.begin(),text.end()};}std::vector<std::string> files()const override{return {};};const std::string& source()const override{return origin;}
};
void verifyPiercerTiming(const nc::ModRegistry& catalog){
    const auto mod=std::find_if(catalog.ordered.begin(),catalog.ordered.end(),[](const auto& m){return m.id=="ultrakill";});
    check(mod!=catalog.ordered.end(),"Piercer timing fixture uses the real installed mod");
    nc::World world(catalog.prefabs);nc::ClientBridge bridge(world);nc::GameplayHost host;nc::PlayerContext input;
    input.eye={0,1.8,0};input.direction={0,0,-1};input.grounded=true;
    double time=0,gravity=0;std::vector<double> animations,flashes,muzzleLights,sounds,rays;std::vector<std::string> clips;nc::Position velocity;
    host.player=[&]{return input;};host.motion=[](const std::string&,double,double,double){return true;};
    host.controller=[&](const std::string&,double g){gravity=g;return true;};host.velocity=[&](const std::string&,nc::Position v){velocity=v;input.velocity=v;return true;};
    host.equip=[](const std::string&,const std::string&){return true;};host.slot=[](const std::string&,const std::string&,const std::string&){return true;};
    host.hud=[](const std::string&,const std::string&){return true;};host.widget=[](const std::string&,const nc::HudUpdate&){return true;};
    host.label=[](const std::string&,const nc::OverlayLabel&){return true;};host.zoom=[](const std::string&,double){return true;};
    host.animation=[&](const std::string&,const std::string&,const std::string& clip){if(clip=="fire"||clip=="alternate"){animations.push_back(time);clips.push_back(clip);}return true;};
    host.effect=[&](const std::string&,const std::string& kind,nc::Position,nc::Position){if(kind=="flash")flashes.push_back(time);if(kind=="revolver_muzzle")muzzleLights.push_back(time);return true;};
    host.sound=[&](const std::string&,const std::string& resource,double){if(resource=="audio/revolver.wav")sounds.push_back(time);return true;};
    host.rayFrom=[&](nc::Position p,nc::Position d,double range,nc::EntityId){rays.push_back(time);return nc::AimHit{false,0,{p.x+d.x*range,p.y+d.y*range,p.z+d.z*range},range};};
    host.beam=[](const std::string&,const nc::BeamEffect&){return true;};bridge.setGameplayHost(std::move(host));
    check(bridge.loadMod(mod->id,*mod->files,mod->clientEntry,{},mod->capabilities,nc::validatedOptions(*mod)).empty(),"actual ULTRAKILL Lua loads for timing regression");
    auto key=[&](const char* k){bridge.keyEvent(k,true);bridge.keyEvent(k,false);};
    auto step=[&](int n){for(int i=0;i<n;++i){time+=.01;check(bridge.fixedUpdate(.01).empty()&&bridge.isEnabled("ultrakill"),"timing fixture stays enabled");check(bridge.update(.01).empty(),"render update resets the per-frame command budget");}};
    key("V");input.primary=true;step(150);input.primary=false;
    check(animations.size()==4,"held primary fires four times in 1.5 seconds");
    for(std::size_t i=1;i<animations.size();++i)check(std::abs(animations[i]-animations[i-1]-.49)<1e-8,"Piercer primary interval is 0.49 seconds");
    key("R");input.secondary=true;step(55);input.secondary=false;step(1);
    check(clips.back()=="alternate","release of charged secondary selects alternate animation");const auto charged=animations.back();const auto shots=animations.size();
    input.primary=true;step(249);check(animations.size()==shots,"charged shot blocks primary for the full 2.5 seconds");
    step(1);check(animations.size()==shots+1&&std::abs(animations.back()-charged-2.5)<1e-8,"primary resumes at 2.5 seconds after charged shot");
    input.primary=false;key("R");input.secondary=true;step(55);input.secondary=false;step(1);
    const auto secondCharge=animations.back();const auto before=animations.size();input.secondary=true;step(249);input.secondary=false;step(1);
    check(animations.size()==before+1&&clips.back()=="alternate"&&std::abs(animations.back()-secondCharge-2.5)<1e-8,"charged-to-charged interval also respects 2.5 seconds");
    check(flashes.empty()&&muzzleLights==animations,"primary and charged Piercer use synchronized light impulses instead of explosion flashes");
    check(animations==sounds&&animations==rays,"each shot starts animation, sound and hitscan on the same update");
    input.primary=false;input.secondary=false;key("R");
    auto course=[&](double x,double z){const auto length=std::hypot(velocity.x,velocity.z);check(length>14.39&&length<14.41,"steering preserves slide speed");check(std::abs(velocity.x/length-x)<1e-8&&std::abs(velocity.z/length-z)<1e-8,"slide direction stays at the requested fixed angle");};
    const double angle=15*3.14159265358979323846/180,s=std::sin(angle),c=std::cos(angle);
    input.crouched=true;input.direction={0,0,-1};input.velocity={0,0,-14.4};input.wish={0,0,-1};step(1);course(0,-1);
    input.wish={1,0,0};step(1);course(s,-c);step(60);course(s,-c);
    input.wish={-1,0,0};step(1);course(-s,-c);step(60);course(-s,-c);
    input.wish={-std::sqrt(.5),0,-std::sqrt(.5)};step(1);course(-s,-c);
    input.wish={};step(1);course(0,-1);
    input.wish={0,0,-1};step(1);course(0,-1); // W or simultaneous A+D: no lateral input.
    input.wish={0,0,1};step(1);course(0,-1); // S cannot reverse an ongoing slide.
    input.direction={1,0,0};input.wish={};step(1);course(0,-1); // Looking around does not turn the course.
    input.wish={0,0,1};step(1);course(s,-c); // D remains D after camera yaw.
    input.crouched=false;input.direction={0,0,-1};input.wish={1,0,0};step(30);
    check(velocity.x>10.7&&velocity.x<10.9&&std::abs(velocity.z)<.01,"releasing Ctrl restores WASD at 1.35 times the previous movement speed");
    input.velocity={14.4,0,0};input.direction={1,0,0};input.wish={1,0,0};input.crouched=true;step(1);course(1,0);
    input.wish={0,0,1};step(1);course(c,s); // A fresh slide captures its own course.
    std::cout<<"PASS slide A/D +/-15 degrees, no accumulated rotation, release/re-entry and camera independence\n";
    input.crouched=false;input.wish={};input.velocity={};input.grounded=true;input.jump=false;step(1);input.jump=true;step(1);
    const double previousHeight=9.3*9.3*1.7/(2*24);
    check(gravity==24&&std::abs((velocity.y*velocity.y/(2*gravity))/previousHeight-1.3)<1e-8,"ground jump height increases another 1.3 times without changing gravity");
    input.grounded=false;input.jump=false;input.velocity={0,-2,0};input.wallNormal={};step(20);input.jump=true;step(1);
    check(velocity.y==-2,"higher jump does not introduce an air jump");
    input.jump=false;input.wallNormal={1,0,0};step(1);input.jump=true;step(1);
    check(gravity==24&&std::abs((velocity.y*velocity.y/(2*gravity))/previousHeight-1.3)<1e-8,"wall jump uses the same increased height");
    std::cout<<"PASS jump height additional x1.3 and movement x1.35, gravity unchanged and no double jump\n";
    input={};input.eye={0,1.8,0};input.direction={0,0,-1};input.grounded=true;input.wish={0,0,-1};key("R");
    input.sprint=true;step(3);input.jump=true;step(1);
    check(std::abs(velocity.z+29.7)<1e-7&&velocity.y>13,"Shift before Space launches dash jump");
    input.grounded=false;input.jump=false;step(70);
    check(std::abs(std::hypot(velocity.x,velocity.z)-29.7)<1e-7,"holding W preserves dash-jump speed mid-flight");
    input.wish={};step(70);check(std::abs(std::hypot(velocity.x,velocity.z)-29.7)<1e-7,"releasing movement retains airborne momentum");
    input.wish={1,0,0};step(20);check(velocity.x>0&&std::abs(std::hypot(velocity.x,velocity.z)-29.7)<1e-7,"dash jump allows gentle air steering without braking");
    input.grounded=true;input.velocity={velocity.x,0,velocity.z};input.wish={0,0,-1};step(1);step(49);
    check(std::abs(std::hypot(velocity.x,velocity.z)-29.7)<1e-7,"fast landing retains horizontal speed for 0.49 seconds");
    step(1);check(std::hypot(velocity.x,velocity.z)<29.7,"ground drag resumes at the 0.5 second deadline");step(30);
    check(std::abs(velocity.z+10.8)<.01&&std::abs(velocity.x)<.01,"landing restores normal ground movement");
    input.sprint=false;input.jump=false;input.velocity={};key("R");step(1);
    input.sprint=true;step(1);input.sprint=false;step(3);input.jump=true;step(1);
    check(std::abs(velocity.z+29.7)<1e-7&&velocity.y>13,"tapped Shift then Space still triggers ordered dash jump");
    input.sprint=false;input.jump=false;input.velocity={};key("R");step(1);
    input.sprint=true;input.jump=true;step(1);check(std::hypot(velocity.x,velocity.z)<11,"simultaneous Shift and Space do not trigger ordered dash jump");
    input.grounded=false;step(1);check(velocity.y>13,"normal jump is not cancelled by remaining dash timer");
    input.sprint=false;input.jump=false;input.grounded=true;input.velocity={};key("R");step(1);
    input.jump=true;step(1);input.grounded=false;input.sprint=true;step(1);input.jump=false;step(1);input.jump=true;step(1);
    check(velocity.y==0,"Space then Shift cannot create an extra midair jump");
    std::cout<<"PASS ordered dash jump, airborne inertia, steering, landing and reverse-input rejection\n";
    auto land=[&](double horizontal,double mass=72){
        input={};input.eye={0,1.8,0};input.direction={0,0,-1};input.mass=mass;input.grounded=false;input.velocity={0,-3,-horizontal};key("R");step(12);
        input.grounded=true;input.velocity.y=0;step(1);
    };
    land(30);double energy=(30*30-10.8*10.8)*.5;
    for(int hop=0;hop<4;++hop){
        step(20);input.jump=true;step(1);energy*=.75;
        const double expected=std::sqrt(10.8*10.8+2*energy);
        check(std::abs(std::hypot(velocity.x,velocity.z)-expected)<1e-7&&velocity.y>13,"each timed hop spends 25 percent of excess kinetic energy");
        input.grounded=false;input.jump=false;input.velocity.y=-3;step(20);
        check(std::abs(std::hypot(velocity.x,velocity.z)-expected)<1e-7,"spent inertia remains stable during flight");
        input.grounded=true;input.velocity.y=0;step(1);
        check(std::abs(std::hypot(velocity.x,velocity.z)-expected)<1e-7,"landing does not refill energy lost on the previous hop");
    }
    land(30,38);input.jump=true;step(1);
    check(std::abs(std::hypot(velocity.x,velocity.z)-std::sqrt(10.8*10.8+.75*(900-10.8*10.8)))<1e-7,"inertia energy is independent of player mass");
    land(10.8);check(std::hypot(velocity.x,velocity.z)<10,"ordinary walking jump does not charge landing inertia");
    land(30);step(10);input.velocity={0,0,-4};input.jump=true;step(1);
    check(std::hypot(velocity.x,velocity.z)<4,"collision-lost speed is never restored by a stored charge");
    land(30);step(80);input.jump=true;step(1);
    check(std::hypot(velocity.x,velocity.z)<.01,"late jumps cannot recover expired landing inertia");
    land(30);input.cursor=true;step(1);input.cursor=false;step(1);
    check(std::hypot(velocity.x,velocity.z)<25,"cursor mode cancels landing inertia");
    std::cout<<"PASS landing inertia 0.5 seconds, geometric energy loss per hop, no refill or collision speed resurrection\n";
    bridge.shutdown();std::cout<<"PASS Piercer 0.49s / charged 2.5s, animation/sound/hit synchronization with transient muzzle light\n";
}
}
int main(){try{
    auto catalog=nc::ModRegistry::load(NC_TEST_MODS,true);
    auto get=[&](const char* id)->const nc::ModManifest&{auto it=std::find_if(catalog.ordered.begin(),catalog.ordered.end(),[&](const nc::ModManifest& m){return m.id==id;});if(it==catalog.ordered.end())throw std::runtime_error("missing bundled mod");return *it;};
    const auto& collision=get("collision");auto options=nc::validatedOptions(collision,{{"auto_fuse",false},{"power",300.0}});
    check(!std::get<bool>(options.at("auto_fuse"))&&std::get<double>(options.at("power"))==300&&std::get<double>(options.at("radius"))==6,"defaults and typed overrides");
    rejects([&]{nc::validatedOptions(collision,{{"power",9999.0}});},"out of range rejected");rejects([&]{nc::validatedOptions(collision,{{"power",true}});},"type mismatch rejected");rejects([&]{nc::validatedOptions(collision,{{"unknown",2.0}});},"unknown setting rejected");
    nc::ModManifest choice;choice.id="choice";choice.settings.push_back({"style","Style","choice",std::string("a"),0,0,{"a","b"}});
    check(std::get<std::string>(nc::validatedOptions(choice,{{"style",std::string("b")}}).at("style"))=="b","choice override");rejects([&]{nc::validatedOptions(choice,{{"style",std::string("c")}});},"unknown choice rejected");
    const std::string base=R"({"id":"safe","version":"1.0.0","apiVersion":1,"dependencies":[],"content":[],"clientEntry":"client/main.lua","capabilities":["native_memory"]})";
    rejects([&]{nc::parseManifest(base);},"unsupported capability rejected at manifest boundary");
    auto conflict=catalog;conflict.ordered[0].conflicts={"physics"};rejects([&]{nc::SessionStore::resolveMods(conflict,{conflict.ordered[0].id,"physics"});},"asymmetric conflicts rejected");
    auto deps=catalog;deps.ordered[0].dependencies={"physics"};auto selected=nc::SessionStore::resolveMods(deps,{deps.ordered[0].id});check(selected.size()==2,"dependency included");check(nc::disableSelection(deps,selected,"physics").empty(),"disabling provider removes selected consumers");
    nc::ModManifest source;source.source="C:/mods/x";check(nc::modSourceKind(source)=="Folder","folder type");source.source="pack.zip!/";check(nc::modSourceKind(source)=="ZIP","solo ZIP type");source.source="pack.zip!/mods/a/";check(nc::modSourceKind(source)=="Modpack","modpack type");
    const auto root=std::filesystem::current_path()/"mod-platform-fixture";std::filesystem::remove_all(root);nc::SessionStore store(root);
    store.saveModProfile({true,{"collision"},{{"collision",options}}});auto profile=store.modProfile();check(profile.configured&&profile.enabled==std::vector<std::string>{"collision"}&&!std::get<bool>(profile.options.at("collision").at("auto_fuse")),"profile persists false settings");
    nc::Session session;session.name="Per-session options";session.mods={"collision"};session.modOptions=profile.options;store.save(session);check(std::get<double>(store.read(session.id).modOptions.at("collision").at("power"))==300,"session options roundtrip");
    {std::ofstream f(root/"diagnostics.jsonl");f<<nc::diagnosticJson({"broken","entry","syntax_error","bad Lua","broken/client/main.lua","broken",12})<<"\n{";}
    auto errors=nc::readModDiagnostics(root/"diagnostics.jsonl");check(errors.size()==2&&errors[0].line==12&&errors[1].type=="partial_log","diagnostics preserve location and tolerate partial writes");
    nc::World world(catalog.prefabs);auto prop=world.spawn({"playground.cube",{},"playground"});check(bool(prop),"foreign fixture created");nc::ClientBridge bridge(world);nc::Position impulse;int impulseCalls=0;std::string notice;
    bridge.setGameplayHost({[]{return nc::PlayerContext{{0,1.8,3},{0,0,-1},{0,.95,3},{},72,false};},[&](double d){return nc::AimHit{true,prop.id,{0,1,0},d*.5};},[&](nc::Position p){impulse=p;++impulseCalls;},[&](const std::string& s){notice=s;}});
    auto load=[&](const char* id,const std::string& text,const std::vector<std::string>& caps={},const nc::ModOptions& config={}){return bridge.loadMod(id,Script(text),"client/main.lua",{},caps,config);};
    check(load("unprivileged",R"(
        local a,b=nc.get_entity(1);assert(a==nil and b=='forbidden')
        a,b=nc.world.raycast(3);assert(a==nil and b=='capability_required')
        a,b=nc.player.apply_impulse(0,100,0);assert(a==nil and b=='capability_required')
        a,b=nc.player.configure_motion(8,18,1);assert(a==nil and b=='capability_required')
        a,b=nc.player.set_velocity(0,1,0);assert(a==nil and b=='capability_required')
        a,b=nc.ui.label('intro','hello','bottom_left',5,1);assert(a==nil and b=='capability_required')
        a,b=nc.ui.equip_model('other.gun');assert(a==nil and b=='capability_required')
        a,b=nc.ui.meter('status','Ready','bottom_left',1,1,1,0);assert(a==nil and b=='capability_required')
        a,b=nc.ui.effect('flash',0,1,0,1,1,1);assert(a==nil and b=='capability_required')
        a,b=nc.world.spherecast_from(0,1,0,0,0,-1,2,.1);assert(a==nil and b=='capability_required')
        a,b=nc.ui.projectile('p','reader.model',0,1,0,0,0,-1);assert(a==nil and b=='capability_required')
        a,b=nc.ui.emit_smoke('right','Breech','textures/smoke.png',1,1,1);assert(a==nil and b=='capability_required')
        assert(nc.player.get_state().mass==72);return {}
    )").empty(),"default ownership and player capability enforced");
    check(load("reader",R"(
        assert(nc.get_entity(1).mass==16)
        local ray=assert(nc.world.raycast(6));assert(ray.hit and ray.entity==1 and ray.distance==3)
        local ids=assert(nc.world.query_radius(0,0,0,4));assert(#ids==1 and ids[1]==1)
        local a,b=nc.remove(1);assert(a==nil and b=='forbidden')
        a,b=nc.set_color(1,1,0,0);assert(a==nil and b=='forbidden')
        a,b=nc.set_velocity(1,1,0,0);assert(a==nil and b=='forbidden')
        a,b=nc.world.raycast(999);assert(a==nil and b=='invalid_distance');return {}
    )",{"world_query"}).empty(),"query capability exposes copies without foreign writes");
    check(load("tool",R"(
        local a,b=nc.set_velocity(1,1,0,0);assert(a==nil and b=='physics_unavailable')
        a,b=nc.set_position(1,1,0,0);assert(a==nil and b=='forbidden')
        assert(nc.player.apply_impulse(0,100,0))
        a,b=nc.player.apply_impulse(0,1001,0);assert(a==nil and b=='invalid_impulse')
        assert(nc.settings.get('power')==300 and nc.settings.get('auto_fuse')==false)
        a,b=nc.ui.notify(string.char(255));assert(a==nil and b=='invalid_message')
        a,b=nc.world.raycast(1e-100);assert(a==nil and b=='invalid_distance')
        a,b=nc.world.raycast_direction(0,0,0,5);assert(a==nil and b=='invalid_ray')
        a,b=nc.world.raycast_direction(0,0,1,17);assert(a==nil and b=='invalid_ray')
        assert(nc.ui.notify('ready'));return {}
    )",{"world_physics","player_impulse"},options).empty(),"physics grants remain limited, settings and notifications public");
    check(impulseCalls==1&&impulse.y==100&&notice=="tool: ready","host commands route once");
    int labels=0,reset=0,velocities=0,models=0,cleanups=0,effects=0;nc::OverlayLabel lastLabel;
    nc::GameplayHost extended;
    extended.motion=[&](const std::string&,double s,double,double){if(s==0)++reset;return true;};
    extended.velocity=[&](const std::string&,nc::Position){++velocities;return true;};
    extended.label=[&](const std::string&,const nc::OverlayLabel& l){++labels;lastLabel=l;return true;};
    extended.equip=[&](const std::string&,const std::string&){++models;return true;};
    extended.effect=[&](const std::string&,const std::string&,nc::Position,nc::Position){++effects;return true;};
    extended.cleanup=[&](const std::string&){++cleanups;};bridge.setGameplayHost(extended);
    check(load("overlay",R"(
        local a,b=nc.player.configure_motion(16,18,1);assert(a==nil and b=='invalid_motion')
        assert(nc.player.configure_motion(8,18,.7));assert(nc.player.set_velocity(24,0,0))
        a,b=nc.player.set_velocity(41,0,0);assert(a==nil and b=='invalid_velocity')
        a,b=nc.ui.label('intro','x','invalid',5,1);assert(a==nil and b=='invalid_anchor')
        a,b=nc.ui.label('intro','x','bottom_left',31,1);assert(a==nil and b=='invalid_label')
        a,b=nc.ui.label('intro',string.char(0),'bottom_left',5,1);assert(a==nil and b=='invalid_label')
        assert(nc.ui.label('intro','Press V','bottom_left',5,1.2))
        a,b=nc.ui.equip_model('other.gun');assert(a==nil and b=='forbidden')
        assert(nc.ui.equip_model('overlay.gun'));assert(nc.player.reset_motion());return {}
    )",{"player_movement","ui_overlay"}).empty(),"bounded motion and fading overlays validate before host");
    check(labels==1&&lastLabel.hold==5&&lastLabel.fade==1.2&&reset==1&&velocities==1&&models==1,"host receives correct UI timing and bounded control");
    check(load("effects",R"(
        local a,b=nc.ui.meter('dash','Dash','bottom_left',2,1,1,0);assert(a==nil and b=='invalid_meter')
        a,b=nc.ui.effect('unknown',0,1,0,1,1,1);assert(a==nil and b=='invalid_effect')
        a,b=nc.ui.emit_smoke('right','Breech','textures/../smoke.png',1,1,1);assert(a==nil and b=='invalid_model_smoke')
        a,b=nc.ui.emit_smoke('right','Breech','textures/smoke.png',0/0,1,1);assert(a==nil and b=='invalid_model_smoke')
        a,b=nc.world.spherecast_from(0,1,0,0,0,-1,2,0/0);assert(a==nil and b=='invalid_spherecast')
        a,b=nc.world.spherecast_from(0,1,0,0,0,-1,2,2);assert(a==nil and b=='invalid_spherecast')
        a,b=nc.ui.projectile('p','../bad',0,1,0,0,0,-1);assert(a==nil and b=='invalid_projectile')
        a,b=nc.ui.projectile('p',string.rep('x',129),0,1,0,0,0,-1);assert(a==nil and b=='invalid_projectile')
        a,b=nc.ui.effect('flash',0,1,0,2,1,1);assert(a==nil and b=='invalid_effect')
        a,b=nc.ui.meter('dash','Dash','bottom_left',.5,1,.7,.1,'../file');assert(a==nil and b=='invalid_meter_style')
        a,b=nc.ui.meter('dash','Dash','bottom_left',.5,1,.7,.1,{});assert(a==nil and b=='invalid_meter_style')
        assert(nc.ui.meter('dash','Dash','bottom_left',.5,1,.7,.1,'segments'))
        assert(nc.ui.effect('flash',0,1,0,1,.7,.1));return {}
    )",{"ui_overlay","world_query"}).empty(),"meters and visual effects validate values before invoking host");
    check(effects==1&&lastLabel.panel&&lastLabel.value==.5&&lastLabel.style=="segments","meter style and light effect route once");
    bridge.disableMod("overlay","manual","disabled","test");check(cleanups>0,"disabling cleans host-owned overlays and movement");
    int slots=0,animations=0,widgets=0,controllers=0,beams=0;
    extended.slot=[&](const std::string&o,const std::string&s,const std::string&p){check(o=="presentation"&&s=="right"&&p=="presentation.gun","slot ownership preserved");++slots;return true;};
    extended.animation=[&](const std::string&,const std::string&,const std::string&){++animations;return true;};
    extended.widget=[&](const std::string&,const nc::HudUpdate& u){check(u.id=="health"&&u.value==.5,"HUD state passes through");++widgets;return true;};
    extended.controller=[&](const std::string&,double gravity){check(gravity==24,"gravity separate from mass");++controllers;return true;};
    extended.beam=[&](const std::string&,const nc::BeamEffect&){++beams;return true;};
    extended.rayFrom=[](nc::Position origin,nc::Position,double,nc::EntityId){return nc::AimHit{true,0,origin,2,{1,0,0}};};bridge.setGameplayHost(extended);
    check(load("presentation",R"(
        local a,b=nc.ui.equip_slot('right','other.gun');assert(a==nil and b=='forbidden')
        a,b=nc.ui.equip_slot('head','presentation.gun');assert(a==nil and b=='invalid_slot')
        assert(nc.ui.equip_slot('right','presentation.gun'));assert(nc.ui.play_animation('right','fire'))
        a,b=nc.ui.widget('health','',2,1,1,1,1);assert(a==nil and b=='invalid_widget')
        assert(nc.ui.widget('health','+50',.5,1,0,0,1))
        a,b=nc.player.configure_controller(81);assert(a==nil and b=='invalid_gravity')
        assert(nc.player.configure_controller(24));assert(nc.player.set_velocity(0,-60,0))
        a,b=nc.player.set_velocity(0,-81,0);assert(a==nil and b=='invalid_velocity')
        local ray=assert(nc.world.raycast_from(1,2,3,0,0,1,128));assert(ray.normal.x==1 and ray.position.y==2)
        a,b=nc.world.raycast_from(1,2,3,0,0,0,2);assert(a==nil and b=='invalid_ray')
        assert(nc.ui.beam(0,1,0,0,1,2,1,1,1,.02,.1))
        a,b=nc.ui.beam(0,1,0,0,1,2,1,1,1,1,.1);assert(a==nil and b=='invalid_beam')
        return {}
    )",{"ui_overlay","player_movement","world_query"}).empty(),"presentation and movement contracts validate before native dispatch");
    check(slots==1&&animations==1&&widgets==1&&controllers==1&&beams==1,"invalid presentation commands never reach native host");
    bridge.shutdown();check(bridge.memoryUsed()==0&&bridge.events().subscriptionCount()==0,"extended APIs clean up");
    verifyPiercerTiming(catalog);
    std::filesystem::remove_all(root);std::cout<<"PASS "<<count<<" mod-manager/schema/capability checks\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
