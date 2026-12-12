#pragma once
#include <cmath>

namespace nc::lighting {
// Experimental linear-HDR postprocess settings. Disabled preserves the current path.
// This data contract is not yet exposed to Lua or connected to the renderer.
struct PostprocessProfile {
    bool enabled = false;
    float exposure = 1.f;
    float contrast = 1.f;
    float vibrance = 0.f;
    float bloomStrength = 0.f;
    float bloomThreshold = 1.f;
    float bloomKnee = .5f;
};
inline bool validPostprocessProfile(const PostprocessProfile& p) {
    auto within=[](float x,float lo,float hi){return std::isfinite(x)&&x>=lo&&x<=hi;};
    return within(p.exposure,1.f/65536.f,256.f)&&within(p.contrast,0.f,2.f)&&
        within(p.vibrance,0.f,1.f)&&within(p.bloomStrength,0.f,1.f)&&
        within(p.bloomThreshold,0.f,64.f)&&within(p.bloomKnee,.0001f,16.f);
}
}
