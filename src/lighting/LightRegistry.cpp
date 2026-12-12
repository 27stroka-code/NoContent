#include "LightRegistry.h"
#include <algorithm>
#include <cmath>
#include <set>
#include <chrono>
#include <random>
#include <atomic>

namespace nc::lighting {
namespace {
bool finite(gi::Vec v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
bool nameValid(const std::string&s){return !s.empty()&&s.size()<=64&&std::all_of(s.begin(),s.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.';});}
}
const char* kindName(gi::LightType kind){
    switch(kind){
    case gi::LightType::point:return "point";
    case gi::LightType::spot:return "spot";
    case gi::LightType::directional:return "directional";
    }
    return "";
}
std::optional<gi::LightType> parseKind(std::string_view name){
    for(auto kind:{gi::LightType::point,gi::LightType::spot,gi::LightType::directional})
        if(name==kindName(kind))return kind;
    return std::nullopt;
}
bool validLight(const LightDesc&d){return *kindName(d.kind)&&(!d.candela||d.kind==gi::LightType::point)&&
    finite(d.direction)&&std::abs(d.direction.length()-1.f)<.01f&&
    std::isfinite(d.innerCone)&&std::isfinite(d.outerCone)&&d.innerCone>=0&&d.outerCone>d.innerCone&&d.outerCone<=1.570797f&&
    finite(d.position)&&std::max({std::abs(d.position.x),std::abs(d.position.y),std::abs(d.position.z)})<=1e7f&&
    finite(d.color)&&d.color.x>=0&&d.color.y>=0&&d.color.z>=0&&d.color.x<=(d.candela||d.linearColor?10000:1)&&d.color.y<=(d.candela||d.linearColor?10000:1)&&d.color.z<=(d.candela||d.linearColor?10000:1)&&
    std::isfinite(d.intensity)&&d.intensity>=0&&d.intensity<=20000&&std::isfinite(d.range)&&d.range>=.25f&&d.range<=128&&d.priority<=3&&d.entity<=9007199254740991ull;}
LightRegistry::LightRegistry(){
    static std::atomic<std::uint64_t> sequence{0};auto nonce=std::uint64_t(std::chrono::high_resolution_clock::now().time_since_epoch().count())+(++sequence);
    try{std::random_device random;nonce^=(std::uint64_t(random())<<32)^random();}catch(...){}
    generation_=(nonce&9007199254740991ull);if(!generation_)generation_=1;
}
LightResult LightRegistry::create(const std::string&o,const std::string&name,const LightDesc&d){
    if(!nameValid(o)||!nameValid(name)||!validLight(d))return{{},"invalid_light"};
    std::size_t owned=0;for(auto&x:lights_)if(x.second.owner==o){++owned;if(x.second.name==name){
        if(x.second.restored&&!x.second.claimed){x.second.claimed=true;return{x.second.handle,{}};}
        return{{},"duplicate_light"};}}
    if(lights_.size()>=maxLights||owned>=maxOwnerLights)return{{},"light_registry_limit"};
    if(next_>9007199254740991ull)return{{},"light_handle_limit"};
    LightHandle h{next_++,generation_};lights_.emplace(h.id,LogicalLight{h,o,name,d,d.position,d.entity==0});return{h,{}};
}
const LogicalLight* LightRegistry::get(const std::string&o,LightHandle h)const{
    auto i=lights_.find(h.id);return i!=lights_.end()&&i->second.owner==o&&i->second.handle==h?&i->second:nullptr;
}
const LogicalLight* LightRegistry::find(const std::string&o,const std::string&name)const{
    for(const auto&x:lights_)if(x.second.owner==o&&x.second.name==name)return &x.second;return nullptr;
}
LightResult LightRegistry::restore(const std::string&o,const std::string&name,const LightDesc&d){
    if(!d.persistent||find(o,name))return{{},"invalid_saved_light"};
    auto result=create(o,name,d);if(result){auto&l=lights_.at(result.handle.id);l.restored=true;l.claimed=false;}return result;
}
bool LightRegistry::update(const std::string&o,LightHandle h,const LightDesc&d){
    if(!validLight(d)||!get(o,h))return false;
    auto&l=lights_.at(h.id);l.desc=d;l.worldPosition=d.position;l.parentAvailable=d.entity==0;return true;
}
bool LightRegistry::remove(const std::string&o,LightHandle h){return get(o,h)?lights_.erase(h.id)>0:false;}
void LightRegistry::cleanup(const std::string&o){for(auto i=lights_.begin();i!=lights_.end();)if(i->second.owner==o)i=lights_.erase(i);else ++i;}
void LightRegistry::resolve(const std::function<std::optional<gi::Vec>(const std::string&,std::uint64_t)>&resolver){
    for(auto&x:lights_){auto&l=x.second;if(!l.desc.entity){l.worldPosition=l.desc.position;l.parentAvailable=true;continue;}
        auto p=resolver(l.owner,l.desc.entity);l.parentAvailable=p&&finite(*p);if(l.parentAvailable)l.worldPosition=*p+l.desc.position;
    }
}
void LightRegistry::shift(gi::Vec delta){for(auto&x:lights_){auto&l=x.second;if(!l.desc.entity)l.desc.position=l.desc.position-delta;l.worldPosition=l.worldPosition-delta;}}
std::vector<std::uint64_t> LightSelector::select(const LightRegistry&r,LightPass pass,const LightQuery&q,unsigned budget,double now,const std::vector<std::uint64_t>*eligible){
    auto&states=states_[static_cast<unsigned>(pass)];
    for(auto i=states.begin();i!=states.end();)if(!r.lights().count(i->first))i=states.erase(i);else ++i;
    struct Candidate {std::uint64_t id;double score;std::string owner;};std::vector<Candidate> candidates;std::set<std::string> owners;
    for(const auto&entry:r.lights()){
        const auto&l=entry.second;const auto&d=l.desc;auto&s=states[entry.first];
        auto delta=l.worldPosition-q.center;
        const float distance=d.kind==gi::LightType::directional?0.f:delta.length();
        bool permitted=d.enabled&&l.parentAvailable&&(!d.candela||q.photometric)&&d.intensity>0&&(d.color.x+d.color.y+d.color.z)>0&&distance<=d.range+q.radius;
        if(pass==LightPass::shadow)permitted=permitted&&d.shadows;
        if(pass==LightPass::transport)permitted=permitted&&d.gi;
        if(eligible)permitted=permitted&&std::find(eligible->begin(),eligible->end(),entry.first)!=eligible->end();
        if(!permitted){s.active=false;s.waiting=now;continue;}
        const double elapsed=s.initialized?std::clamp(now-s.last,0.,1.):1.;
        const double luminance=.2126*d.color.x+.7152*d.color.y+.0722*d.color.z;
        const double facing=pass==LightPass::transport?1.:delta.unit().dot(q.forward.unit())>0?1.3:1.;
        const double raw=luminance*d.intensity/(1.+distance*distance)*facing*std::pow(2.,d.priority);
        s.score=s.initialized?s.score+(raw-s.score)*(1-std::exp(-elapsed/0.12)):raw;
        if(!s.initialized)s.waiting=now;s.initialized=true;s.last=now;
        // Hysteresis and a short hold prevent adjacent equal lamps swapping on camera jitter.
        double score=s.score*(s.active?(now-s.since<.25?1.6:1.25):1.+std::min(.1,std::max(0.,now-s.waiting)*.002));
        candidates.push_back({entry.first,score,l.owner});owners.insert(l.owner);
    }
    std::sort(candidates.begin(),candidates.end(),[](const Candidate&a,const Candidate&b){return a.score!=b.score?a.score>b.score:a.id<b.id;});
    std::vector<std::uint64_t> selected;std::map<std::string,unsigned> counts;
    // Fair first pass; unused shares are borrowed so a single map can use its whole budget.
    const unsigned share=owners.size()>1?std::max(1u,(budget+1)/2):budget;
    for(const auto&c:candidates)if(selected.size()<budget&&counts[c.owner]<share){selected.push_back(c.id);++counts[c.owner];}
    for(const auto&c:candidates)if(selected.size()<budget&&std::find(selected.begin(),selected.end(),c.id)==selected.end())selected.push_back(c.id);
    for(auto&entry:states){auto&s=entry.second;const bool active=std::find(selected.begin(),selected.end(),entry.first)!=selected.end();if(active&&!s.active)s.since=now;if(!active&&s.active)s.waiting=now;s.active=active;}
    // Stable upload order: score jitter must not reorder the transport light array.
    std::sort(selected.begin(),selected.end());return selected;
}
}
