#include "SessionStore.h"
#include "SessionFiles.h"
#include "LightingJson.h"
#include "MaterialsJson.h"
#include "PhysicsJson.h"
#include "server/WorldMetrics.h"
#include "json.hpp"
#include "diagnostics/Diagnostics.h"
#include <fstream>
#include <chrono>
#include <ctime>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <random>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#endif
namespace nc {
namespace {
using J=nlohmann::json;
void require(bool ok,const std::string& message) { if(!ok) throw std::runtime_error(message); }
std::string stamp() {
    const auto now=std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm,&now);
#else
    localtime_r(&now,&tm);
#endif
    char out[32];std::strftime(out,sizeof(out),"%Y-%m-%d %H:%M",&tm);return out;
}
J readJson(const std::filesystem::path& path) {
    require(std::filesystem::file_size(path)<=8*1024*1024,"Save file exceeds 8 MiB");
    std::ifstream f(path);require(bool(f),"Cannot read save file");J j;f>>j;return j;
}
void atomicJson(const std::filesystem::path& path,const J& j) {
    const auto serialized=j.dump(2);require(serialized.size()<=8*1024*1024,"Save file exceeds 8 MiB; previous save retained");
    std::filesystem::create_directories(path.parent_path());
    const auto temp=std::filesystem::path(path.wstring()+L".tmp");
    {std::ofstream f(temp,std::ios::binary|std::ios::trunc);f<<serialized;f.flush();require(bool(f),"Cannot write save; previous save retained");}
#ifdef _WIN32
    require(MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0,"Cannot replace save; previous save retained");
#else
    std::filesystem::rename(temp,path);
#endif
}
J vec(Position p) {return J::array({p.x,p.y,p.z});}
Position position(const J& j) {
    require(j.is_array()&&j.size()==3,"Invalid saved vector");
    Position p{j[0].get<double>(),j[1].get<double>(),j[2].get<double>()};require(validPosition(p),"Invalid saved position");return p;
}
J roomJson(const RoomOptions& r) {return {{"x",r.x},{"y",r.y},{"z",r.z},{"ceiling",r.ceiling},{"sun_preset",r.sunPreset}};}
J optionsJson(const SessionModOptions& options){J j=J::object();for(const auto& mod:options)for(const auto& item:mod.second)std::visit([&](const auto& v){j[mod.first][item.first]=v;},item.second);return j;}
SessionModOptions optionsRead(const J& j){
    require(j.is_object()&&j.size()<=64,"Invalid mod options");SessionModOptions result;
    for(auto mod=j.begin();mod!=j.end();++mod){require(validId(mod.key())&&mod.value().is_object()&&mod.value().size()<=8,"Invalid mod options");for(auto v=mod.value().begin();v!=mod.value().end();++v){require(validId(v.key()),"Invalid option key");if(v->is_boolean())result[mod.key()][v.key()]=v->get<bool>();else if(v->is_number()){double n=v->get<double>();require(std::isfinite(n),"Invalid setting number");result[mod.key()][v.key()]=n;}else{require(v->is_string()&&v->get_ref<const std::string&>().size()<=128,"Invalid setting type");result[mod.key()][v.key()]=v->get<std::string>();}}}return result;
}
RoomOptions roomRead(const J& j) {return {j.at("x").get<double>(),j.at("y").get<double>(),j.at("z").get<double>(),j.value("ceiling",true),j.value("sun_preset",-1)};}
void roomCheck(const RoomOptions& r,bool modWorld=false) {
    require(r.sunPreset>=-1&&r.sunPreset<=2,"Invalid sun preset");
    require(std::isfinite(r.x)&&std::isfinite(r.y)&&std::isfinite(r.z)&&r.x>=4&&r.x<=128&&r.z>=4&&r.z<=128&&r.y>=3&&r.y<=(modWorld?128:32),modWorld?"Mod world: X/Z 4–128 m, Y 3–128 m":"Room: X/Z 4–128 m, Y (height) 3–32 m");
}
void settingsCheck(const GameSettings& s) {
    const auto& p=s.performance;
    const auto listed=[](const auto& values,int value){return std::find(std::begin(values),std::end(values),value)!=std::end(values);};
    require(p.renderDistanceChunks==-1||(p.renderDistanceChunks>=1&&p.renderDistanceChunks<=metrics::maxRenderRadiusChunks),"Invalid draw distance in chunks");
    require(listed(renderScales,p.renderScale)&&listed(frameLimits,p.frameLimit)&&listed(shadowResolutions,p.shadowResolution),"Invalid performance setting");
    require(p.reflections>=-1&&p.reflections<=4,"Invalid reflections quality");
    require(graphicsPresetIndex(s.graphicsPreset)>=0,"Invalid graphics preset");
    require(s.worldGI>=0&&s.worldGI<=4,"Invalid World GI quality");
    require(s.giLightRays>=1&&s.giLightRays<=8000,"GI rays per light: 1-8000");
    require(s.giExecution=="cpu"||s.giExecution=="gpu_rt","Invalid GI execution device");
    require(s.giSmoothing>=0&&s.giSmoothing<=3,"Invalid GI smoothing strength");
    require(s.volume>=0&&s.volume<=100&&std::isfinite(s.sensitivity)&&s.sensitivity>=.1&&s.sensitivity<=5,"Invalid sound or mouse setting");
    require(s.width>=640&&s.width<=7680&&s.height>=360&&s.height<=4320,"Invalid resolution");
    require((s.language=="en"||s.language=="ru")&&(s.backend=="gl"||s.backend=="vk"),"Invalid language or renderer");
}
}
SessionStore::SessionStore(std::filesystem::path root):root_(std::move(root)) {std::filesystem::create_directories(root_/"sessions");}
std::filesystem::path SessionStore::defaultRoot() {
#ifdef _WIN32
    wchar_t buffer[32768]{};
    auto count=GetEnvironmentVariableW(L"NC_USERDATA",buffer,32768);if(count>0&&count<32768)return std::filesystem::path(buffer);
    count=GetEnvironmentVariableW(L"LOCALAPPDATA",buffer,32768);if(count>0&&count<32768)return std::filesystem::path(buffer)/L"NoContent";
#else
    if(const auto p=std::getenv("NC_USERDATA")) return std::filesystem::u8path(p);
    if(const auto p=std::getenv("XDG_DATA_HOME"))if(std::filesystem::path(p).is_absolute())return std::filesystem::u8path(p)/"NoContent";
    if(const auto p=std::getenv("HOME"))return std::filesystem::u8path(p)/".local/share/NoContent";
#endif
    return std::filesystem::current_path()/"userdata";
}
GameSettings SessionStore::settings() const {
    if(!std::filesystem::exists(root_/"settings.json")) return {};
    auto j=readJson(root_/"settings.json");require(j.at("version")==1,"Unsupported settings version");
    GameSettings s;s.taa=j.value("taa",true);s.supersampling=j.value("supersampling",true);s.volume=j.at("volume");s.sensitivity=j.at("sensitivity");s.width=j.at("width");s.height=j.at("height");s.giLightRays=j.value("gi_light_rays",16);s.giExecution=j.value("gi_execution",std::string("cpu"));
    s.graphicsPreset=j.value("graphics_preset",std::string("auto"));s.worldGI=j.value("world_gi",2);s.giSmoothing=j.value("gi_smoothing",2);s.vsync=j.at("vsync");s.fullscreen=j.at("fullscreen");s.language=j.at("language");s.modAutoTranslate=j.value("mod_auto_translate",true);s.backend=j.at("backend");
    const auto p=j.value("performance",nlohmann::json::object());
    s.performance={p.value("render_distance_chunks",-1),p.value("render_scale",100),p.value("fps_limit",0),p.value("shadow_resolution",0),p.value("reflections",-1),p.value("show_fps",false)};
    settingsCheck(s);return s;
}
void SessionStore::saveSettings(const GameSettings& s) const {
    settingsCheck(s);
    const auto& p=s.performance;
    atomicJson(root_/"settings.json",{{"version",1},{"taa",s.taa},{"supersampling",s.supersampling},{"graphics_preset",s.graphicsPreset},{"world_gi",s.worldGI},{"gi_smoothing",s.giSmoothing},{"gi_light_rays",s.giLightRays},{"gi_execution",s.giExecution},{"volume",s.volume},{"sensitivity",s.sensitivity},{"width",s.width},{"height",s.height},{"vsync",s.vsync},{"fullscreen",s.fullscreen},{"language",s.language},{"mod_auto_translate",s.modAutoTranslate},{"backend",s.backend},
        {"performance",{{"render_distance_chunks",p.renderDistanceChunks},{"render_scale",p.renderScale},{"fps_limit",p.frameLimit},{"shadow_resolution",p.shadowResolution},{"reflections",p.reflections},{"show_fps",p.showFps}}}});
}
std::filesystem::path SessionStore::directory(const std::string& id) const {require(validId(id),"Invalid session ID");return root_/"sessions"/id;}
void SessionStore::validate(const Session& s) {
    physicsSaveRead(physicsSaveJson(s.physics));
    require(lighting::validLightingSave(s.lighting),"Invalid lighting state");
    optionsRead(optionsJson(s.modOptions));
    require(s.id.empty()||validId(s.id),"Invalid session ID");
    require(!s.name.empty()&&s.name.size()<=160&&s.name.find_first_not_of(" \t\r\n")!=std::string::npos,"Enter a session name (up to 160 UTF-8 bytes)");
    require(s.name.find_first_of("\r\n\t")==std::string::npos,"Invalid session name");
    require(s.worldType=="standard"||s.worldType=="custom"||s.worldType=="mod","Invalid world type");roomCheck(s.room,s.worldType=="mod");
    require(s.autosaveMinutes==5||s.autosaveMinutes==10||s.autosaveMinutes==30,"Choose 5, 10 or 30 minutes");
    require(s.mods.size()<=64&&s.entities.size()<=metrics::maxSessionEntities,"Session resource limit");
    for(const auto& id:s.mods) require(validId(id),"Invalid mod ID");
    require(validPosition(s.player.position)&&std::isfinite(s.player.yaw)&&std::abs(s.player.yaw)<1e6&&std::isfinite(s.player.pitch)&&std::abs(s.player.pitch)<=metrics::maxLookPitch,"Invalid player save");
    for(const auto& e:s.entities) {
        materialInstanceRead(materialInstanceJson(e.material));
        require(e.id>0&&validPosition(e.position)&&validPosition(e.velocity)&&validPosition(e.angularVelocity),"Invalid saved entity");
        require(std::isfinite(e.health)&&e.health>0&&e.health<=100,"Invalid saved health");
        for(auto c:e.color) require(std::isfinite(c)&&c>=0&&c<=1,"Invalid saved color");
        double norm=0;for(auto q:e.rotation) {require(std::isfinite(q),"Invalid saved rotation");norm+=q*q;}
        require(norm>.99&&norm<1.01,"Invalid saved rotation length");
    }
}
void SessionStore::save(Session& s) const {
    validate(s);
    if(!s.room.ceiling&&s.room.sunPreset<0){std::random_device rng;s.room.sunPreset=std::uniform_int_distribution<int>(0,2)(rng);}
    if(s.id.empty()) {
        static std::atomic<unsigned> counter{0};
        s.id="s"+std::to_string(std::chrono::system_clock::now().time_since_epoch().count())+"_"+std::to_string(counter++);
    }
    s.updated=stamp();
    J entities=J::array();for(const auto& e:s.entities) { entities.push_back({{"id",e.id},{"prefab",e.prefabId},{"owner",e.owner},{"position",vec(e.position)},{"velocity",vec(e.velocity)},{"angular_velocity",vec(e.angularVelocity)},{"rotation",e.rotation},{"health",e.health},{"color",e.color},{"material",materialInstanceJson(e.material)}}); if(e.sheet)entities.back()["sheet"]=sheetGeometryJson(*e.sheet); }
    atomicJson(directory(s.id)/"session.json",{{"version",1},{"id",s.id},{"name",s.name},{"world_type",s.worldType},{"world_preset",s.worldPreset},{"room",roomJson(s.room)},{"mods",s.mods},{"mod_options",optionsJson(s.modOptions)},{"lighting",lightingJson(s.lighting)},{"physics",physicsSaveJson(s.physics)},{"autosave_minutes",s.autosaveMinutes},{"updated",s.updated},{"has_snapshot",s.hasSnapshot},{"player",{{"position",vec(s.player.position)},{"yaw",s.player.yaw},{"pitch",s.player.pitch},{"crouched",s.player.crouched}}},{"entities",entities}});
}
Session SessionStore::read(const std::string& id) const {
    auto j=readJson(directory(id)/"session.json");require(j.at("version")==1,"Unsupported session version");
    const auto savedOptions=optionsRead(j.value("mod_options",J::object()));
    Session s;s.id=j.at("id");require(s.id==id,"Session ID mismatch");s.name=j.at("name");s.worldType=j.at("world_type");s.worldPreset=j.value("world_preset",std::string());s.room=roomRead(j.at("room"));s.mods=j.at("mods").get<std::vector<std::string>>();s.autosaveMinutes=j.at("autosave_minutes");s.updated=j.at("updated");s.hasSnapshot=j.value("has_snapshot",false);
    const auto& p=j.at("player");s.player.position=position(p.at("position"));s.player.yaw=p.at("yaw");s.player.pitch=p.at("pitch");s.player.crouched=p.at("crouched");
    for(const auto& item:j.at("entities")) {EntityMetadata e{};e.health=item.value("health",100.);e.id=item.at("id");e.prefabId=item.at("prefab");e.owner=item.at("owner");e.position=position(item.at("position"));e.velocity=position(item.at("velocity"));e.angularVelocity=position(item.at("angular_velocity"));e.color=item.at("color").get<std::array<double,3>>();e.rotation=item.at("rotation").get<std::array<double,4>>();if(item.contains("material"))e.material=materialInstanceRead(item.at("material"));if(item.contains("sheet"))e.sheet=std::make_shared<const physics::sheet::Geometry>(sheetGeometryRead(item.at("sheet")));s.entities.push_back(e);}
    // Stable migration for older saves; listing a session never rewrites its files.
    if(!s.room.ceiling&&s.room.sunPreset<0){std::uint32_t hash=2166136261u;for(unsigned char c:s.id)hash=(hash^c)*16777619u;s.room.sunPreset=int(hash%3);}
    if(j.contains("lighting"))s.lighting=lightingRead(j.at("lighting"));
    if(j.contains("physics"))s.physics=physicsSaveRead(j.at("physics"));
    s.modOptions=savedOptions;validate(s);return s;
}
std::string SessionStore::lightingAuthority(const Session&s){
    if(s.worldType=="mod"){const auto at=s.worldPreset.find('.');return at!=std::string::npos&&validId(s.worldPreset.substr(0,at))?s.worldPreset.substr(0,at):std::string();}
    return s.lighting.authority;
}
ModProfile SessionStore::modProfile() const {ModProfile p;if(!std::filesystem::exists(root_/"mod-profile.json"))return p;auto j=readJson(root_/"mod-profile.json");require(j.at("version")==1,"Unsupported mod profile");p.configured=true;p.enabled=j.at("enabled").get<std::vector<std::string>>();require(p.enabled.size()<=64,"Mod profile limit");for(const auto& id:p.enabled)require(validId(id),"Invalid mod ID");p.options=optionsRead(j.value("options",J::object()));return p;}
void SessionStore::saveModProfile(const ModProfile& p)const {Session check;check.name="profile";check.mods=p.enabled;check.modOptions=p.options;validate(check);atomicJson(root_/"mod-profile.json",{{"version",1},{"enabled",p.enabled},{"options",optionsJson(p.options)}});}
std::vector<Session> SessionStore::list(std::vector<std::string>* warnings) const {
    std::vector<Session> result;
    for(const auto& item:std::filesystem::directory_iterator(root_/"sessions")) if(item.is_directory()&&validId(item.path().filename().string())) {
        try{result.push_back(read(item.path().filename().string()));}catch(const std::exception& e){if(warnings)warnings->push_back(item.path().filename().string()+": "+e.what());}
    }
    std::sort(result.begin(),result.end(),[](const Session& a,const Session& b){return a.updated!=b.updated?a.updated>b.updated:a.id>b.id;});return result;
}
bool SessionStore::inUse(const std::string& id) const {
#ifdef _WIN32
    const auto path=directory(id)/"session.lock";if(!std::filesystem::exists(path))return false;
    HANDLE lock=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(lock==INVALID_HANDLE_VALUE)return true;CloseHandle(lock);
#else
    const auto path=directory(id)/"session.lock";
    const int fd=::open(path.c_str(),O_RDWR|O_CLOEXEC);if(fd<0)return std::filesystem::exists(path);
    const bool busy=flock(fd,LOCK_EX|LOCK_NB)!=0;::close(fd);return busy;
#endif
    return false;
}
void SessionStore::erase(const std::string& id) const {const auto path=std::filesystem::absolute(directory(id));require(!inUse(id),"Session is currently running");SessionFiles::eraseDirectory(path);}
std::vector<std::string> SessionStore::resolveMods(const ModRegistry& catalog,const std::vector<std::string>& selected) {
    std::set<std::string> needed(selected.begin(),selected.end());
    std::function<void(const std::string&)> visit=[&](const std::string& id){
        const auto it=std::find_if(catalog.ordered.begin(),catalog.ordered.end(),[&](const ModManifest& m){return m.id==id;});
        require(it!=catalog.ordered.end(),"Mod unavailable: "+id);
        for(const auto& dep:it->dependencies) if(needed.insert(dep).second) visit(dep);
    };
    for(const auto& id:selected) visit(id);
    std::vector<std::string> result;for(const auto& mod:catalog.ordered) if(needed.count(mod.id)){for(const auto& conflict:mod.conflicts)if(needed.count(conflict)){diagnostics::conflict(mod.id,conflict);require(false,"Incompatible mods: "+mod.id+" / "+conflict);}result.push_back(mod.id);}return result;
}
std::vector<WorldPreset> SessionStore::presets(const ModRegistry& catalog,std::vector<std::string>& warnings) {
    std::vector<WorldPreset> result;
    for(const auto& mod:catalog.ordered) {
        if(!mod.files->exists("server/worlds.json")) continue;
        try {
            auto bytes=mod.files->readBytes("server/worlds.json");require(bytes.size()<=65536,"worlds.json exceeds 64 KiB");
            auto j=J::parse(bytes);require(j.is_array()&&j.size()<=16,"worlds.json must contain up to 16 presets");
            std::vector<WorldPreset> staged;std::set<std::string> ids;
            for(const auto& item:j) {
                WorldPreset w;const std::string local=item.at("id");require(validId(local)&&ids.insert(local).second,"Invalid/duplicate world ID");
                w.id=mod.id+"."+local;w.owner=mod.id;w.title=item.at("name");require(!w.title.empty()&&w.title.size()<=120,"Invalid world title");w.room=roomRead(item.at("room"));roomCheck(w.room,true);
                if(item.contains("objects")) {require(item["objects"].is_array()&&item["objects"].size()<=48,"Too many world objects");for(const auto& object:item["objects"]) {const std::string prefab=object.at("prefab");require(prefab.rfind(mod.id+".",0)==0&&catalog.prefabs.find(prefab),"World prefab must belong to its mod");w.objects.push_back({prefab,position(object.at("position")),mod.id});}}
                staged.push_back(std::move(w));
            }result.insert(result.end(),staged.begin(),staged.end());
        }catch(const std::exception& e){warnings.push_back(mod.id+": "+e.what());}
    }return result;
}
}
