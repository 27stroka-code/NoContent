#pragma once
#include "PrefabRegistry.h"
#include "Spawn.h"
#include "ReplicationSnapshot.h"
#include "PhysicsBackend.h"
#include "WorldMetrics.h"
#include "materials/MaterialRegistry.h"
#include "physics/Server.h"
#include <array>
#include <optional>
#include <set>
#include <stdexcept>
#include <functional>

namespace nc {
struct WorldChange {
    bool removed;
    EntityId id;
    std::string owner, prefabId;
    Position position;
};
struct EntityMetadata {
    EntityId id;
    std::string prefabId;
    std::string owner;
    Position position;
    Position velocity;
    std::array<double, 3> color{1.0, 1.0, 1.0};
    PhysicsProperties physics;
    Position angularVelocity;
    std::array<double, 4> rotation{1, 0, 0, 0};
    bool sleeping = false;
    bool grounded = false; // Live physics support, recalculated after loading.
    double health = 100;
    materials::Instance material;
    std::optional<materials::Definition> resolvedMaterial; // Runtime value snapshot; not persisted.
    std::uint64_t materialSerial=0;
    std::shared_ptr<const physics::sheet::Geometry> sheet;
};

enum class EntityError { none, unknownEntity, forbidden, notDynamic, notMovable, physicsUnavailable,
                         invalidPosition, invalidImpulse, invalidVelocity, invalidColor, invalidDamage, invalidRotation };
const char* entityErrorName(EntityError error);
class ModWorldError : public std::runtime_error {
public:
    std::string owner;
    EntityId entityId;
    ModWorldError(const std::string& id, EntityId entity)
        : std::runtime_error("mod_entity_left_world_bounds: " + std::to_string(entity)), owner(id), entityId(entity) {}
};

class World {
public:
    explicit World(const PrefabRegistry& prefabs, std::size_t limit = metrics::maxSessionEntities);
    ~World();
    World(const World&) = delete;
    World& operator=(const World&) = delete;
    SpawnResult spawn(const SpawnRequest& request);
    SpawnResult spawnSheet(const EntityMetadata& source, std::shared_ptr<const physics::sheet::Geometry>);
    bool replaceSheet(EntityId, std::shared_ptr<const physics::sheet::Geometry>);
    EntityError remove(EntityId id, const std::string& owner = {});
    EntityError setPosition(EntityId id, Position position, const std::string& owner = {});
    EntityError setColor(EntityId id, std::array<double, 3> color, const std::string& owner = {});
    EntityError applyImpulse(EntityId id, Position impulse, const std::string& owner = {});
    EntityError setVelocity(EntityId id, Position velocity, const std::string& owner = {});
    EntityError setRotation(EntityId id,std::array<double,4> rotation,const std::string& owner={});
    bool resizeOwnedBox(EntityId id,Position size,Position center,const std::string& owner);
    bool shiftOrigin(Position delta); // Host only; local positions subtract delta.
    EntityError damage(EntityId id, double amount, const std::string& owner = {});
    EntityError wake(EntityId id, const std::string& owner = {});
    void disableMod(const std::string& id);
    bool isPrefabAvailable(const std::string& id) const;
    std::uint64_t observe(std::function<void(const WorldChange&)> callback);
    void unobserve(std::uint64_t token) { observers_.erase(token); }
    std::vector<PhysicsContact> takeContacts() { return physics_ ? physics_->takeContacts() : std::vector<PhysicsContact>{}; }
    void attachPhysics(PhysicsBackend& backend);
    void detachPhysics(); // Must precede backend/scene destruction.
    void update(double deltaSeconds);
    void synchronizePhysics(EntityId); // Host-only refresh after a backend transaction.
    // Host-only restore, before attaching a backend or starting Lua.
    void restore(const std::vector<EntityMetadata>& snapshot);
    // Include a body reservation when the saved prefab uses physics or is unavailable.
    void reserveSavedEntities(std::map<EntityId, bool> ids);
    std::optional<EntityMetadata> get(EntityId id, const std::string& owner = {}) const;
    const std::map<EntityId, EntityMetadata>& entities() const { return entities_; }
    // Capture on the game thread after world/physics synchronization.
    replication::Snapshot captureReplication();
    std::size_t entityLimit() const { return limit_; }
    // Available for physical entities, accounting for an optional body being replaced.
    std::size_t physicalSpawnSlots(EntityId replaced = 0) const;
    const PrefabRegistry& prefabs() const { return prefabs_; }
    const materials::Registry& materials()const{return materials_;}
    const char* registerMaterial(materials::Definition,const std::string& owner,bool replace=false);
    const char* removeMaterial(const std::string&,const std::string& owner);
    void removeMaterials(const std::string& owner);
    const char* setMaterial(EntityId,const materials::Instance&,const std::string& owner={});
    physics::Server& physicsModels(){return *physicsServer_;}
    const physics::Server& physicsModels()const{return *physicsServer_;}
    void beforePhysicsStep(double dt){physicsServer_->beforeStep(dt);}
private:
    void synchronizePhysics(EntityMetadata&);
    SpawnResult spawnPrepared(const SpawnRequest&, EntityMetadata);
    const char* publishMaterials(materials::Registry);
    const char* resolveMaterial(EntityMetadata&,const materials::Registry&)const;
    const PrefabRegistry& prefabs_; // App keeps the registry alive and frozen while the world exists.
    std::unique_ptr<physics::Server>physicsServer_;
    std::size_t limit_;
    std::uint64_t replicationSequence_ = 0;
    EntityId nextId_ = 1;
    materials::Registry materials_;
    std::uint64_t materialSerial_=0;
    std::uint64_t nextRequest_ = 1;
    std::map<EntityId, EntityMetadata> entities_;
    std::map<EntityId, bool> reservedSavedIds_;
    std::size_t reservedEmptySlots_ = 0;
    std::size_t reservedEmptyBodies_ = 0;
    std::size_t physicalBodies_ = 0;
    PhysicsBackend* physics_ = nullptr; // Owned by the runtime scene adapter.
    std::set<std::string> disabledMods_;
    std::map<std::uint64_t, std::function<void(const WorldChange&)>> observers_;
    std::uint64_t nextObserver_ = 1;
};
}
