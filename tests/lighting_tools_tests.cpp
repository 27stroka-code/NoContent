#include "client/ClientBridge.h"
#include "mods/ModRegistry.h"
#include "session/LightingJson.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
class Script:public nc::ModFileSystem{
    std::string text_,name_="lighting-patch-test";
public:explicit Script(std::string s):text_(std::move(s)){}
    bool exists(const std::string&)const override{return true;}
    std::vector<std::uint8_t>readBytes(const std::string&)const override{return {text_.begin(),text_.end()};}
    std::vector<std::string>files()const override{return {"client/main.lua"};}
    const std::string&source()const override{return name_;}
};
}
int main(){try{
    using namespace nc::lighting;namespace fs=std::filesystem;
    auto root=fs::temp_directory_path()/("nc-lighting-tool-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directory(root);
    auto catalog=nc::ModRegistry::load(NC_TEST_MODS,true);nc::World world(catalog.prefabs);nc::ClientBridge client(world);client.setSessionDirectory(root);
    LightRegistry lights;nc::GameplayHost host;
    host.lightCreate=[&](const auto&o,const auto&n,const auto&d){return lights.create(o,n,d);};host.lightUpdate=[&](const auto&o,auto h,const auto&d){return lights.update(o,h,d);};host.lightRemove=[&](const auto&o,auto h){return lights.remove(o,h);};
    host.lightList=[&](const std::string&o){std::vector<LogicalLight>out;for(auto&l:lights.lights())if(l.second.owner==o)out.push_back(l.second);return out;};
    host.lightGet=[&](const std::string&o,LightHandle h)->std::optional<LightStatus>{const auto*l=lights.get(o,h);if(!l)return{};return LightStatus{*l,{true,false,true,"active","shadow_budget","active"}};};
    host.lightLimits=[&](const std::string&o){LightLimits c;c.registered=unsigned(lights.lights().size());c.owned=unsigned(host.lightList(o).size());c.direct=4;c.shadow=2;c.transport=31;return c;};
    host.lightProfileGet=[] {return ProfileStatus{"skybox",{},false};};host.cleanup=[&](const auto&o){lights.cleanup(o);};
    host.player=[] {nc::PlayerContext p;p.eye={1,2,3};p.direction={0,0,-1};return p;};
    host.raycast=[](double){return nc::AimHit{true,0,{4,0,2},5,{0,1,0}};};client.setGameplayHost(host);
    auto err=client.loadMod("patch_test",Script(R"(
        local h=assert(nc.lighting.create('physical',{experimental_version=0,units='cd',persistent=true,range=23,priority=3}))
        assert(nc.lighting.patch(h,{experimental_version=0,intensity=321}))
        local p=nc.lighting.get(h).properties;assert(p.units=='cd' and p.range==23 and p.persistent and p.priority==3 and p.intensity==321)
        assert(not nc.lighting.patch(h,{experimental_version=0,intensity=-1}))
        assert(not nc.lighting.patch(h,{experimental_version=0,enabled=1}))
        assert(not nc.lighting.patch(h,{experimental_version=0,wat=1}))
        assert(not nc.lighting.patch(h,{intensity=1}))
        assert(nc.lighting.get(h).properties.intensity==321)
        assert(nc.lighting.remove(h));assert(not nc.lighting.patch(h,{experimental_version=0,intensity=1}))
        return {}
    )"),"client/main.lua",{},{"world_lighting"});check(err.empty(),err.c_str());
    const auto files=nc::ModFileSystem::fromDirectory(fs::path(NC_TEST_MODS)/"lighting_tools");
    const std::vector<std::string> caps{"world_lighting","ui_overlay","world_query","session_files"};
    err=client.loadMod("lighting_tools",*files,"client/main.lua",{},caps);check(err.empty(),err.c_str());
    check(lights.lights().empty(),"tool created unsolicited lights");auto&ws=client.workspace();ws.viewport(1280,720);ws.setActive(true);
    auto pump=[&]{client.pumpEvents();client.update(.01);check(client.isEnabled("lighting_tools"),"actual tool disabled");};
    auto click=[&](const char*id){const auto*w=ws.window("lighting_tools","lights");const auto*c=ws.widget("lighting_tools","lights",id);check(w&&w->open&&c&&c->enabled,"missing enabled tool widget");double x=w->rect.x+c->rect.x+10,y=w->rect.y+32+c->rect.y+10;ws.move(x,y);ws.button(0,true);ws.button(0,false);pump();};
    ws.move(20,24);ws.button(0,true);ws.button(0,false);for(std::size_t i=0;i<ws.tools().size();++i)if(ws.tools()[i].owner=="lighting_tools"){auto r=ws.iconRect(i);ws.move(r.x+12,r.y+12);ws.button(0,true);ws.button(0,false);break;}pump();
    check(ws.window("lighting_tools","lights")->open,"Q dock did not open tool");click("create");check(lights.lights().size()==1,"real create failed");
    const auto handle=lights.lights().begin()->second.handle;check(lights.get("lighting_tools",handle)->desc.persistent,"tool light not persistent");
    err=client.loadMod("attacker",Script("local ok,err=nc.lighting.patch({id="+std::to_string(handle.id)+",generation="+std::to_string(handle.generation)+"},{experimental_version=0,intensity=999});assert(not ok and err=='light_unavailable');return {}"),"client/main.lua",{},{"world_lighting"});check(err.empty(),"foreign light patch admitted");
    click("field_intensity");for(int i=0;i<3;++i){ws.key(259,true);pump();}for(char c:std::string("240")){ws.text(c);pump();}
    check(lights.get("lighting_tools",handle)->desc.intensity==120,"typing caused live GI invalidation");click("apply");check(lights.get("lighting_tools",handle)->desc.intensity==240,"numeric edit did not apply");
    click("undo");check(lights.get("lighting_tools",handle)->desc.intensity==120,"undo failed");
    click("toggle_shadows");check(!lights.get("lighting_tools",handle)->desc.shadows&&lights.get("lighting_tools",handle)->desc.persistent,"toggle erased persistence");
    click("place");check(std::abs(lights.get("lighting_tools",handle)->desc.position.y-.2)<1e-5,"surface placement failed");
    click("clone");check(lights.lights().size()==2,"clone failed");click("export");for(int i=0;i<40;++i)pump();
    const auto exportFile=root/"lighting_tools/lighting.lua";check(fs::is_regular_file(exportFile),"Lua export missing on disk");
    std::ifstream in(exportFile);std::string exported((std::istreambuf_iterator<char>(in)),{});in.close();check(exported.find("lighting.create")!=std::string::npos&&exported.find("generation")==std::string::npos,"invalid portable light export");
    err=client.loadMod("exported",Script("local load = (function()\n"+exported+"\nend)();load(nc.lighting);return {}"),"client/main.lua",{},{"world_lighting"});check(err.empty(),err.c_str());check(host.lightList("exported").size()==2,"exported Lua is not executable through public API");
    click("remove");check(host.lightList("lighting_tools").size()==2,"delete before confirmation");click("remove");check(host.lightList("lighting_tools").size()==1,"confirmed delete failed");
    for(int i=0;i<255;++i){LightDesc d;d.persistent=true;check(bool(lights.create("lighting_tools","bulk_"+std::to_string(i),d)),"bulk quota fixture");}
    click("refresh");click("next");click("previous");click("export");for(int i=0;i<40;++i)pump();
    {std::ifstream f(exportFile);std::string text((std::istreambuf_iterator<char>(f)),{});unsigned count=0;for(std::size_t at=0;(at=text.find("lighting.create",at))!=std::string::npos;at+=15)++count;check(count==256,"maximum owner export failed or exceeded Lua/file budget");}
    // Restore uses a new registry/handle generation and the real same-session list.
    const auto saved=host.lightList("lighting_tools");client.shutdown();check(host.lightList("lighting_tools").empty(),"unload leaked lights");
    for(const auto&l:saved)check(bool(lights.restore("lighting_tools",l.name,l.desc)),"restore failed");
    nc::ClientBridge reopened(world);reopened.setSessionDirectory(root);reopened.setGameplayHost(host);
    err=reopened.loadMod("lighting_tools",*files,"client/main.lua",{},caps);check(err.empty(),err.c_str());check(host.lightList("lighting_tools").size()==256,"reopen duplicated saved lamps");
    reopened.shutdown();check(lights.lights().empty()&&ws.tools().empty(),"tool leaked owned resources");
    check(fs::equivalent(root.parent_path(),fs::temp_directory_path())&&root.filename().string().rfind("nc-lighting-tool-",0)==0,"cleanup containment");fs::remove_all(root);
    std::cout<<"Lighting Tools: real dock/create/edit/apply/undo/flags/place/export/delete/restore and strict atomic Lua patch PASS\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
