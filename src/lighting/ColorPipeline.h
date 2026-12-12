#pragma once
#include "gi/WorldGI.h"
#include "color/Color.h"
#include <algorithm>
#include <cmath>
namespace nc::lighting {
inline float srgbToLinear(float x){x=std::max(0.f,x);return float(color::decodeSRGB(x));}
inline float linearToSrgb(float x){x=std::max(0.f,x);return float(color::encodeSRGB(x));}
inline float displayChannel(float radiance,float exposure){float x=std::max(0.f,radiance)*exposure;return linearToSrgb(x/(1+x));}
}
