#pragma once
#include "gi/WorldGI.h"
#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nc::lighting {
// Experimental v0. Explicit legacy intensity; photometric units require the HDR stage.
inline constexpr unsigned lightApiVersion=0;
struct LightHandle {
    std::uint64_t id=0,generation=0;
    bool operator==(LightHandle b)const{return id==b.id&&generation==b.generation;}
};
struct LightDesc {
    gi::Vec position{},color{1,1,1};
    float intensity=120,range=12;
    unsigned priority=1;
    bool enabled=true,shadows=true,gi=true,persistent=false;
    // Translation-only attachment, position becomes a local offset. Owned entities only.
    std::uint64_t entity=0;
    bool candela=false; // Point intensity cd and linear RGB; suspended outside HDR.
    bool linearColor=false; // Color API tag; independent of intensity units. Legacy defaults unchanged.
    gi::LightType kind=gi::LightType::point;
    gi::Vec direction{0,-1,0};
    float innerCone=.25f, outerCone=.55f; // Half-cones in radians.
};
const char* kindName(gi::LightType kind);
std::optional<gi::LightType> parseKind(std::string_view kind);
bool validLight(const LightDesc&);
struct LogicalLight {
    LightHandle handle;
    std::string owner,name;
    LightDesc desc;
    gi::Vec worldPosition{};
    bool parentAvailable=true;
    bool restored=false,claimed=true;
};
struct LightResult {LightHandle handle;std::string error;explicit operator bool()const{return error.empty();}};
class LightRegistry {
public:
    LightRegistry();
    static constexpr std::size_t maxLights=4096,maxOwnerLights=256;
    LightResult create(const std::string&owner,const std::string&name,const LightDesc&);
    bool update(const std::string&owner,LightHandle,const LightDesc&);
    bool remove(const std::string&owner,LightHandle);
    void cleanup(const std::string&owner);
    const LogicalLight* get(const std::string&owner,LightHandle)const;
    const LogicalLight* find(const std::string&owner,const std::string&name)const;
    LightResult restore(const std::string&owner,const std::string&name,const LightDesc&);
    const std::map<std::uint64_t,LogicalLight>& lights()const{return lights_;}
    // Missing parents suspend a source; reappearance resumes it without changing the handle.
    void resolve(const std::function<std::optional<gi::Vec>(const std::string&,std::uint64_t)>&);
    void shift(gi::Vec delta);
private:
    std::map<std::uint64_t,LogicalLight> lights_;
    std::uint64_t next_=1,generation_=1; // IDs never reused; generation identifies this registry lifetime.
};
enum class LightPass {direct=0,shadow=1,transport=2};
struct LightQuery {gi::Vec center{},forward{0,0,-1};float radius=0;bool photometric=false;};
struct LightAllocation {bool direct=false,shadow=false,transport=false;std::string directReason,shadowReason,giReason;};
struct LightStatus {LogicalLight light;LightAllocation allocation;};
struct LightLimits {unsigned registered=0,owned=0,direct=0,shadow=0,transport=0;};
// Independent selection history per pass. No renderer/GPU objects in the logical registry.
class LightSelector {
public:
    std::vector<std::uint64_t> select(const LightRegistry&,LightPass,const LightQuery&,unsigned budget,double now,
        const std::vector<std::uint64_t>* eligible=nullptr);
private:
    struct State {double score=0,since=0,last=0,waiting=0;bool active=false,initialized=false;};
    std::array<std::map<std::uint64_t,State>,3> states_;
};
}
