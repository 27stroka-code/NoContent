#pragma once
#include <map>
#include <string>
#include <string_view>
#include <vector>
#include "Spawn.h"

namespace nc {
enum class BodyMotion { staticBody, dynamic, kinematic };
enum class ColliderShape { box, sphere, cylinder, convexPrism, capsule, convexHull };
struct ColliderPart {
    ColliderShape shape = ColliderShape::box;
    Position offset;
    Position size{0.5, 0.5, 0.5}; // Full dimensions; sphere/cylinder diameter in x and z.
    std::vector<Position> polygon; // CCW convex XY polygon, local to offset; extruded through size.z.
    double hullVolume = 0; // Authored hull, computed offline from polygon vertices.
};
double colliderVolume(const ColliderPart& part);
const char* motionName(BodyMotion motion);
struct PhysicsProperties {
    BodyMotion motion = BodyMotion::staticBody;
    double mass = 0.0; // Zero means automatic until PrefabRegistry::add resolves it.
    double density = 40.0;
    double volume = 0.0;
    double gravity = 1.0;
    double restitution = 0.45;
    double friction = 0.5;
    bool allowSleeping = true;
    std::vector<ColliderPart> colliders{{}};
    bool enabled = true;
    bool isDynamic() const { return motion == BodyMotion::dynamic; }
};
struct FracturePieceRecipe {
    std::string fixed, detached, backing, surface;
    Position position;
    unsigned zone = 0;
    bool anchored = false;
    std::vector<unsigned> neighbors;
};
struct FractureGroupRecipe {
    std::string detached;
    Position position;
    std::vector<unsigned> members;
};
struct Prefab {
    std::string id;
    std::string label;
    PhysicsProperties physics;
    std::vector<FracturePieceRecipe> fracture;
    std::vector<FractureGroupRecipe> fractureGroups;
};
bool validId(std::string_view id, bool qualified = false);
std::string canonicalId(std::string_view id);

class PrefabRegistry {
public:
    // Empty string means success; registration is only available to trusted C++ loading.
    std::string add(Prefab prefab);
    const Prefab* find(const std::string& id) const;
    std::vector<Prefab> list() const;
private:
    std::map<std::string, Prefab> prefabs_;
};
}
