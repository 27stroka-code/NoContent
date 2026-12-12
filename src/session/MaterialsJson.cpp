#include "MaterialsJson.h"
#include <stdexcept>
namespace nc {
nlohmann::json materialInstanceJson(const materials::Instance&i){
    using J=nlohmann::json;J p=J::object(),v=J::object();const auto&o=i.overrides;
    if(o.density)p["density"]=*o.density;if(o.mass)p["mass"]=*o.mass;if(o.friction)p["friction"]=*o.friction;if(o.restitution)p["restitution"]=*o.restitution;
    if(o.color)v["base_color"]=*o.color;if(o.emission)v["emission"]=*o.emission;if(o.metallic)v["metallic"]=*o.metallic;if(o.roughness)v["roughness"]=*o.roughness;if(o.opacity)v["opacity"]=*o.opacity;
    return {{"id",i.id},{"physics",p},{"visual",v}};
}
materials::Instance materialInstanceRead(const nlohmann::json&j){
    auto known=[](const nlohmann::json&v,std::initializer_list<const char*> keys){if(!v.is_object())throw std::runtime_error("invalid_saved_material");for(auto it=v.begin();it!=v.end();++it){bool ok=false;for(auto key:keys)ok|=it.key()==key;if(!ok)throw std::runtime_error("invalid_saved_material_field");}};
    known(j,{"id","physics","visual"});materials::Instance i;i.id=j.at("id").get<std::string>();if(!i.id.empty()&&!materials::validId(i.id))throw std::runtime_error("invalid_saved_material_id");auto&o=i.overrides;
    if(j.contains("physics")){const auto&p=j["physics"];known(p,{"density","mass","friction","restitution"});
        if(p.contains("density"))o.density=p["density"].get<double>();if(p.contains("mass"))o.mass=p["mass"].get<double>();if(p.contains("friction"))o.friction=p["friction"].get<double>();if(p.contains("restitution"))o.restitution=p["restitution"].get<double>();}
    if(j.contains("visual")){const auto&v=j["visual"];known(v,{"base_color","emission","metallic","roughness","opacity"});
        if(v.contains("base_color"))o.color=v["base_color"].get<std::array<float,3>>();if(v.contains("emission"))o.emission=v["emission"].get<std::array<float,3>>();if(v.contains("metallic"))o.metallic=v["metallic"].get<float>();if(v.contains("roughness"))o.roughness=v["roughness"].get<float>();if(v.contains("opacity"))o.opacity=v["opacity"].get<float>();}
    if(auto error=materials::validate(o))throw std::runtime_error(error);return i;
}
}
