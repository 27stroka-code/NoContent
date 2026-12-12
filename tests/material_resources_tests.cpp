#include "mods/MaterialResources.h"
#include "mods/ModRegistry.h"
#include <iostream>
#include <stdexcept>
#include <map>

namespace {
void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
template<class F>void rejects(F f){try{f();}catch(const std::exception&){return;}throw std::runtime_error("invalid material accepted");}
struct Files: nc::ModFileSystem {
    std::map<std::string,std::string>data;std::string name="surface-fixture";
    bool exists(const std::string&p)const override{return data.count(p)!=0;}
    std::vector<std::uint8_t> readBytes(const std::string&p)const override{const auto&s=data.at(p);return {s.begin(),s.end()};}
    std::vector<std::string>files()const override{return{};}
    const std::string&source()const override{return name;}
};
}
int main(){try{
    Files f;const std::string valid=R"({"experimental_version":0,"color_space":"linear","fallback":{"base_color":[0.2,0.4,0.6],"metallic":0,"roughness":0.8,"emission":[1,2,3]},"shader_package":"shaders/generated/package.json"})";
    f.data["materials/test.json"]=valid;
    auto material=nc::readSurfaceMaterial(f,"materials/test.json");check(material->diagnostic=="shader_package_invalid"&&material->color[1]==.4f&&material->emission[2]==3,"missing optional shader removed fallback");
    f.data["shaders/generated/package.json"]=R"({"experimental_version":0,"abi":"nc.surface_color.v0","variants":{"mesh_PucNor_glsl410.sdat":{"file":"shaders/generated/x.sdat","baseline_fnv64":"0123456789abcdef"}}})";
    material=nc::readSurfaceMaterial(f,"materials/test.json");check(material->diagnostic.empty()&&material->variants.size()==1,"valid surface package rejected");
    for(const auto&p:{"../x","materials/../x","materials/x/","materials//x","C:/materials/x","materials\\x","materials/x:stream"})rejects([&]{nc::readSurfaceMaterial(f,p);});
    for(const auto&bad:{
        R"({"experimental_version":1,"color_space":"linear","fallback":{"base_color":[1,1,1],"metallic":0,"roughness":1}})",
        R"({"experimental_version":0,"color_space":"srgb","fallback":{"base_color":[1,1,1],"metallic":0,"roughness":1}})",
        R"({"experimental_version":0,"color_space":"linear","fallback":{"metallic":0,"roughness":1}})",
        R"({"experimental_version":0,"color_space":"linear","fallback":{"base_color":[1,1,2],"metallic":0,"roughness":1}})",
        R"({"experimental_version":0,"color_space":"linear","fallback":{"base_color":[1,1,1],"metallic":true,"roughness":1}})",
        R"({"experimental_version":0,"color_space":"linear","fallback":{"base_color":[1,1,1],"metallic":0,"roughness":1,"transmission":1}})"}){
        f.data["materials/test.json"]=bad;rejects([&]{nc::readSurfaceMaterial(f,"materials/test.json");});
    }
    f.data["materials/test.json"]=valid;f.data["shaders/generated/package.json"]=R"({"experimental_version":0,"abi":"nc.surface_color.v0","variants":{"mesh_PucNor_glsl410.sdat":{"file":"shaders/../../outside.sdat","baseline_fnv64":"0123456789abcdef"}}})";
    material=nc::readSurfaceMaterial(f,"materials/test.json");check(!material->diagnostic.empty()&&material->variants.empty(),"shader traversal admitted");
    check(nc::shaderFingerprint({})=="cbf29ce484222325","FNV baseline contract changed");
    const auto examples=nc::ModRegistry::load(NC_LIGHT_EXAMPLES,true);check(examples.visuals.count("surface_sdk_v0.sample")&&examples.visuals.at("surface_sdk_v0.sample").surfaceMaterial,"real SDK example not registered");
    std::cout<<"Surface SDK: complete linear PBR fallback, optional shader failures, version/path/type/field validation and real mod registration PASS\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
