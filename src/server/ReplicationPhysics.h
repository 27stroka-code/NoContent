#pragma once
#include "physics/Server.h"
#include <cmath>
#include <algorithm>

namespace nc::replication {
struct PhysicsState {
    physics::ReplicationFrame frame;
    std::vector<physics::JointInstance> joints;
    std::map<EntityId,double> temperatureKelvin;
    std::uint64_t eventHead=0;
};

// This is an opt-in capture of existing authoritative Physics Lib results.
inline PhysicsState capturePhysics(const physics::Server& source,std::uint64_t after,bool joining){
    PhysicsState result;
    result.frame=source.snapshot();
    result.joints=source.joints({});
    if(!result.frame.events.empty())result.eventHead=result.frame.events.back().sequence;
    auto& events=result.frame.events;
    events.erase(std::remove_if(events.begin(),events.end(),[&](const auto& event){
        return joining || event.sequence<=after;
    }),events.end());
    for(const auto& body:result.frame.bodies)
        if(const auto thermal=source.thermal({},body.id))result.temperatureKelvin.emplace(body.id,thermal->kelvin);
    return result;
}

// Presentation-only consumers reset to the joining keyframe's event head.
class PhysicsEventCursor {
public:
    void advanceTo(std::uint64_t sequence){last_=std::max(last_,sequence);}
    bool accept(const physics::InteractionResult& event){
        const auto finite=[](Position p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);};
        if(event.sequence<=last_ || event.entity<0 || event.other<0 || event.kind.empty() ||
           event.kind.size()>64 || !finite(event.point) || !finite(event.normal) ||
           event.values.size()>128)return false;
        for(const auto& value:event.values)
            if(value.first.empty() || value.first.size()>96 || !std::isfinite(value.second))return false;
        last_=event.sequence;
        return true;
    }
private:
    std::uint64_t last_=0;
};
}
