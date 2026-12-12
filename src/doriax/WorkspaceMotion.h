#pragma once
#include <cmath>

namespace nc::motion {
// Exact critically damped step. Changing target keeps both position and velocity.
inline constexpr float pane=32, geometry=34, focus=39, button=48, dock=37, tooltip=44;
struct Spring {
    float x=0, velocity=0;
    bool advance(float target,float rate,float dt,bool animate){
        if(!animate){x=target;velocity=0;return false;}
        if(x==target && !velocity)return false;
        const float delta=x-target;
        const float decay=std::exp(-rate*dt);
        const float impulse=(velocity+rate*delta)*dt;
        x=target+(delta+impulse)*decay;
        velocity=(velocity-rate*impulse)*decay;
        if(std::abs(x-target)<.001f&&std::abs(velocity)<.035f){x=target;velocity=0;return false;}
        return true;
    }
};
}
