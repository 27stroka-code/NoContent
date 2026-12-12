#pragma once
#include "Spawn.h"
#include "materials/MaterialTypes.h"
#include <array>
#include <optional>
#include <vector>

namespace nc::replication {
inline constexpr std::uint32_t snapshotVersion = 2;

struct EntityState {
    EntityId id;
    std::string prefabId;
    Position position, velocity, angularVelocity;
    std::array<double, 4> rotation;
    std::array<double, 3> color;
    bool sleeping, grounded;
    double health;
    std::string materialId;
    materials::Overrides materialOverrides;
};

struct LocalPlayerState {
    Position feet, direction, velocity;
    double health;
    bool crouched, grounded;
};

// An owned snapshot inside one running world. Adapters define their own wire format.
struct Snapshot {
    std::uint32_t version = snapshotVersion;
    std::uint64_t sequence = 0;
    std::uint64_t tick = 0, timestampUs = 0;
    EntityId highestAllocated = 0;
    Position origin;
    std::vector<EntityState> entities;
    std::optional<LocalPlayerState> localPlayer;
};

enum class Scope { full, delta, selection };
struct Update {
    Snapshot state;
    Scope scope = Scope::full;
    std::uint64_t base = 0;
    std::vector<EntityId> removed;
};

Update delta(const Snapshot& baseline, const Snapshot& current);
Update select(const Snapshot& current, const std::vector<EntityId>& ids);
enum class ApplyResult { applied, stale, needsFull, invalid };

class Replica {
public:
    ApplyResult apply(const Update&);
    const Snapshot& latest() const { return latest_; }
    // Sample on the sender's clock. Positions are relative to the latest origin.
    std::optional<EntityState> sample(EntityId, std::uint64_t timestampUs) const;
private:
    Snapshot latest_, previous_;
    EntityId completeWatermark_ = 0;
    bool baseline_ = false;
};
}
