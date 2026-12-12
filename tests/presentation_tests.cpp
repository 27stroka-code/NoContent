#include "mods/PresentationResources.h"
#include "mods/ModRegistry.h"
#include "json.hpp"
#include <iostream>
#include <stdexcept>
#include <cstring>
#include <cmath>
using Json=nlohmann::json;
namespace {
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
struct Files:nc::ModFileSystem {
    std::vector<std::uint8_t> bytes;std::string label="memory";
    bool exists(const std::string&)const override{return true;}
    std::vector<std::uint8_t> readBytes(const std::string&)const override{return bytes;}
    std::vector<std::string> files()const override{return {};}
    const std::string& source()const override{return label;}
};
std::uint32_t word(const std::vector<std::uint8_t>& b,std::size_t n){std::uint32_t v;std::memcpy(&v,b.data()+n,4);return v;}
std::vector<std::uint8_t> change(const std::vector<std::uint8_t>& original,const std::function<void(Json&)>& edit){
    const auto length=word(original,12);auto j=Json::parse(original.begin()+20,original.begin()+20+length);edit(j);auto text=j.dump();while(text.size()%4)text+=' ';
    std::vector<std::uint8_t> result;auto put=[&](std::uint32_t v){for(int i=0;i<4;++i)result.push_back(std::uint8_t(v>>(i*8)));};
    put(0x46546c67);put(2);put(std::uint32_t(20+text.size()+original.size()-20-length));put(std::uint32_t(text.size()));put(0x4e4f534a);result.insert(result.end(),text.begin(),text.end());result.insert(result.end(),original.begin()+20+length,original.end());return result;
}
}
int main(){try{
    const auto registry=nc::ModRegistry::load(NC_TEST_MODS,true);
    check(registry.visuals.at("cylinder.water").waterSurface,"Water prefab explicitly opts into the generic surface material");
    check(!registry.visuals.at("cylinder.sand").waterSurface&&!registry.visuals.at("skybox.island").waterSurface,"Existing world materials default to no water effect");
    auto files=nc::ModFileSystem::fromDirectory(std::filesystem::path(NC_TEST_MODS)/"ultrakill");
    auto model=nc::readViewModel(*files,"models/revolver.glb");check(model.clips.count("idle")&&model.clips.count("fire")&&model.clips.count("equip"),"original clips survive the import");
    check(std::abs(model.clips.at("fire")-.49)<1e-6,"Piercer recoil and recovery fit its primary fire interval");
    auto hud=nc::readHudLayout(*files,"ui/hud.json");check(hud.size()>=15,"mod HUD includes independent widgets");
    auto rejected=[&](std::vector<std::uint8_t> bytes){Files f;f.bytes=std::move(bytes);try{nc::readViewModel(f,"models/test.glb");return false;}catch(const std::exception&){return true;}};
    check(rejected(change(model.bytes,[](auto& j){j["buffers"][0]["uri"]="C:/Windows/private.bin";})),"external buffer rejected before native loader");
    check(rejected(change(model.bytes,[](auto& j){j["images"][0]["uri"]="https://example.invalid/asset.png";})),"external image rejected");
    check(rejected(change(model.bytes,[](auto& j){j["bufferViews"][0]["byteOffset"]=999999999;})),"buffer bounds enforced");
    check(rejected(change(model.bytes,[](auto& j){j["nodes"][0]["children"]=Json::array({0});})),"cyclic hierarchy rejected");
    check(rejected(change(model.bytes,[](auto& j){j["accessors"][0]["count"]=99999999;})),"accessor allocation bounded");
    check(rejected(change(model.bytes,[](auto& j){j["nodes"][0]["mesh"]=999;})),"mesh references validated");
    check(rejected(change(model.bytes,[](auto& j){j["skins"][0]["joints"]=Json::array({999});})),"joint references validated");
    check(rejected(change(model.bytes,[](auto& j){j["nodes"][0]["skin"]=999;})),"unknown skin rejected");
    check(rejected(change(model.bytes,[](auto& j){
        auto index=j["skins"][0]["inverseBindMatrices"].get<int>();
        j["accessors"][index]["type"]="VEC4";
    })),"inverse bind matrix layout checked");
    bool missing=false;
    try{nc::readViewModel(*files,"models/not_installed.glb");}catch(const std::exception&){missing=true;}
    check(missing,"missing model rejected");
    auto truncated=model.bytes;truncated.resize(truncated.size()-5);check(rejected(truncated),"truncated GLB rejected");
    check(!nc::presentationPath("models/../private.glb","models/")&&!nc::presentationPath("models/C:/file.glb","models/"),"resource traversal rejected");
    Files badHud;const std::string invalid=R"([{"id":"a","type":"image","texture":"textures/../file.png"}])";badHud.bytes.assign(invalid.begin(),invalid.end());bool denied=false;try{nc::readHudLayout(badHud,"ui/hud.json");}catch(...){denied=true;}check(denied,"HUD texture traversal rejected");
    auto worldHud=[&](const std::string& source){Files f;f.bytes.assign(source.begin(),source.end());return nc::readHudLayout(f,"ui/hud.json");};
    auto anchored=worldHud(R"([{"id":"key","type":"image","world_position":[1,2,3],"x":12,"y":-28,"width":22,"height":22}])");
    check(anchored[0].worldPosition&&(*anchored[0].worldPosition)[2]==3&&anchored[0].worldOcclusion,"generic world HUD anchor parsed");
    check(!hud[0].worldPosition,"old HUD layouts retain screen anchoring");
    for(const auto& value:{"[1,2]","[1,2,3,4]","[1,2,1000001]","[1,2,\"bad\"]"}){bool denied=false;try{worldHud(std::string("[{\"id\":\"key\",\"type\":\"image\",\"world_position\":")+value+"}]");}catch(...){denied=true;}check(denied,"invalid world HUD coordinate accepted");}
    std::cout<<"PASS animated GLB, embedded resources, hierarchy, quotas and HUD validation\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
