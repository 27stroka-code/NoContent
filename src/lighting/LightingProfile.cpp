#include "LightingProfile.h"
#include <cmath>
#include <set>

namespace nc::lighting {
namespace {
bool color(gi::Vec v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z)&&v.x>=0&&v.y>=0&&v.z>=0&&v.x<=1&&v.y<=1&&v.z<=1;}
bool id(const std::string&s){return !s.empty()&&s.size()<=64&&s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.")==std::string::npos;}
}
bool validProfile(const Profile&p){return std::isfinite(p.ambient)&&p.ambient>=0&&p.ambient<=1&&color(p.ambientColor)&&color(p.fogColor)&&
    std::isfinite(p.fogStart)&&std::isfinite(p.fogEnd)&&p.fogStart>=0&&p.fogEnd>p.fogStart&&p.fogEnd<=100000&&
    std::isfinite(p.sunIntensity)&&p.sunIntensity>=0&&p.sunIntensity<=8&&color(p.sunColor)&&std::isfinite(p.exposure)&&p.exposure>=1.f/65536&&p.exposure<=256;}
bool validLightingSave(const LightingSave&s){
    if((!s.authority.empty()&&!id(s.authority))||s.lights.size()>LightRegistry::maxLights)return false;
    if(s.profile&&(!id(s.profile->owner)||!validProfile(s.profile->properties)))return false;
    std::set<std::pair<std::string,std::string>> names;std::map<std::string,unsigned> counts;
    for(const auto&l:s.lights)if(!id(l.owner)||!id(l.name)||!validLight(l.properties)||!l.properties.persistent||
        !names.emplace(l.owner,l.name).second||++counts[l.owner]>LightRegistry::maxOwnerLights)return false;
    return true;
}
}
