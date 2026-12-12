#include "LuaMaterials.h"
#include "color/LuaColor.h"
#include "mods/MaterialResources.h"
#include "lua.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string_view>

namespace nc::materials {
namespace {
void field(lua_State*L,int t,const char*k){lua_pushstring(L,k);lua_rawget(L,t);}
bool oneEdit(std::string_view a,std::string_view b) {
    if(a.size()>b.size())std::swap(a,b);
    if(b.size()-a.size()>1)return false;
    const auto mismatch=std::mismatch(a.begin(),a.end(),b.begin());
    const auto offset=static_cast<std::size_t>(mismatch.first-a.begin());
    if(a.size()==b.size())return offset<a.size() && a.substr(offset+1)==b.substr(offset+1);
    return a.substr(offset)==b.substr(offset+1);
}
bool known(lua_State*L,int t,std::initializer_list<const char*> names,
           std::string* detail=nullptr,std::string_view prefix={}){
    if(lua_type(L,t)!=LUA_TTABLE)return false;t=lua_absindex(L,t);
    lua_pushnil(L);while(lua_next(L,t)){size_t n=0;const char*k=lua_type(L,-2)==LUA_TSTRING?lua_tolstring(L,-2,&n):nullptr;bool ok=false;if(k)for(auto name:names)if(std::string_view(k,n)==name)ok=true;lua_pop(L,1);if(!ok){
        if(detail){
            const auto key=k?std::string_view(k,std::min(n,std::size_t(80))):std::string_view("<non-string key>");
            *detail="Unknown field "+std::string(prefix)+std::string(key);
            const char* suggestion=nullptr;
            if(k)for(auto name:names)if(oneEdit(key,name)){
                if(suggestion){suggestion=nullptr;break;}
                suggestion=name;
            }
            if(suggestion)*detail+="; did you mean "+std::string(prefix)+suggestion+"?";
        }
        lua_pop(L,1);return false;
    }}return true;
}
template<class T>bool number(lua_State*L,int t,const char*k,T&value){field(L,t,k);bool ok=true;if(!lua_isnil(L,-1)){if(lua_type(L,-1)!=LUA_TNUMBER)ok=false;else{double v=lua_tonumber(L,-1);ok=std::isfinite(v);value=T(v);}}lua_pop(L,1);return ok;}
bool text(lua_State*L,int t,const char*k,std::string&value,std::size_t limit=200){field(L,t,k);bool ok=true;if(!lua_isnil(L,-1)){size_t n=0;const char*v=lua_type(L,-1)==LUA_TSTRING?lua_tolstring(L,-1,&n):nullptr;ok=v&&n<=limit&&!std::memchr(v,0,n);if(ok)value.assign(v,n);}lua_pop(L,1);return ok;}
bool boolean(lua_State*L,int t,const char*k,bool&v){field(L,t,k);const bool ok=lua_isnil(L,-1)||lua_isboolean(L,-1);if(!lua_isnil(L,-1))v=lua_toboolean(L,-1)!=0;lua_pop(L,1);return ok;}
bool color(lua_State*L,int t,const char*k,std::array<float,3>&v){
    field(L,t,k);bool ok=true;if(!lua_isnil(L,-1)){
        if(nc::color::tagged(L,lua_absindex(L,-1))){
            nc::color::Color value;ok=nc::color::read(L,lua_absindex(L,-1),value);
            if(ok)try{value=nc::color::convert(value,nc::color::Space::linear);v={float(value.x),float(value.y),float(value.z)};}catch(...){ok=false;}
            lua_pop(L,1);return ok;
        }
        if(lua_type(L,-1)!=LUA_TTABLE||lua_rawlen(L,-1)!=3)ok=false;
        else{int a=lua_absindex(L,-1);lua_pushnil(L);while(lua_next(L,a)){ok=ok&&lua_isinteger(L,-2)&&lua_tointeger(L,-2)>=1&&lua_tointeger(L,-2)<=3;lua_pop(L,1);}
            for(int i=0;i<3;++i){lua_rawgeti(L,a,i+1);if(lua_type(L,-1)!=LUA_TNUMBER||!std::isfinite(lua_tonumber(L,-1)))ok=false;else v[i]=float(lua_tonumber(L,-1));lua_pop(L,1);}}
    }lua_pop(L,1);return ok;
}
bool alpha(lua_State*L,int t,const char*k,float& opacity){
    field(L,t,"opacity");bool explicitOpacity=!lua_isnil(L,-1);lua_pop(L,1);if(explicitOpacity)return true;
    field(L,t,k);bool ok=true;if(nc::color::tagged(L,lua_absindex(L,-1))){nc::color::Color c;ok=nc::color::read(L,lua_absindex(L,-1),c);if(ok)opacity=float(c.alpha);}lua_pop(L,1);return ok;
}
template<class T,class F>bool optional(lua_State*L,int t,const char*k,std::optional<T>&v,F read){field(L,t,k);bool exists=!lua_isnil(L,-1);lua_pop(L,1);if(!exists)return true;v=T{};return read(L,t,k,*v);}
void str(lua_State*L,const char*k,const std::string&v){lua_pushlstring(L,v.data(),v.size());lua_setfield(L,-2,k);}
void num(lua_State*L,const char*k,double v){lua_pushnumber(L,v);lua_setfield(L,-2,k);}
void col(lua_State*L,const char*k,const std::array<float,3>&v){lua_createtable(L,3,0);for(int i=0;i<3;++i){lua_pushnumber(L,v[i]);lua_rawseti(L,-2,i+1);}lua_setfield(L,-2,k);}
}
const char* readDefinition(lua_State*L,int t,Definition&d,std::string* detail){
    t=lua_absindex(L,t);d={};
    if(!known(L,t,{"id","version","experimental_version","physics","visual","metadata","owner","revision"},detail)||!text(L,t,"id",d.id,129))return "invalid_material_definition";
    field(L,t,"experimental_version");bool version=lua_isnil(L,-1)||(lua_isinteger(L,-1)&&lua_tointeger(L,-1)==apiVersion);lua_pop(L,1);if(!version)return "unsupported_material_version";
    field(L,t,"version");if(!lua_isnil(L,-1)){if(!lua_isinteger(L,-1)||lua_tointeger(L,-1)<1||lua_tointeger(L,-1)>1000000)version=false;else d.version=unsigned(lua_tointeger(L,-1));}lua_pop(L,1);if(!version)return "invalid_definition_version";
    field(L,t,"physics");if(!lua_isnil(L,-1)){const int p=lua_absindex(L,-1);auto&v=d.physics;
        bool ok=known(L,p,{"density","friction","restitution","hardness","fracture_resistance","breakable","fracture_group","mechanics"},detail,"physics.")&&number(L,p,"density",v.density)&&number(L,p,"friction",v.friction)&&number(L,p,"restitution",v.restitution)&&number(L,p,"hardness",v.hardness)&&number(L,p,"fracture_resistance",v.fractureResistance)&&boolean(L,p,"breakable",v.breakable)&&text(L,p,"fracture_group",v.fractureGroup,64);
        field(L,p,"mechanics");if(!lua_isnil(L,-1)){
            if(lua_type(L,-1)!=LUA_TTABLE)ok=false;
            else {const int table=lua_absindex(L,-1);lua_pushnil(L);while(lua_next(L,table)){
                size_t n=0;const char*key=lua_type(L,-2)==LUA_TSTRING?lua_tolstring(L,-2,&n):nullptr;
                if(!key||n>32||lua_type(L,-1)!=LUA_TNUMBER||v.mechanics.size()>=8)ok=false;
                else v.mechanics.emplace(std::string(key,n),lua_tonumber(L,-1));lua_pop(L,1);
            }}
        }lua_pop(L,1);
        if(!ok){lua_pop(L,1);return "invalid_material_physics";}}
    lua_pop(L,1);
    field(L,t,"visual");if(!lua_isnil(L,-1)){const int p=lua_absindex(L,-1);auto&v=d.visual;
        double strength=1;bool ok=known(L,p,{"base_color","roughness","metallic","emissive_color","emissive_strength","opacity","alpha_mode","alpha_cutoff","double_sided","base_color_texture","normal_map","emissive_texture","metallic_roughness_texture","occlusion_texture","surface_resource","color_space","shader_diagnostic"},detail,"visual.")&&color(L,p,"base_color",v.color)&&color(L,p,"emissive_color",v.emission)&&number(L,p,"roughness",v.roughness)&&number(L,p,"metallic",v.metallic)&&number(L,p,"opacity",v.opacity)&&number(L,p,"alpha_cutoff",v.alphaCutoff)&&number(L,p,"emissive_strength",strength)&&strength>=0&&strength<=10000&&text(L,p,"alpha_mode",v.alphaMode,16)&&boolean(L,p,"double_sided",v.doubleSided)&&text(L,p,"base_color_texture",v.baseColorTexture)&&text(L,p,"normal_map",v.normalTexture)&&text(L,p,"emissive_texture",v.emissionTexture)&&text(L,p,"metallic_roughness_texture",v.metallicRoughnessTexture)&&text(L,p,"occlusion_texture",v.occlusionTexture);
        field(L,p,"color_space");if(!lua_isnil(L,-1))ok=ok&&lua_type(L,-1)==LUA_TSTRING&&std::string_view(lua_tostring(L,-1),lua_rawlen(L,-1))=="linear";lua_pop(L,1);
        ok=ok&&text(L,p,"surface_resource",v.resource);
        ok=ok&&alpha(L,p,"base_color",v.opacity);
        for(auto&c:v.emission)c=float(c*strength);
        if(!ok){lua_pop(L,1);return "invalid_material_visual";}}
    lua_pop(L,1);
    field(L,t,"metadata");if(!lua_isnil(L,-1)){
        if(lua_type(L,-1)!=LUA_TTABLE){lua_pop(L,1);return "invalid_material_metadata";}
        const int p=lua_absindex(L,-1);lua_pushnil(L);while(lua_next(L,p)){
            size_t kn=0,vn=0;const char*k=lua_type(L,-2)==LUA_TSTRING?lua_tolstring(L,-2,&kn):nullptr;const char*v=lua_type(L,-1)==LUA_TSTRING?lua_tolstring(L,-1,&vn):nullptr;
            if(!k||!v||!kn||kn>64||vn>256||d.metadata.size()>=16){lua_pop(L,3);return "invalid_material_metadata";}
            d.metadata.emplace(std::string(k,kn),std::string(v,vn));lua_pop(L,1);
        }
    }lua_pop(L,1);return validate(d);
}
const char* readOverrides(lua_State*L,int t,Overrides&o,bool patch){
    t=lua_absindex(L,t);if(!patch)o={};if(!known(L,t,{"physics","visual"}))return "invalid_material_overrides";
    if(patch){lua_pushnil(L);if(lua_next(L,t))lua_pop(L,2);else o={};}
    field(L,t,"physics");if(!lua_isnil(L,-1)){int p=lua_absindex(L,-1);
        bool ok=known(L,p,{"density","mass","friction","restitution"})&&optional(L,p,"density",o.density,number<double>)&&optional(L,p,"mass",o.mass,number<double>)&&optional(L,p,"friction",o.friction,number<double>)&&optional(L,p,"restitution",o.restitution,number<double>);
        if(!ok){lua_pop(L,1);return "invalid_material_physics_override";}}
    lua_pop(L,1);field(L,t,"visual");if(!lua_isnil(L,-1)){int p=lua_absindex(L,-1);
        bool ok=known(L,p,{"base_color","emission","roughness","metallic","opacity"})&&optional(L,p,"base_color",o.color,color)&&optional(L,p,"emission",o.emission,color)&&optional(L,p,"roughness",o.roughness,number<float>)&&optional(L,p,"metallic",o.metallic,number<float>)&&optional(L,p,"opacity",o.opacity,number<float>);
        field(L,p,"base_color");bool hasColor=nc::color::tagged(L,lua_absindex(L,-1));lua_pop(L,1);
        if(hasColor){float opacity=o.opacity.value_or(1);ok=ok&&alpha(L,p,"base_color",opacity);field(L,p,"opacity");bool explicitOpacity=!lua_isnil(L,-1);lua_pop(L,1);if(!explicitOpacity)o.opacity=opacity;}
        if(!ok){lua_pop(L,1);return "invalid_material_visual_override";}}
    lua_pop(L,1);return validate(o);
}
const char* readResources(Definition&d,const std::shared_ptr<const ModFileSystem>&files,const std::string&surface){
    auto&v=d.visual;
    try{
        if(!surface.empty()){
            if(!files)return "material_resources_unavailable";
            auto sdk=readSurfaceMaterial(*files,surface);v.package=sdk->package;v.variants=sdk->variants;v.diagnostic=sdk->diagnostic;
        }
        for(const auto*p:{&v.baseColorTexture,&v.normalTexture,&v.emissionTexture,&v.metallicRoughnessTexture,&v.occlusionTexture})if(!p->empty()){
            if(!files)return "material_resources_unavailable";auto bytes=files->readBytes(*p);if(bytes.empty()||bytes.size()>8*1024*1024)return "material_texture_size_limit";
        }
        d.files=files;return nullptr;
    }catch(const std::exception&){return "invalid_material_resource";}
}
void pushDefinition(lua_State*L,const Definition&d){
    lua_createtable(L,0,8);str(L,"id",d.id);str(L,"owner",d.owner);lua_pushinteger(L,d.version);lua_setfield(L,-2,"version");lua_pushinteger(L,lua_Integer(d.revision));lua_setfield(L,-2,"revision");lua_pushinteger(L,apiVersion);lua_setfield(L,-2,"experimental_version");
    lua_createtable(L,0,7);const auto&p=d.physics;num(L,"density",p.density);num(L,"friction",p.friction);num(L,"restitution",p.restitution);num(L,"hardness",p.hardness);num(L,"fracture_resistance",p.fractureResistance);str(L,"fracture_group",p.fractureGroup);lua_pushboolean(L,p.breakable);lua_setfield(L,-2,"breakable");lua_createtable(L,0,int(p.mechanics.size()));for(const auto&m:p.mechanics)num(L,m.first.c_str(),m.second);lua_setfield(L,-2,"mechanics");lua_setfield(L,-2,"physics");
    lua_createtable(L,0,16);const auto&v=d.visual;col(L,"base_color",v.color);col(L,"emissive_color",v.emission);num(L,"emissive_strength",1);num(L,"roughness",v.roughness);num(L,"metallic",v.metallic);num(L,"opacity",v.opacity);num(L,"alpha_cutoff",v.alphaCutoff);str(L,"alpha_mode",v.alphaMode);str(L,"color_space","linear");lua_pushboolean(L,v.doubleSided);lua_setfield(L,-2,"double_sided");str(L,"base_color_texture",v.baseColorTexture);str(L,"normal_map",v.normalTexture);str(L,"emissive_texture",v.emissionTexture);str(L,"metallic_roughness_texture",v.metallicRoughnessTexture);str(L,"occlusion_texture",v.occlusionTexture);lua_setfield(L,-2,"visual");
    lua_getfield(L,-1,"visual");str(L,"surface_resource",v.resource);str(L,"shader_diagnostic",v.diagnostic);lua_setfield(L,-2,"visual");
    lua_createtable(L,0,int(d.metadata.size()));for(const auto&m:d.metadata)str(L,m.first.c_str(),m.second);lua_setfield(L,-2,"metadata");
}
}
