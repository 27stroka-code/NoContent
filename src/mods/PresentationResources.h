#pragma once
#include "ModFileSystem.h"
#include <map>
#include <array>
#include <set>
#include <optional>

namespace nc {
struct ViewModelResource {
    std::vector<std::uint8_t> bytes;
    std::map<std::string,double> clips;
    bool batchableProjectile=false;
};
// Validated self-contained GLB only: external URIs never reach Doriax's loader.
ViewModelResource readViewModel(const ModFileSystem& files,const std::string& path);
struct HudElement {
    std::string id,type,anchor,text,texture,fillDirection="horizontal";
    double x=0,y=0,width=1,height=1,fontSize=18,rotation=0;
    std::array<float,4> color{1,1,1,1};
    bool fill=false;
    std::optional<std::array<double,3>> worldPosition;
    bool worldOcclusion=true;
    double worldEntranceDuration=0, worldEntranceX=0, worldEntranceY=0;
};
std::vector<HudElement> readHudLayout(const ModFileSystem& files,const std::string& path);
bool presentationPath(const std::string& path,const char* prefix);
}
