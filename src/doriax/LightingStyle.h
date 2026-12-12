#pragma once
#include "platform/GraphicsCapabilities.h"
#include <cstdlib>
#include <cstring>

namespace nc {
// Session preset and artist-authored lighting profiles retain final authority.
inline bool balancedLighting(){
    static const bool original=[]{
        const char* mode=std::getenv("NC_LIGHTING_STYLE");
        return mode&&std::strcmp(mode,"legacy")==0;
    }();
    return !graphicsPolicy().legacy&&!original;
}
}
