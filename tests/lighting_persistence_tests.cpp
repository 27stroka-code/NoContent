#include "session/SessionStore.h"
#include "session/LightingJson.h"
#include "client/ClientBridge.h"
#include "lighting/ColorPipeline.h"
#include <fstream>
#include <chrono>
#include <iostream>
#include <stdexcept>

using namespace nc::lighting;
namespace {
void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
template<class F>void rejected(F f,const char*m){bool failed=false;try{f();}catch(...){failed=true;}check(failed,m);}
class Script:public nc::ModFileSystem{
    std::string text_,name_="lighting-profile-test";
public:
    explicit Script(std::string s):text_(std::move(s)){}
    bool exists(const std::string&p)const override{return p=="client/main.lua";}
    std::vector<std::uint8_t>readBytes(const std::string&)const override{return{text_.begin(),text_.end()};}
    std::vector<std::string>files()const override{return{"client/main.lua"};}
    const std::string&source()const override{return name_;}
};
void files(){
    auto root=std::filesystem::temp_directory_path()/("nc-lighting-save-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup{std::filesystem::path path;~Cleanup(){std::error_code e;std::filesystem::remove_all(path,e);}}cleanup{root};
    nc::SessionStore store(root);nc::Session s;s.name="Lighting persistence";s.mods={"map"};s.lighting.authority="map";
    LightDesc d;d.persistent=true;d.candela=true;d.position={1,2,3};d.intensity=187;d.entity=42;s.lighting.lights.push_back({"map","lamp",d});s.lighting.profile=OwnedProfile{"map",{}};s.lighting.profile->properties.ambient=.17f;
    s.lighting.profile->properties.hdr=true;s.lighting.profile->properties.exposure=.25f;
    store.save(s);auto again=store.read(s.id);check(again.lighting.profile->properties.hdr&&again.lighting.profile->properties.exposure==.25f,"HDR profile did not survive disk");check(again.lighting.lights.size()==1&&again.lighting.lights[0].properties.entity==42&&again.lighting.lights[0].properties.intensity==187,"light properties did not survive disk");
    check(again.lighting.lights[0].properties.candela,"Candela units lost on disk");check(again.lighting.profile->properties.ambient==.17f&&nc::SessionStore::lightingAuthority(again)=="map","profile nomination roundtrip");
    s.worldType="mod";s.worldPreset="cylinder.day_cylinder";check(nc::SessionStore::lightingAuthority(s)=="cylinder","object mod stole map authority");s.worldType="standard";
    const auto path=store.directory(s.id)/"session.json";nlohmann::json j;{std::ifstream f(path);f>>j;}
    check(j["lighting"].dump().find("generation")==std::string::npos&&j["lighting"]["lights"][0].find("id")==j["lighting"]["lights"][0].end(),"runtime handles serialized");
    auto invalid=j;invalid["lighting"]["experimental_version"]=1;{std::ofstream f(path);f<<invalid;}rejected([&]{store.read(s.id);},"future version silently accepted");
    invalid=j;invalid["lighting"]["lights"][0]["entity"]=-1;{std::ofstream f(path);f<<invalid;}rejected([&]{store.read(s.id);},"negative parent accepted");
    invalid=j;invalid["lighting"]["lights"].push_back(invalid["lighting"]["lights"][0]);{std::ofstream f(path);f<<invalid;}rejected([&]{store.read(s.id);},"duplicate saved names accepted");
    auto old=j;old.erase("lighting");{std::ofstream f(path);f<<old;}auto legacy=store.read(s.id);check(legacy.lighting.lights.empty()&&!legacy.lighting.profile,"legacy session changed");
    store.save(s);s.lighting.profile->properties.ambient=2;rejected([&]{store.save(s);},"invalid profile saved");check(store.read(s.id).lighting.profile->properties.ambient==.17f,"failed save changed prior snapshot");
    s.lighting={};d.entity=0;for(unsigned owner=0;owner<16;++owner)for(unsigned i=0;i<256;++i)s.lighting.lights.push_back({"owner_"+std::to_string(owner),"lamp_"+std::to_string(i),d});
    store.save(s);check(store.read(s.id).lighting.lights.size()==4096,"maximum bounded persistent registry roundtrip");
    std::cout<<"Disk: legacy migration, atomic rejection, profile, attachments and 4096 lights PASS\n";
}
void registry(){
    LightRegistry old;LightDesc d;d.persistent=true;d.intensity=187;auto previous=old.create("map","lamp",d);check(bool(previous),"old create");
    LightRegistry restored;auto h=restored.restore("map","lamp",d);check(bool(h)&&h.handle.generation!=previous.handle.generation,"registry lifetime aliased old handle");
    check(!restored.get("map",previous.handle),"old generation accepted after restore");
    auto claim=restored.create("map","lamp",{});check(bool(claim)&&claim.handle==h.handle&&restored.get("map",claim.handle)->desc.intensity==187,"startup defaults overwrote persisted source");
    check(!restored.create("map","lamp",{}),"repeated create reused restored claim");
    restored.shift({2,0,0});check(restored.get("map",h.handle)->desc.position.x==-2,"free persistent source missed origin shift");
}
void lua(){
    nc::PrefabRegistry prefabs;nc::World world(prefabs);nc::ClientBridge client(world);nc::GameplayHost host;LightRegistry registry;ProfileStatus profile{"map",{}};
    host.lightCreate=[&](const auto&o,const auto&n,const auto&d){return registry.create(o,n,d);};host.lightGet=[&](const std::string&o,LightHandle h)->std::optional<LightStatus>{auto l=registry.get(o,h);if(!l)return{};return LightStatus{*l,{}};};
    host.lightList=[&](const std::string&o){std::vector<LogicalLight>list;for(auto&l:registry.lights())if(l.second.owner==o)list.push_back(l.second);return list;};
    host.lightProfile=[&](const std::string&o,const Profile*p){if(o!=profile.authority)return false;if(p)profile.profile=OwnedProfile{o,*p};else profile.profile.reset();return true;};host.lightProfileGet=[&]{return profile;};
    host.cleanup=[&](const std::string&o){registry.cleanup(o);};client.setGameplayHost(host);
    LightDesc d;d.persistent=true;d.intensity=187;check(bool(registry.restore("map","lamp",d)),"Lua restore fixture");
    auto load=[&](const char*id,const char*code,bool geometry){auto e=client.loadMod(id,Script(std::string(code)+"\nreturn {}"),"client/main.lua",{},geometry?std::vector<std::string>{"world_lighting","world_geometry"}:std::vector<std::string>{"world_lighting"});if(!e.empty())throw std::runtime_error(std::string(id)+": "+e);};
    load("other",R"(assert(nc.lighting.get_profile().authority=='map');local ok,e=nc.lighting.set_profile{experimental_version=0,units='legacy'};assert(ok==nil and e=='profile_not_owned'))",true);
    load("map",R"(
        local list=nc.lighting.list();assert(#list==1 and list[1].name=='lamp')
        local h=assert(nc.lighting.find('lamp'));assert(h.id==list[1].id)
        h=assert(nc.lighting.create('lamp',{experimental_version=0,units='legacy',intensity=10,persistent=true}))
        local s=nc.lighting.get(h);assert(s.restored and s.properties.intensity==187 and s.properties.persistent)
        local p={experimental_version=0,units='legacy',ambient=.17,sun_intensity=.6}
        assert(nc.lighting.set_profile(p));local s=nc.lighting.get_profile();assert(s.owned and s.active and s.properties.ambient>.16)
        assert(nc.lighting.set_profile(s.properties))
        p.hdr=true;p.exposure=.25;assert(nc.lighting.set_profile(p));assert(nc.lighting.get_profile().properties.hdr and nc.lighting.get_profile().properties.exposure==.25)
        p.exposure=0;assert(nc.lighting.set_profile(p)==nil);p.exposure=.25
        p.auto_exposure=1;assert(nc.lighting.set_profile(p)==nil);p.auto_exposure=nil
        p.fog='true';assert(nc.lighting.set_profile(p)==nil);p.fog=false
        p.ambient=0/0;assert(nc.lighting.set_profile(p)==nil)
        assert(nc.lighting.get_profile().properties.ambient>.16)
        assert(nc.lighting.reset_profile());assert(not nc.lighting.get_profile().active)
    )",true);
    load("object",R"(local ok,e=nc.lighting.reset_profile();assert(ok==nil and e=='capability_required');assert(#nc.lighting.list()==0))",false);
    client.shutdown();std::cout<<"Lua restore/discovery, explicit profile authority, validation and reset PASS\n";
}
}
int main(){try{for(float x:{0.f,.001f,.18f,1.f,16.f})check(std::abs(linearToSrgb(srgbToLinear(x))-x)<.0001f,"IEC transfer roundtrip");check(displayChannel(4,1)>displayChannel(1,1),"HDR CPU highlights clipped");files();registry();lua();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
