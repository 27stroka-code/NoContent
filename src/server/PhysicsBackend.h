#pragma once
#include "PrefabRegistry.h"
#include <array>

namespace nc {
namespace physics {class Backend;}
enum class ContactKind { entity, floor, ceiling, wall, player };
struct ContactEndpoint { EntityId id = 0; ContactKind kind = ContactKind::entity; };
struct PhysicsContact { bool begin = true; ContactEndpoint a, b; };
struct PhysicsState {
    Position position, velocity, angularVelocity;
    std::array<double, 4> rotation{1, 0, 0, 0}; // w, x, y, z; body origin, not centre of mass.
    bool sleeping = false;
    bool grounded = false;
};
// Engine-independent boundary. Calls occur on the update thread, outside Jolt jobs.
// The scene/engine owns stepping; this interface never advances a second world.
class PhysicsBackend {
public:
    virtual ~PhysicsBackend() = default;
    virtual void create(EntityId id, const PhysicsProperties& config, const PhysicsState& state) = 0;
    virtual void remove(EntityId id) = 0;
    virtual PhysicsState read(EntityId id) const = 0;
    virtual void teleport(EntityId id, Position position) = 0;
    virtual void impulse(EntityId id, Position impulse) = 0;
    virtual void velocity(EntityId id, Position velocity) = 0;
    virtual void wake(EntityId id) = 0;
    virtual bool rotation(EntityId,std::array<double,4>) {return false;}
    virtual bool resizeBox(EntityId,const PhysicsProperties&,Position){return false;}
    // Host-only frame translation; preserve velocities, rotations and sleep state.
    virtual bool shiftOrigin(Position) {return false;}
    // Same collider geometry/motion. Adapter updates mass/inertia and contact properties
    // outside physics jobs, preserving the body ID, pose, velocity and sleep state.
    virtual bool supportsMaterialProperties()const{return false;}
    virtual bool setMaterialProperties(EntityId,const PhysicsProperties&){return false;}
    virtual physics::Backend* models(){return nullptr;}
    virtual std::vector<PhysicsContact> takeContacts() { return {}; }
};
}
