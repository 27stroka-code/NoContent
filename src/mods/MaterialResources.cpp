#include "MaterialResources.h"
#include "json.hpp"
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace nc {
namespace {
using Json=nlohmann::json;
void need(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
Json json(const ModFileSystem&files,const std::string&path){auto b=files.readBytes(path);need(b.size()<=128*1024,"material_descriptor_limit");return Json::parse(b);}
void fields(const Json&j,std::initializer_list<const char*> names){need(j.is_object(),"invalid_material_object");for(auto i=j.begin();i!=j.end();++i){bool known=false;for(auto n:names)known|=i.key()==n;need(known,"unknown_material_field");}}
float scalar(const Json&j,const char*key,float def,float max=1){if(!j.contains(key))return def;need(j[key].is_number(),"invalid_material_number");float v=j[key].get<float>();need(std::isfinite(v)&&v>=0&&v<=max,"invalid_material_number");return v;}
std::array<float,3> color(const Json&j,const char*key,std::array<float,3> def,float max=1){if(!j.contains(key))return def;const auto&a=j[key];need(a.is_array()&&a.size()==3,"invalid_material_color");for(int i=0;i<3;++i){need(a[i].is_number(),"invalid_material_color");def[i]=a[i].get<float>();need(std::isfinite(def[i])&&def[i]>=0&&def[i]<=max,"invalid_material_color");}return def;}
}
bool materialResourcePath(const std::string&p,const char*prefix){
    if(p.empty()||p.size()>200||p.rfind(prefix,0)!=0||p.back()=='/'||p.find('\\')!=std::string::npos||p.find(':')!=std::string::npos||p.find('\0')!=std::string::npos)return false;
    for(std::size_t at=0;at<p.size();){auto end=p.find('/',at);auto part=p.substr(at,end==std::string::npos?end:end-at);if(part.empty()||part=="."||part=="..")return false;if(end==std::string::npos)break;at=end+1;}return true;
}
std::string shaderFingerprint(const std::vector<std::uint8_t>&b){std::uint64_t h=14695981039346656037ull;for(auto v:b){h^=v;h*=1099511628211ull;}std::ostringstream out;out<<std::hex<<std::setw(16)<<std::setfill('0')<<h;return out.str();}
std::shared_ptr<const SurfaceMaterial> readSurfaceMaterial(const ModFileSystem&files,const std::string&path){
    need(materialResourcePath(path,"materials/"),"invalid_material_path");auto j=json(files,path);
    fields(j,{"experimental_version","color_space","fallback","shader_package"});
    need(j.at("experimental_version").is_number_integer()&&j.at("experimental_version")==0,"unsupported_material_version");need(j.at("color_space")=="linear","material_color_space_required");
    auto result=std::make_shared<SurfaceMaterial>();const auto&f=j.at("fallback");fields(f,{"base_color","metallic","roughness","emission"});
    need(f.contains("base_color")&&f.contains("metallic")&&f.contains("roughness"),"complete_pbr_fallback_required");
    result->color=color(f,"base_color",result->color);result->emission=color(f,"emission",result->emission,10000);result->metallic=scalar(f,"metallic",0);result->roughness=scalar(f,"roughness",.85f);
    if(!j.contains("shader_package"))return result;
    // An optional shader must never turn a valid map into a failed mod/room fallback.
    try{
        result->package=j.at("shader_package").get<std::string>();need(materialResourcePath(result->package,"shaders/"),"invalid_shader_package_path");auto p=json(files,result->package);
        fields(p,{"experimental_version","abi","variants"});need(p.at("experimental_version").is_number_integer()&&p.at("experimental_version")==0&&p.at("abi")=="nc.surface_color.v0","unsupported_surface_abi");
        const auto&variants=p.at("variants");need(variants.is_object()&&!variants.empty()&&variants.size()<=512,"shader_variant_limit");
        for(auto it=variants.begin();it!=variants.end();++it){
            const auto&name=it.key();need(name.size()<140&&name.rfind("mesh_",0)==0&&name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.")==std::string::npos,"invalid_shader_variant");
            fields(it.value(),{"file","baseline_fnv64"});SurfaceVariant v{it.value().at("file").get<std::string>(),it.value().at("baseline_fnv64").get<std::string>()};
            need(materialResourcePath(v.file,"shaders/")&&v.file.size()>5&&v.file.substr(v.file.size()-5)==".sdat","invalid_shader_variant_path");
            need(v.baseline.size()==16&&v.baseline.find_first_not_of("0123456789abcdef")==std::string::npos,"invalid_shader_fingerprint");result->variants.emplace(name,std::move(v));
        }
    }catch(const std::exception&){result->variants.clear();result->diagnostic="shader_package_invalid";}
    return result;
}
}
