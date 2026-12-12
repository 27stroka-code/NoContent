#include "LightingJson.h"
#include <stdexcept>
#include <algorithm>
#include <cmath>
namespace nc {
namespace {
using J=nlohmann::json;
void require(bool b){if(!b)throw std::runtime_error("Invalid or unsupported lighting save");}
void keys(const J&j,std::initializer_list<const char*>names){require(j.is_object());for(auto i=j.begin();i!=j.end();++i)require(std::any_of(names.begin(),names.end(),[&](const char*n){return i.key()==n;}));}
float number(const J&j,const char*k){const auto&v=j.at(k);require(v.is_number());double d=v.get<double>();require(std::isfinite(d)&&std::abs(d)<=1e8);return float(d);}
bool boolean(const J&j,const char*k){const auto&v=j.at(k);require(v.is_boolean());return v.get<bool>();}
gi::Vec color(const J&j,const char*k){const auto&v=j.at(k);require(v.is_array()&&v.size()==3);gi::Vec result;float*out[]{&result.x,&result.y,&result.z};for(int i=0;i<3;++i){require(v[i].is_number());double d=v[i].get<double>();require(std::isfinite(d)&&std::abs(d)<=1e8);*out[i]=float(d);}return result;}
J vector(gi::Vec v){return J::array({v.x,v.y,v.z});}
J profileJson(const lighting::Profile&p){J j={{"ambient",p.ambient},{"ambient_color",vector(p.ambientColor)},{"fog",p.fog},{"fog_color",vector(p.fogColor)},{"fog_start",p.fogStart},{"fog_end",p.fogEnd},{"sun_intensity",p.sunIntensity},{"sun_color",vector(p.sunColor)}};if(p.hdr||p.exposure!=1){j["hdr"]=p.hdr;j["exposure"]=p.exposure;}return j;}
lighting::Profile profileRead(const J&j){keys(j,{"ambient","ambient_color","fog","fog_color","fog_start","fog_end","sun_intensity","sun_color","hdr","exposure"});lighting::Profile p;
    p.ambient=number(j,"ambient");p.ambientColor=color(j,"ambient_color");p.fog=boolean(j,"fog");p.fogColor=color(j,"fog_color");p.fogStart=number(j,"fog_start");p.fogEnd=number(j,"fog_end");p.sunIntensity=number(j,"sun_intensity");p.sunColor=color(j,"sun_color");if(j.contains("hdr"))p.hdr=boolean(j,"hdr");if(j.contains("exposure"))p.exposure=number(j,"exposure");return p;}
}
nlohmann::json lightingJson(const lighting::LightingSave&s){
    require(lighting::validLightingSave(s));J lights=J::array();
    for(const auto&l:s.lights){const auto&d=l.properties;J light={{"owner",l.owner},{"name",l.name},{"position",vector(d.position)},{"color",vector(d.color)},{"intensity",d.intensity},{"range",d.range},{"priority",d.priority},{"enabled",d.enabled},{"shadows",d.shadows},{"gi",d.gi},{"entity",d.entity}};
        if(d.candela)light["units"]="cd";
        if(d.linearColor)light["color_space"]="linear";
        if(d.kind!=gi::LightType::point){light["kind"]=lighting::kindName(d.kind);light["direction"]=vector(d.direction);light["inner_cone"]=d.innerCone;light["outer_cone"]=d.outerCone;}
        lights.push_back(std::move(light));}
    J j={{"experimental_version",0},{"units","legacy"},{"authority",s.authority},{"lights",lights}};
    if(s.profile)j["profile"]={{"owner",s.profile->owner},{"properties",profileJson(s.profile->properties)}};return j;
}
lighting::LightingSave lightingRead(const nlohmann::json&j){
    keys(j,{"experimental_version","units","authority","lights","profile"});require(j.at("experimental_version").is_number_integer()&&j.at("experimental_version")==0&&j.at("units")=="legacy");
    lighting::LightingSave s;s.authority=j.at("authority").get<std::string>();const auto&lights=j.at("lights");require(lights.is_array()&&lights.size()<=lighting::LightRegistry::maxLights);
    for(const auto&l:lights){keys(l,{"owner","name","position","color","intensity","range","priority","enabled","shadows","gi","entity","units","color_space","kind","direction","inner_cone","outer_cone"});lighting::SavedLight out;out.owner=l.at("owner").get<std::string>();out.name=l.at("name").get<std::string>();auto&d=out.properties;
        if(l.contains("units")){require(l.at("units")=="cd"||l.at("units")=="legacy");d.candela=l.at("units")=="cd";}
        if(l.contains("color_space")){require(l.at("color_space")=="linear");d.linearColor=true;}
        if(l.contains("kind")){const auto kind=lighting::parseKind(l.at("kind").get<std::string>());require(bool(kind));d.kind=*kind;
            d.direction=color(l,"direction");d.innerCone=number(l,"inner_cone");d.outerCone=number(l,"outer_cone");}
        d.position=color(l,"position");d.color=color(l,"color");d.intensity=number(l,"intensity");d.range=number(l,"range");
        require(l.at("priority").is_number_integer()&&l.at("priority")>=0&&l.at("priority")<=3);d.priority=l.at("priority").get<unsigned>();
        d.enabled=boolean(l,"enabled");d.shadows=boolean(l,"shadows");d.gi=boolean(l,"gi");d.persistent=true;
        require(l.at("entity").is_number_integer()&&l.at("entity")>=0&&l.at("entity")<=9007199254740991ull);d.entity=l.at("entity").get<std::uint64_t>();s.lights.push_back(std::move(out));
    }
    if(j.contains("profile")){const auto&p=j.at("profile");keys(p,{"owner","properties"});s.profile=lighting::OwnedProfile{p.at("owner").get<std::string>(),profileRead(p.at("properties"))};}
    require(lighting::validLightingSave(s));return s;
}
}
