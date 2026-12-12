#include "MaterialRegistry.h"
#include <algorithm>
#include <cmath>

namespace nc::materials {
namespace {
bool range(double v,double lo,double hi){return std::isfinite(v)&&v>=lo&&v<=hi;}
bool name(const std::string&s){if(s.empty()||s.size()>64||s[0]<'a'||s[0]>'z')return false;for(char c:s)if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'))return false;return true;}
bool color(const std::array<float,3>&v,float max){return range(v[0],0,max)&&range(v[1],0,max)&&range(v[2],0,max);}
bool path(const std::string&p,const char*prefix){
    if(p.empty())return true;
    if(p.size()>200||p.rfind(prefix,0)!=0||p.back()=='/'||p.find_first_of("\\:\0",0,3)!=std::string::npos)return false;
    for(std::size_t at=0;at<p.size();){auto end=p.find('/',at);auto part=p.substr(at,end==std::string::npos?end:end-at);if(part.empty()||part=="."||part=="..")return false;if(end==std::string::npos)break;at=end+1;}return true;
}
}
bool validId(const std::string&id){const auto at=id.find(':');return at!=std::string::npos&&name(id.substr(0,at))&&name(id.substr(at+1));}
const char* validate(const Definition&d){
    if(!validId(d.id)||!d.version||d.version>1000000)return "invalid_material_id_or_version";
    const auto&p=d.physics;const auto&v=d.visual;
    for(const auto&m:p.mechanics){
        if(m.first=="poisson_ratio"){if(!range(m.second,0,.499))return "invalid_mechanical_property";}
        else if(m.first=="young_modulus"||m.first=="tensile_strength"||m.first=="compressive_strength"||m.first=="yield_strength"||m.first=="fracture_toughness"||m.first=="fracture_energy"||m.first=="shear_yield_strength"){if(!range(m.second,.000001,1e13))return "invalid_mechanical_property";}
        else if(m.first=="grain_angle_rad"){if(!range(m.second,-3.141593,3.141593))return "invalid_grain_angle";}
        else if(m.first=="cross_grain_factor"){if(!range(m.second,.1,10))return "invalid_cross_grain_factor";}
        else return "unknown_mechanical_property";
    }
    if(!range(p.density,.001,100000)||!range(p.friction,0,1)||!range(p.restitution,0,1)||!range(p.hardness,0,1)||!range(p.fractureResistance,0,1)||!name(p.fractureGroup))return "invalid_material_physics";
    if(!color(v.color,1)||!color(v.emission,10000)||!range(v.metallic,0,1)||!range(v.roughness,0,1)||!range(v.opacity,0,1)||!range(v.alphaCutoff,0,1)||(v.alphaMode!="opaque"&&v.alphaMode!="mask"&&v.alphaMode!="blend"))return "invalid_material_visual";
    for(const auto*p:{&v.baseColorTexture,&v.normalTexture,&v.emissionTexture,&v.metallicRoughnessTexture,&v.occlusionTexture})if(!path(*p,"textures/"))return "invalid_material_texture_path";
    if(!path(v.package,"shaders/")||!path(v.resource,"materials/"))return "invalid_material_shader_path";
    if(d.metadata.size()>16)return "material_metadata_limit";
    for(const auto&v:d.metadata)if(v.first.empty()||v.first.size()>64||v.second.size()>256||v.first.find('\0')!=std::string::npos||v.second.find('\0')!=std::string::npos)return "invalid_material_metadata";
    return nullptr;
}
const char* validate(const Overrides&o){
    if((o.density&&!range(*o.density,.001,100000))||(o.mass&&!range(*o.mass,.001,10000))||(o.friction&&!range(*o.friction,0,1))||(o.restitution&&!range(*o.restitution,0,1)))return "invalid_material_physics_override";
    if((o.color&&!color(*o.color,1))||(o.emission&&!color(*o.emission,10000))||(o.metallic&&!range(*o.metallic,0,1))||(o.roughness&&!range(*o.roughness,0,1))||(o.opacity&&!range(*o.opacity,0,1)))return "invalid_material_visual_override";
    return nullptr;
}
double combineFriction(double a,double b){return std::sqrt(a*b);}
double combineRestitution(double a,double b){return std::max(a,b);}
Registry::Registry(){
    auto add=[&](const char*id,Physical p,SurfaceMaterial v){Definition d;d.id=id;d.owner="core";d.physics=std::move(p);d.visual=std::move(v);d.revision=++revision_;definitions_.emplace(d.id,std::move(d));};
    SurfaceMaterial v;v.color={.55f,.55f,.54f};v.roughness=.12f;add("core:concrete",{2400,.65,.05,.8,.8,false,"brittle"},v);
    v={};v.color={.48f,.30f,.14f};v.roughness=.10f;add("core:wood",{650,.55,.15,.35,.45,true,"wood"},v);
    v={};v.color={.56f,.58f,.61f};v.metallic=1;v.roughness=.28f;add("core:steel",{7800,.5,.1,.95,.95,false,"metal"},v);
    v={};v.color={.75f,.86f,.9f};v.roughness=.08f;v.opacity=.28f;v.alphaMode="blend";v.doubleSided=true;add("core:glass",{2500,.35,.1,.6,.12,true,"brittle"},v);
    v={};v.color={.025f,.025f,.03f};v.roughness=.9f;add("core:rubber",{1100,.95,.85,.3,.4,true,"elastic"},v);
    v={};v.color={.65f,.8f,1};v.emission={2.6f,3.2f,4};add("core:emissive_panel",{1200,.5,.05,.5,.4,false,"panel"},v);
    // Nominal unreinforced concrete for opt-in damage models; ordinary rigid
    // bodies remain rigid until a mod explicitly binds a damage model.
    auto& concrete=definitions_.at("core:concrete").physics;concrete.breakable=true;
    concrete.mechanics={{"young_modulus",30e9},{"tensile_strength",3e6},{"compressive_strength",30e6},{"fracture_energy",100}};
    definitions_.at("core:steel").physics.mechanics={{"young_modulus",200e9},{"yield_strength",250e6}};

    auto variant=[&](const char* id,const char* parent,const char* label,float roughness,float metallic,
                     std::array<float,3> baseColor){
        auto definition=definitions_.at(parent);
        definition.id=id;
        definition.revision=++revision_;
        definition.metadata["name"]=label;
        definition.visual.roughness=roughness;
        definition.visual.metallic=metallic;
        definition.visual.color=baseColor;
        definitions_.emplace(id,std::move(definition));
    };
    variant("core:mirror","core:steel","Mirror",0.f,1.f,{.94f,.95f,.97f});
    variant("core:polished_metal","core:steel","Polished Metal",.18f,1.f,{.75f,.64f,.48f});
    variant("core:glossy_paint","core:wood","Glossy Paint",.24f,0.f,{.08f,.24f,.66f});
    variant("core:rough_concrete","core:concrete","Rough Concrete",.85f,0.f,{.55f,.55f,.54f});
    variant("core:matte_wood","core:wood","Matte Wood",.76f,0.f,{.48f,.30f,.14f});
    variant("core:ultra_black","core:wood","Ultra-black",.80f,1.f,{.002f,.002f,.002f});
}
const char* Registry::put(Definition d,const std::string&owner,bool replace){
    if(auto error=validate(d))return error;
    if(!name(owner)||owner=="core"||d.id.substr(0,d.id.find(':'))!=owner)return "material_namespace_forbidden";
    const auto old=definitions_.find(d.id);
    if(old!=definitions_.end()&&(!replace||old->second.owner!=owner))return "material_id_conflict";
    if(replace&&old==definitions_.end())return "unknown_material";
    std::size_t own=0;for(const auto&v:definitions_)own+=v.second.owner==owner;
    if(old==definitions_.end()&&(own>=64||definitions_.size()>=512))return "material_registry_limit";
    d.owner=owner;d.revision=++revision_;definitions_.insert_or_assign(d.id,std::move(d));return nullptr;
}
const char* Registry::remove(const std::string&id,const std::string&owner){auto at=definitions_.find(id);if(at==definitions_.end())return "unknown_material";if(at->second.owner!=owner||owner=="core")return "material_owner_forbidden";definitions_.erase(at);++revision_;return nullptr;}
void Registry::removeOwner(const std::string&owner){if(owner=="core")return;for(auto it=definitions_.begin();it!=definitions_.end();)if(it->second.owner==owner){it=definitions_.erase(it);++revision_;}else ++it;}
const Physical* Registry::physical(const std::string& id) const {
    const auto at = definitions_.find(id);
    return at == definitions_.end() ? nullptr : &at->second.physics;
}
std::optional<Definition> Registry::get(const std::string&id)const{const auto at=definitions_.find(id);return at==definitions_.end()?std::nullopt:std::optional<Definition>(at->second);}
Definition Registry::resolve(const Instance&i)const{
    const auto at=definitions_.find(i.id);auto d=at==definitions_.end()?definitions_.at("core:concrete"):at->second;const auto&o=i.overrides;
    if(o.density)d.physics.density=*o.density;if(o.friction)d.physics.friction=*o.friction;if(o.restitution)d.physics.restitution=*o.restitution;
    if(o.color)d.visual.color=*o.color;if(o.emission)d.visual.emission=*o.emission;if(o.metallic)d.visual.metallic=*o.metallic;if(o.roughness)d.visual.roughness=*o.roughness;if(o.opacity)d.visual.opacity=*o.opacity;
    return d;
}
std::vector<Definition> Registry::list()const{std::vector<Definition> result;for(const auto&d:definitions_)result.push_back(d.second);return result;}
}
