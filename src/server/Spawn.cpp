#include "Spawn.h"
#include <cmath>

namespace nc {
bool validPosition(Position p) {
    // Metres: retain horizontal bounds; vertical maps may reach 4096 m.
    // At this height float resolution remains below 1 mm.
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z)
        && std::abs(p.x) <= 1000 && p.y >= -1000 && p.y <= 4096 && std::abs(p.z) <= 1000;
}
const char* errorName(SpawnError error) {
    switch (error) {
    case SpawnError::none: return "ok";
    case SpawnError::unknownPrefab: return "unknown_prefab";
    case SpawnError::unavailablePrefab: return "unavailable_prefab";
    case SpawnError::invalidPosition: return "invalid_position";
    case SpawnError::worldLimit: return "world_limit";
    case SpawnError::physicsBodyLimit: return "physics_body_limit";
    case SpawnError::idExhausted: return "id_exhausted";
    }
    return "internal_error";
}
}
