#include "PrefabRegistry.h"
#include <cmath>

namespace nc {
const char* motionName(BodyMotion motion) {
    switch (motion) {
    case BodyMotion::staticBody: return "static";
    case BodyMotion::dynamic: return "dynamic";
    case BodyMotion::kinematic: return "kinematic";
    }
    return "invalid";
}
double colliderVolume(const ColliderPart& part) {
    constexpr double pi = 3.14159265358979323846;
    const double radius = part.size.x * 0.5;
    switch (part.shape) {
    case ColliderShape::box: return part.size.x * part.size.y * part.size.z;
    case ColliderShape::sphere: return 4.0 / 3.0 * pi * radius * radius * radius;
    case ColliderShape::cylinder: return pi * radius * radius * part.size.y;
    case ColliderShape::capsule: return pi * radius * radius * (part.size.y-part.size.x)
        + 4.0 / 3.0 * pi * radius * radius * radius;
    case ColliderShape::convexHull: return part.hullVolume;
    case ColliderShape::convexPrism: {
        double twiceArea=0;
        for(std::size_t i=0;i<part.polygon.size();++i){const auto&a=part.polygon[i];const auto&b=part.polygon[(i+1)%part.polygon.size()];twiceArea+=a.x*b.y-b.x*a.y;}
        return twiceArea*.5*part.size.z;
    }
    }
    return 0;
}
std::string canonicalId(std::string_view id) {
    std::string result(id);
    for (char& c : result) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return result;
}
bool validId(std::string_view id, bool qualified) {
    if (id.empty() || id.size() > 64) return false;
    bool dot = false, start = true;
    for (char c : id) {
        if (c == '.' && qualified && !dot && !start) { dot = true; start = true; continue; }
        if (start && !(c >= 'a' && c <= 'z')) return false;
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
        start = false;
    }
    return !start && (qualified == dot);
}
std::string PrefabRegistry::add(Prefab prefab) {
    if (!validId(prefab.id, true) || prefab.label.empty() || prefab.label.size() > 80)
        return "invalid_prefab";
    auto& physics = prefab.physics;
    if (physics.motion != BodyMotion::staticBody && physics.motion != BodyMotion::dynamic
        && physics.motion != BodyMotion::kinematic) return "invalid_physics";
    if (!std::isfinite(physics.mass) || physics.mass < 0 || physics.mass > 10000
        || !std::isfinite(physics.density) || physics.density <= 0 || physics.density > 100000
        || !std::isfinite(physics.gravity) || physics.gravity < 0 || physics.gravity > 10
        || !std::isfinite(physics.restitution) || physics.restitution < 0 || physics.restitution > 1
        || !std::isfinite(physics.friction) || physics.friction < 0 || physics.friction > 1
        || (physics.enabled && physics.colliders.empty()) || physics.colliders.size() > 10
        || (!physics.enabled && (physics.motion != BodyMotion::staticBody || !physics.colliders.empty())))
        return "invalid_physics";
    physics.volume = 0;
    for (const auto& part : physics.colliders) {
        if (!validPosition(part.offset)) return "invalid_collider";
        if(part.shape==ColliderShape::convexPrism){
            if(part.polygon.size()<3||part.polygon.size()>32)return "invalid_prism_polygon";
            for(std::size_t i=0;i<part.polygon.size();++i){
                const auto&a=part.polygon[i];const auto&b=part.polygon[(i+1)%part.polygon.size()];const auto&c=part.polygon[(i+2)%part.polygon.size()];
                if(!validPosition(a)||std::abs(a.z)>1e-8||std::abs(a.x)>part.size.x*.5+1e-6||std::abs(a.y)>part.size.y*.5+1e-6||
                   (b.x-a.x)*(c.y-b.y)-(b.y-a.y)*(c.x-b.x)<=1e-10)return "invalid_prism_polygon";
                for(const auto&p:part.polygon)
                    if((b.x-a.x)*(p.y-a.y)-(b.y-a.y)*(p.x-a.x)<-1e-9)return "invalid_prism_polygon";
            }
        } else if (part.shape==ColliderShape::convexHull) {
            if (part.polygon.size()<4 || part.polygon.size()>256) return "invalid_hull_vertices";
            if (part.hullVolume>part.size.x*part.size.y*part.size.z+1.e-6) return "invalid_hull_volume";
            for (const auto& point:part.polygon)
                if (!validPosition(point) || std::abs(point.x)>part.size.x*.5+1.e-5 ||
                    std::abs(point.y)>part.size.y*.5+1.e-5 || std::abs(point.z)>part.size.z*.5+1.e-5)
                    return "invalid_hull_vertex";
        }else if(!part.polygon.empty())return "unexpected_collider_polygon";
        for (double value : {part.size.x, part.size.y, part.size.z})
            if (!std::isfinite(value) || value < 0.02 || value > 20) return "invalid_collider";
        if ((part.shape == ColliderShape::sphere && (part.size.y != part.size.x || part.size.z != part.size.x))
            || (part.shape == ColliderShape::cylinder && part.size.z != part.size.x)
            || (part.shape == ColliderShape::capsule && (part.size.z != part.size.x || part.size.y < part.size.x)))
            return "invalid_collider";
        const double volume = colliderVolume(part);
        if (volume <= 0 || !std::isfinite(volume)) return "invalid_collider";
        physics.volume += volume;
    }
    if (physics.enabled) {
        if (physics.mass == 0) physics.mass = physics.volume * physics.density;
        else physics.density = physics.mass / physics.volume; // Uniform density preserves inertia on reload.
        if (!std::isfinite(physics.mass) || physics.mass < 0.001 || physics.mass > 10000
            || !std::isfinite(physics.density) || physics.density > 100000) return "invalid_physics";
    } else if (physics.mass != 0) return "invalid_visual_only_mass";
    if (find(prefab.id)) return "duplicate_prefab";
    if (prefabs_.size() >= 512) return "prefab_limit";
    const auto id = prefab.id;
    prefabs_.emplace(id, std::move(prefab));
    return {};
}
const Prefab* PrefabRegistry::find(const std::string& id) const {
    const auto it = prefabs_.find(id);
    return it == prefabs_.end() ? nullptr : &it->second;
}
std::vector<Prefab> PrefabRegistry::list() const {
    std::vector<Prefab> result;
    for (const auto& pair : prefabs_) result.push_back(pair.second);
    return result;
}
}
