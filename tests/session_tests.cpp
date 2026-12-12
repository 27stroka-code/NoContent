#include "session/SessionStore.h"
#include "server/WorldMetrics.h"
#include <fstream>
#include <iostream>
#include <cmath>
#include <algorithm>
#include "json.hpp"
namespace {
int checks=0;
void check(bool ok,const char* label){if(!ok)throw std::runtime_error(label);++checks;}
template<class F>void rejected(F action,const char* label){try{action();}catch(const std::exception&){++checks;return;}throw std::runtime_error(label);}
void verifyMapOptions(){
    const auto map=nc::parseManifest(R"({"id":"terrain","version":"1.0.0","apiVersion":1,"settings":[
        {"id":"ambient","label":"Ambient","type":"number","min":0,"max":1,"default":0.42,"map_public":true},
        {"id":"private_option","label":"Private","type":"boolean","default":false}]})");
    const auto a=nc::parseManifest(R"({"id":"addon_a","version":"1.0.0","apiVersion":1,"dependencies":["terrain"],
        "map_overrides":[{"preset":"terrain.meadow","setting":"ambient","value":0.5}]})");
    const auto b=nc::parseManifest(R"({"id":"addon_b","version":"1.0.0","apiVersion":1,"dependencies":["terrain"],
        "map_overrides":[{"preset":"terrain.meadow","setting":"ambient","value":0.7},
                         {"preset":"terrain.meadow","setting":"private_option","value":true}]})");
    const auto invalid=nc::parseManifest(R"({"id":"addon_c","version":"1.0.0","apiVersion":1,"dependencies":["terrain"],
        "map_overrides":[{"preset":"terrain.meadow","setting":"ambient","value":5}]})");
    rejected([]{nc::parseManifest(R"({"id":"outsider","version":"1.0.0","apiVersion":1,
        "map_overrides":[{"preset":"terrain.meadow","setting":"ambient","value":0.6}]})");},"foreign map requires an explicit dependency");
    nc::ModRegistry overlays;
    overlays.ordered={map,a,b,invalid};
    const auto selected=std::vector<std::string>{"terrain","addon_b","addon_c","addon_a"};
    const nc::ModOptions saved{{"ambient",0.48}};
    const auto current=nc::resolveMapOptions(map,saved,overlays,selected,"terrain.meadow");
    check(std::get<double>(current.values.at("ambient"))==0.7&&current.sources.at("ambient")=="addon_b",
        "last valid add-on in catalog order wins");
    check(!std::get<bool>(current.values.at("private_option"))&&current.rejected.size()==2,
        "private and invalid overrides are isolated");
    const auto other=nc::resolveMapOptions(map,saved,overlays,selected,"terrain.other");
    const auto disabled=nc::resolveMapOptions(map,saved,overlays,{"terrain"},"terrain.meadow");
    check(other.values==disabled.values&&std::get<double>(disabled.values.at("ambient"))==0.48&&disabled.sources.empty(),
        "other maps and disabling add-ons restore the session value");
}
}
int main(){try{
    verifyMapOptions();
    const auto root=std::filesystem::current_path()/"session-test-fixture";
    std::filesystem::remove_all(root);nc::SessionStore store(root);
    auto settings=store.settings();check(settings.volume==80&&settings.backend=="gl"&&settings.giSmoothing==2,"default settings");
    settings.taa=false;settings.supersampling=false;settings.volume=23;settings.sensitivity=1.75;settings.language="ru";settings.backend="vk";settings.vsync=false;settings.fullscreen=false;settings.width=1280;settings.height=720;settings.giSmoothing=3;settings.giLightRays=8000;settings.giExecution="gpu_rt";store.saveSettings(settings);
    settings.performance={8,75,120,2048,1,true};store.saveSettings(settings);
    auto read=store.settings();check(read.volume==23&&read.sensitivity==1.75&&read.language=="ru"&&read.backend=="vk"&&!read.vsync&&!read.fullscreen&&read.width==1280&&read.giSmoothing==3,"all settings persisted");
    check(!read.taa,"TAA setting was not persisted");
    check(!read.supersampling,"SSAA setting was not persisted");
    const auto& performance=read.performance;
    check(performance.renderDistanceChunks==8&&performance.renderScale==75&&performance.frameLimit==120&&performance.shadowResolution==2048&&performance.reflections==1&&performance.showFps,"Performance settings persisted");
    auto invalidDistance=settings;invalidDistance.performance.renderDistanceChunks=nc::metrics::maxRenderRadiusChunks+1;
    rejected([&]{store.saveSettings(invalidDistance);},"out of range draw distance accepted");
    check(read.giLightRays==8000&&read.giExecution=="gpu_rt","RT device and 8000 light rays persisted");
    {std::ofstream(root/"settings.json")<<R"({"version":1,"volume":23,"sensitivity":1.75,"width":1280,"height":720,"vsync":false,"fullscreen":false,"language":"ru","backend":"vk","gi_smoothing":3})";auto old=store.settings();check(old.taa,"old settings missing TAA default");check(old.supersampling,"old settings missing SSAA default");check(old.giLightRays==16&&old.giExecution=="cpu","older settings did not receive compatible defaults");const auto& p=old.performance;check(p.renderDistanceChunks==-1&&p.renderScale==100&&p.frameLimit==0&&p.shadowResolution==0&&p.reflections==-1&&!p.showFps,"older settings retain their rendering defaults");store.saveSettings(settings);}
    for(int value:{0,-1,8001}){settings.giLightRays=value;rejected([&]{store.saveSettings(settings);},"invalid per-source ray count accepted");}settings.giLightRays=8000;settings.giExecution="compute";rejected([&]{store.saveSettings(settings);},"ordinary GPU compute accepted as hardware RT");settings.giExecution="gpu_rt";check(store.settings().giLightRays==8000,"invalid GI settings overwrote healthy settings");
    settings.giSmoothing=4;rejected([&]{store.saveSettings(settings);},"invalid GI filter strength");check(store.settings().giSmoothing==3,"invalid GI filter overwrote settings");settings.giSmoothing=3;
    settings.sensitivity=NAN;rejected([&]{store.saveSettings(settings);},"NaN mouse");check(store.settings().sensitivity==1.75,"old settings survive invalid update");
    nc::Session s;s.name="Моё ничего";s.worldType="custom";s.room={20,6,24};s.mods={"physics"};s.autosaveMinutes=10;store.save(s);
    check(!s.id.empty()&&std::filesystem::exists(store.directory(s.id)/"session.json"),"creation allocates ID");
    auto restored=store.read(s.id);check(restored.name==s.name&&restored.mods==s.mods&&restored.room.x==20&&restored.room.y==6&&restored.room.z==24&&restored.autosaveMinutes==10,"session options roundtrip");
    s.room.ceiling=false;store.save(s);const int sun=s.room.sunPreset;
    check(sun>=0&&sun<=2,"open session chooses one of three suns");
    store.save(s);check(store.read(s.id).room.sunPreset==sun,"autosave does not reroll sunlight");
    for(int i=0;i<3;++i){s.room.sunPreset=i;store.save(s);nc::SessionStore reopened(root);check(reopened.read(s.id).room.sunPreset==i,"sun preset survives restart");}
    {auto path=store.directory(s.id)/"session.json";nlohmann::json legacy;{std::ifstream f(path);f>>legacy;}legacy["room"].erase("sun_preset");{std::ofstream f(path);f<<legacy;}
        const auto a=store.read(s.id).room.sunPreset,b=nc::SessionStore(root).read(s.id).room.sunPreset;check(a>=0&&a<=2&&a==b,"legacy open session has stable sunlight");}
    for(int invalid:{-2,3}){s.room.sunPreset=invalid;rejected([&]{store.save(s);},"invalid sun accepted");}
    s.room.ceiling=true;s.room.sunPreset=-1;store.save(s);check(store.read(s.id).room.sunPreset==-1,"closed room does not roll sun");
    nc::EntityMetadata e{};e.health=37;e.id=42;e.owner="physics";e.prefabId="physics.bouncy_ball";e.position={1,2,3};e.velocity={4,5,6};e.angularVelocity={1,2,3};e.color={.2,.4,.6};e.rotation={0,1,0,0};s.entities.push_back(e);s.hasSnapshot=true;s.player={{2,.95,3},.7,.2,true};store.save(s);
    restored=store.read(s.id);check(restored.hasSnapshot&&restored.entities.size()==1&&restored.entities[0].id==42&&restored.entities[0].health==37&&restored.entities[0].velocity.z==6&&restored.entities[0].rotation[1]==1&&restored.entities[0].color[1]==.4&&restored.player.crouched&&restored.player.yaw==.7,"world and player roundtrip");
    for (nc::EntityId id = 43; id <= 170; ++id) {
        e.id = id;
        s.entities.push_back(e);
    }
    store.save(s);
    restored=store.read(s.id);
    check(restored.entities.size()==129&&restored.entities.back().id==170&&restored.entities.back().health==37,"large snapshot keeps IDs and state");
    s.entities.resize(1);
    e=s.entities.front();
    for(double pitch:{-double(nc::metrics::maxLookPitch),double(nc::metrics::maxLookPitch)}) {
        s.player.pitch=pitch;store.save(s);
        check(store.read(s.id).player.pitch==pitch,"exact 90 degree look pitch survives save/reload");
    }
    s.player.pitch=double(nc::metrics::maxLookPitch)+.01;
    rejected([&]{store.save(s);},"pitch past 90 degrees accepted");
    check(store.read(s.id).player.pitch==double(nc::metrics::maxLookPitch),"invalid pitch overwrote last good save");
    s.player.pitch=.2;
    s.name=" ";rejected([&]{store.save(s);},"blank name");check(store.read(s.id).name=="Моё ничего","invalid update leaves save intact");s.name="Named session";
    s.room.y=1;rejected([&]{store.save(s);},"ceiling too low");s.room.y=6;
    s.room.y=96;rejected([&]{store.save(s);},"ordinary room keeps its 32 metre height limit");
    s.worldType="mod";s.worldPreset="cylinder.day_cylinder";store.save(s);
    check(store.read(s.id).room.y==96,"tall mod world height survives session roundtrip");
    s.room.y=129;rejected([&]{store.save(s);},"mod world height remains bounded");
    s.worldType="custom";s.worldPreset="";s.room.y=6;
    s.room.x=129;rejected([&]{store.save(s);},"oversized room");s.room.x=20;
    s.autosaveMinutes=1;rejected([&]{store.save(s);},"invalid autosave");s.autosaveMinutes=30;
    rejected([&]{store.read("../outside");},"path traversal");
    auto catalog=nc::ModRegistry::load(NC_TEST_MODS,true);
    auto enabled=nc::SessionStore::resolveMods(catalog,{"physics"});check(enabled==std::vector<std::string>{"physics"},"session subset");
    rejected([&]{nc::SessionStore::resolveMods(catalog,{"missing"});},"missing mod");
    std::set<std::string> onlyPhysics{"physics"};auto selected=nc::ModRegistry::load(NC_TEST_MODS,true,&onlyPhysics);check(selected.ordered.size()==1&&selected.ordered[0].id=="physics"&&!selected.prefabs.find("event_demo.orb"),"unselected scripts/prefabs excluded");
    auto dependent=catalog;dependent.ordered[0].dependencies={"physics"};enabled=nc::SessionStore::resolveMods(dependent,{dependent.ordered[0].id});check(std::find(enabled.begin(),enabled.end(),"physics")!=enabled.end(),"required dependency auto-added");
    std::vector<std::string> warnings;auto presets=nc::SessionStore::presets(catalog,warnings);
    const auto demo=std::find_if(presets.begin(),presets.end(),[](const auto& p){return p.owner=="event_demo";});
    check(warnings.empty()&&demo!=presets.end()&&demo->objects.size()==2,"mod world preset validated independently of catalog order");
    const auto cylinder=std::find_if(presets.begin(),presets.end(),[](const auto& p){return p.owner=="cylinder";});
    check(cylinder!=presets.end()&&cylinder->room.y==89&&!cylinder->room.ceiling&&cylinder->room.sunPreset==1,"tall daylight cylinder preset accepted");
    nc::World world(catalog.prefabs);world.restore({e});check(world.get(42)&&world.get(42)->health==37&&world.get(42)->velocity.z==6&&world.get(42)->rotation[1]==1,"host restores IDs velocity rotation");
    check(world.damage(42,25,"other")==nc::EntityError::forbidden&&world.get(42)->health==37,"foreign damage requires capability");
    check(world.damage(42,NAN)==nc::EntityError::invalidDamage&&world.damage(42,-5)==nc::EntityError::invalidDamage,"invalid damage rejected");
    check(world.damage(42,25,"physics")==nc::EntityError::none&&world.get(42)->health==12,"damage reduces authoritative health");
    check(world.damage(42,25,"physics")==nc::EntityError::none&&!world.get(42),"lethal damage removes entity");
    auto spawned=world.spawn({"physics.bouncy_ball",{},"physics"});check(spawned&&spawned.id>42,"ID allocator follows saved IDs");
    nc::World filtered(selected.prefabs);auto disabled=e;disabled.prefabId="event_demo.orb";filtered.restore({disabled});check(filtered.entities().empty(),"disabled content omitted");
    nc::World duplicates(catalog.prefabs);rejected([&]{duplicates.restore({e,e});},"duplicate saved IDs");check(duplicates.entities().empty(),"failed restore transactional");
    std::filesystem::create_directories(root/"sessions"/"broken");std::ofstream(root/"sessions"/"broken"/"session.json")<<"{";
    auto list=store.list(&warnings);check(list.size()==1&&!warnings.empty(),"corrupt save isolated from healthy sessions");
    store.erase(s.id);check(!std::filesystem::exists(store.directory(s.id)),"delete only selected session");
    std::filesystem::remove_all(root);std::cout<<"PASS "<<checks<<" session/settings/save checks\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
