#pragma once
#include "WorldGI.h"
#include <algorithm>
#include <cmath>

namespace nc::gi {
inline bool validBounds(const Bounds&b){
    return std::isfinite(b.min.x)&&std::isfinite(b.min.y)&&std::isfinite(b.min.z)&&
        std::isfinite(b.max.x)&&std::isfinite(b.max.y)&&std::isfinite(b.max.z)&&
        b.min.x<=b.max.x&&b.min.y<=b.max.y&&b.min.z<=b.max.z;
}
inline bool intersects(const Bounds&a,const Bounds&b,float margin=0){
    return validBounds(a)&&validBounds(b)&&a.min.x-margin<=b.max.x&&a.max.x+margin>=b.min.x&&
        a.min.y-margin<=b.max.y&&a.max.y+margin>=b.min.y&&a.min.z-margin<=b.max.z&&a.max.z+margin>=b.min.z;
}
inline void merge(Bounds&a,const Bounds&b){if(validBounds(b)){a.add(b.min);a.add(b.max);}}
inline void addChangeRegion(std::vector<Bounds>&regions,const Bounds&b){
    if(!validBounds(b))return;
    // Bound selection cost and memory independently of map object count.
    if(regions.size()<32)regions.push_back(b);
    else{Bounds all=b;for(const auto&r:regions)merge(all,r);regions.assign(1,all);}
}
inline bool affectedBy(const Bounds&dependencies,const std::vector<Bounds>&changes,float margin=0){
    return std::any_of(changes.begin(),changes.end(),[&](const Bounds&b){return intersects(dependencies,b,margin);});
}
}
