#include "World.h"
#include "diagnostics/Diagnostics.h"
#include <iostream>
#include <limits>
#include <cmath>
#include <stdexcept>
#include <chrono>

namespace nc {
World::World(const PrefabRegistry&prefabs,std::size_t limit):prefabs_(prefabs),physicsServer_(std::make_unique<physics::Server>(*this)),limit_(limit){}
World::~World()=default;
const char* entityErrorName(EntityError error) {
    switch (error) {
        case EntityError::none: return "ok";
        case EntityError::unknownEntity: return "unknown_entity";
        case EntityError::forbidden: return "forbidden";
        case EntityError::notDynamic: return "not_dynamic";
        case EntityError::notMovable: return "not_movable";
        case EntityError::physicsUnavailable: return "physics_unavailable";
        case EntityError::invalidPosition: return "invalid_position";
        case EntityError::invalidImpulse: return "invalid_impulse";
        case EntityError::invalidVelocity: return "invalid_velocity";
        case EntityError::invalidColor: return "invalid_color";
        case EntityError::invalidDamage: return "invalid_damage";
        case EntityError::invalidRotation: return "invalid_rotation";
    }
    return "unknown_error";
}
EntityError World::setRotation(EntityId id,std::array<double,4> q,const std::string& owner){
    auto it=entities_.find(id);if(it==entities_.end())return EntityError::unknownEntity;if(!owner.empty()&&owner!=it->second.owner)return EntityError::forbidden;
    double length=0;for(auto value:q){if(!std::isfinite(value))return EntityError::invalidRotation;length+=value*value;}if(std::abs(length-1)>.01)return EntityError::invalidRotation;
    if(physics_&&it->second.physics.enabled&&!physics_->rotation(id,q))return EntityError::physicsUnavailable;it->second.rotation=q;return EntityError::none;
}
bool World::resizeOwnedBox(EntityId id,Position size,Position center,const std::string& owner){
    auto at=entities_.find(id);
    if(!physics_||at==entities_.end()||owner.empty()||at->second.owner!=owner||!validPosition(center))return false;
    for(const double axis:{size.x,size.y,size.z})
        if(!std::isfinite(axis)||axis<.02||axis>20)return false;
    auto next=at->second.physics;
    if(next.colliders.size()!=1||next.colliders.front().shape!=ColliderShape::box||
       colliderVolume(next.colliders.front())<=0)return false;
    auto& box=next.colliders.front();
    if(box.offset.x||box.offset.y||box.offset.z)return false;
    box.size=size;
    next.volume=colliderVolume(box);
    next.density=next.mass/next.volume;
    if(!physics_->resizeBox(id,next,center))return false;
    at->second.physics=std::move(next);
    synchronizePhysics(id);
    return true;
}

SpawnResult World::spawn(const SpawnRequest& request) {
    return spawnPrepared(request, {});
}
SpawnResult World::spawnPrepared(const SpawnRequest& request, EntityMetadata entity) {
    std::cout << "[SPAWN] request=" << nextRequest_++ << " prefab=" << request.prefabId << '\n';
    const auto* prefab = prefabs_.find(request.prefabId);
    const bool usesPhysics = entity.sheet ? entity.physics.enabled : prefab && prefab->physics.enabled;
    SpawnError error = SpawnError::none;
    if (!prefab) error = SpawnError::unknownPrefab;
    else if (!isPrefabAvailable(request.prefabId) || disabledMods_.count(request.owner)) error = SpawnError::unavailablePrefab;
    else if (!validPosition(request.position)) error = SpawnError::invalidPosition;
    else if (entities_.size() + reservedEmptySlots_ >= limit_) error = SpawnError::worldLimit;
    else if (usesPhysics && physicalBodies_ + reservedEmptyBodies_ >= metrics::maxSessionPhysicsBodies)
        error = SpawnError::physicsBodyLimit;
    else if (nextId_ == 0) error = SpawnError::idExhausted;
    if (error != SpawnError::none) {
        std::cout << "[SPAWN] rejected reason=" << errorName(error) << '\n';
        return {0, error};
    }
    const auto id = nextId_;
    entity.id = id;
    entity.prefabId = request.prefabId;
    entity.owner = request.owner;
    entity.position = request.position;
    if (!entity.sheet) entity.physics = prefab->physics;
    const auto &stored = entities_.emplace(id, std::move(entity)).first->second;
    if (physics_ && stored.physics.enabled) {
        try { physics_->create(id, stored.physics, {stored.position, stored.velocity, stored.angularVelocity,
                                                    stored.rotation, stored.sleeping}); }
        catch (...) { entities_.erase(id); throw; }
    }
    if (usesPhysics) ++physicalBodies_;
    nextId_ = id == std::numeric_limits<EntityId>::max() ? 0 : id + 1;
    std::cout << "[SPAWN] accepted entity=" << id << '\n';
    if(diagnostics::debugging())diagnostics::log(diagnostics::Level::debug,"PHY","entity_created",request.prefabId,request.owner,std::to_string(id));
    for (const auto& observer : observers_)
        observer.second({false,id,request.owner,request.prefabId,request.position});
    return {id, SpawnError::none};
}
SpawnResult World::spawnSheet(const EntityMetadata& source, std::shared_ptr<const physics::sheet::Geometry> geometry) {
    auto entity = source;
    entity.sheet = std::move(geometry);
    entity.velocity = {};
    entity.angularVelocity = {};
    entity.sleeping = false;
    if (resolveMaterial(entity, materials_)) return {0, SpawnError::unavailablePrefab};
    return spawnPrepared({source.prefabId, source.position, source.owner}, std::move(entity));
}
bool World::replaceSheet(EntityId id, std::shared_ptr<const physics::sheet::Geometry> geometry) {
    auto found = entities_.find(id);
    if (found == entities_.end() || !physics_ || !found->second.physics.enabled) return false;
    const auto &old = found->second;
    auto next = old;
    next.sheet = std::move(geometry);
    if (resolveMaterial(next, materials_)) return false;
    const auto state = physics_->read(id);
    physics_->remove(id);
    try {
        physics_->create(id, next.physics, state);
    } catch (...) {
        physics_->create(id, old.physics, state);
        return false;
    }
    found->second = std::move(next);
    return true;
}
EntityError World::remove(EntityId id, const std::string& owner) {
    const auto it = entities_.find(id);
    if (it == entities_.end()) return EntityError::unknownEntity;
    if (!owner.empty() && it->second.owner != owner) return EntityError::forbidden;
    const WorldChange change{true,id,it->second.owner,it->second.prefabId,it->second.position};
    physicsServer_->removeBody(id);
    if (it->second.physics.enabled) {
        if (physics_) physics_->remove(id);
        --physicalBodies_;
    }
    const auto reservation = reservedSavedIds_.find(id);
    if (reservation != reservedSavedIds_.end()) {
        ++reservedEmptySlots_;
        if (reservation->second) ++reservedEmptyBodies_;
    }
    entities_.erase(it);
    for (const auto& observer : observers_) observer.second(change);
    std::cout << "[REMOVE] entity=" << id << " result=ok\n";
    if(diagnostics::debugging())diagnostics::log(diagnostics::Level::debug,"PHY","entity_removed",{},owner,std::to_string(id));
    return EntityError::none;
}
bool World::isPrefabAvailable(const std::string& id) const {
    return prefabs_.find(id) && !disabledMods_.count(id.substr(0, id.find('.')));
}
std::uint64_t World::observe(std::function<void(const WorldChange&)> callback) {
    const auto token=nextObserver_++;
    observers_.emplace(token,std::move(callback));
    return token;
}
void World::disableMod(const std::string& id) {
    disabledMods_.insert(id);
    for (auto it = entities_.begin(); it != entities_.end();) {
        const auto entityId = it->first;
        const bool affected = it->second.owner == id || it->second.prefabId.rfind(id + ".", 0) == 0;
        ++it;
        if (affected) remove(entityId);
    }
    removeMaterials(id);
    physicsServer_->cleanup(id);
}
EntityError World::setPosition(EntityId id, Position position, const std::string& owner) {
    const auto it = entities_.find(id);
    if (it == entities_.end()) return EntityError::unknownEntity;
    if (!owner.empty() && it->second.owner != owner) return EntityError::forbidden;
    if (!validPosition(position)) return EntityError::invalidPosition;
    if (physics_ && it->second.physics.enabled) physics_->teleport(id, position);
    it->second.position = position;
    it->second.velocity = {};
    it->second.angularVelocity = {};
    it->second.sleeping = false;
    return EntityError::none;
}
bool World::shiftOrigin(Position delta) {
    if(!validPosition(delta))return false;
    for(const auto& pair:entities_){const auto p=pair.second.position;if(!validPosition({p.x-delta.x,p.y-delta.y,p.z-delta.z}))return false;}
    if(physics_&&!physics_->shiftOrigin(delta))return false;
    for(auto& pair:entities_){auto& p=pair.second.position;p={p.x-delta.x,p.y-delta.y,p.z-delta.z};}
    physicsServer_->shiftOrigin(delta);
    return true;
}
EntityError World::setColor(EntityId id, std::array<double, 3> color, const std::string& owner) {
    const auto it = entities_.find(id);
    if (it == entities_.end()) return EntityError::unknownEntity;
    if (!owner.empty() && it->second.owner != owner) return EntityError::forbidden;
    for (double component : color)
        if (!std::isfinite(component) || component < 0.0 || component > 1.0)
            return EntityError::invalidColor;
    it->second.color = color;
    return EntityError::none;
}
EntityError World::applyImpulse(EntityId id, Position impulse, const std::string& owner) {
    const auto it = entities_.find(id);
    if (it == entities_.end()) return EntityError::unknownEntity;
    if (!owner.empty() && it->second.owner != owner) return EntityError::forbidden;
    auto& entity = it->second;
    if (!entity.physics.isDynamic()) return EntityError::notDynamic;
    if (!std::isfinite(impulse.x) || !std::isfinite(impulse.y) || !std::isfinite(impulse.z)
        || std::abs(impulse.x) > 10000 || std::abs(impulse.y) > 10000 || std::abs(impulse.z) > 10000)
        return EntityError::invalidImpulse;
    if (!physics_) return EntityError::physicsUnavailable;
    physics_->impulse(id, impulse);
    entity.velocity = physics_->read(id).velocity;
    entity.sleeping = false;
    return EntityError::none;
}
EntityError World::setVelocity(EntityId id, Position velocity, const std::string& owner) {
    const auto it = entities_.find(id);
    if (it == entities_.end()) return EntityError::unknownEntity;
    if (!owner.empty() && it->second.owner != owner) return EntityError::forbidden;
    if (it->second.physics.motion == BodyMotion::staticBody) return EntityError::notMovable;
    for (double value : {velocity.x, velocity.y, velocity.z})
        if (!std::isfinite(value) || std::abs(value) > 50) return EntityError::invalidVelocity;
    if (!physics_) return EntityError::physicsUnavailable;
    physics_->velocity(id, velocity);
    it->second.velocity = physics_->read(id).velocity;
    it->second.sleeping = false;
    return EntityError::none;
}
EntityError World::damage(EntityId id, double amount, const std::string& owner) {
    auto it=entities_.find(id);if(it==entities_.end())return EntityError::unknownEntity;
    if(!owner.empty()&&it->second.owner!=owner)return EntityError::forbidden;
    if(!it->second.physics.isDynamic())return EntityError::notDynamic;
    if(!std::isfinite(amount)||amount<=0||amount>100)return EntityError::invalidDamage;
    it->second.health=std::max(0.,it->second.health-amount);
    return it->second.health<=0?remove(id,owner):EntityError::none;
}
EntityError World::wake(EntityId id, const std::string& owner) {
    const auto it = entities_.find(id);
    if (it == entities_.end()) return EntityError::unknownEntity;
    if (!owner.empty() && it->second.owner != owner) return EntityError::forbidden;
    if (it->second.physics.motion == BodyMotion::staticBody) return EntityError::notMovable;
    if (!physics_) return EntityError::physicsUnavailable;
    physics_->wake(id);
    it->second.sleeping = false;
    return EntityError::none;
}
void World::restore(const std::vector<EntityMetadata>& snapshot) {
    if(physics_||!entities_.empty()||snapshot.size()>limit_) throw std::runtime_error("restore_requires_empty_world");
    std::map<EntityId,EntityMetadata> staged;
    std::size_t bodies = 0;
    EntityId next=1;
    for(auto entity:snapshot) {
        if(entity.id<=0||entity.id==std::numeric_limits<EntityId>::max()||!validPosition(entity.position)) throw std::runtime_error("invalid_saved_entity");
        next=std::max(next,entity.id+1);
        const auto prefab=prefabs_.find(entity.prefabId);
        if(!prefab||!isPrefabAvailable(entity.prefabId)) continue; // Disabled mod content is absent in this session.
        if(!std::isfinite(entity.health)||entity.health<=0||entity.health>100)throw std::runtime_error("invalid_saved_health");
        if(!validId(entity.owner)) throw std::runtime_error("invalid_saved_owner");
        entity.physics=prefab->physics;
        if(auto error=resolveMaterial(entity,materials_))throw std::runtime_error(error);
        if(entity.physics.enabled && ++bodies > metrics::maxSessionPhysicsBodies)
            throw std::runtime_error("physics_body_limit");
        if(!entity.material.id.empty())entity.materialSerial=++materialSerial_;
        if(!staged.emplace(entity.id,entity).second) throw std::runtime_error("duplicate_saved_entity");
    }
    entities_=std::move(staged);nextId_=next;physicalBodies_=bodies;
}
void World::reserveSavedEntities(std::map<EntityId, bool> ids) {
    reservedEmptySlots_ = reservedEmptyBodies_ = 0;
    for (const auto& [id, usesPhysics] : ids) {
        if (entities_.count(id)) continue;
        ++reservedEmptySlots_;
        if (usesPhysics) ++reservedEmptyBodies_;
    }
    reservedSavedIds_ = std::move(ids);
}
std::size_t World::physicalSpawnSlots(EntityId replaced) const {
    auto entitySlotsUsed = entities_.size() + reservedEmptySlots_;
    auto bodySlotsUsed = physicalBodies_ + reservedEmptyBodies_;
    const auto entity = entities_.find(replaced);
    if (entity != entities_.end()) {
        const auto reservation = reservedSavedIds_.find(replaced);
        if (reservation == reservedSavedIds_.end()) --entitySlotsUsed;
        if (entity->second.physics.enabled) --bodySlotsUsed;
        if (reservation != reservedSavedIds_.end() && reservation->second) ++bodySlotsUsed;
    }
    return std::min(limit_ - std::min(limit_, entitySlotsUsed),
        metrics::maxSessionPhysicsBodies - std::min(metrics::maxSessionPhysicsBodies, bodySlotsUsed));
}
void World::attachPhysics(PhysicsBackend& backend) {
    if (physics_) throw std::runtime_error("physics_already_attached");
    std::vector<EntityId> created;
    created.reserve(entities_.size());
    try {
        for (const auto& pair : entities_) {
            const auto& entity = pair.second;
            if (!entity.physics.enabled) continue;
            backend.create(entity.id, entity.physics, PhysicsState{entity.position, entity.velocity,
                entity.angularVelocity, entity.rotation, entity.sleeping});
            created.push_back(entity.id);
        }
    } catch (...) {
        for (const auto id : created) backend.remove(id);
        throw;
    }
    physics_ = &backend;
    physicsServer_->attach(backend.models());
}
void World::detachPhysics() {
    if (!physics_) return;
    physicsServer_->attach(nullptr);
    for (const auto& pair : entities_) if (pair.second.physics.enabled) physics_->remove(pair.first);
    physics_ = nullptr;
}
void World::update(double deltaSeconds) {
    if (!physics_ || !std::isfinite(deltaSeconds) || deltaSeconds < 0.0) return;
    for (auto& pair : entities_) if (pair.second.physics.enabled) synchronizePhysics(pair.second);
    physicsServer_->afterStep();
}
void World::synchronizePhysics(EntityId id) {
    auto found=entities_.find(id);
    if(!physics_ || found==entities_.end() || !found->second.physics.enabled)return;
    synchronizePhysics(found->second);
}
void World::synchronizePhysics(EntityMetadata& entity) {
    const auto state = physics_->read(entity.id);
    if (!validPosition(state.position)) {
        if (!entity.owner.empty() && std::isfinite(state.position.x)
            && std::isfinite(state.position.y) && std::isfinite(state.position.z))
            throw ModWorldError(entity.owner, entity.id);
        throw std::runtime_error("physics_invalid_state"); // Non-finite/native state is still critical.
    }
    entity.position = state.position;
    entity.velocity = state.velocity;
    entity.angularVelocity = state.angularVelocity;
    entity.rotation = state.rotation;
    entity.sleeping = state.sleeping;
    entity.grounded = state.grounded;
}
replication::Snapshot World::captureReplication() {
    replication::Snapshot frame;
    frame.origin=physicsServer_->origin();
    frame.tick=physicsServer_->tick();
    frame.highestAllocated=nextId_?nextId_-1:std::numeric_limits<EntityId>::max();
    frame.timestampUs=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
    frame.entities.reserve(entities_.size());
    for(const auto& [id, entity]:entities_){
        frame.entities.push_back({id,entity.prefabId,entity.position,entity.velocity,
            entity.angularVelocity,entity.rotation,entity.color,entity.sleeping,entity.grounded,
            entity.health,entity.material.id,entity.material.overrides});
    }
    frame.sequence=++replicationSequence_;
    return frame;
}
std::optional<EntityMetadata> World::get(EntityId id, const std::string& owner) const {
    const auto it = entities_.find(id);
    if (it == entities_.end()) return std::nullopt;
    if (!owner.empty() && it->second.owner != owner) return std::nullopt;
    return it->second; // Callers receive values, never references into an erasable entity.
}
}
