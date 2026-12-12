#pragma once
#include "server/PhysicsBackend.h"
#include "server/WorldMetrics.h"
#include "Scene.h"
#include "Object.h"
#include "object/physics/Body3D.h"
#include <map>
#include <memory>
#include <mutex>

namespace nc {
namespace physics {class JoltAccess;}
class DoriaxPhysics final : public PhysicsBackend {
public:
    explicit DoriaxPhysics(doriax::Scene& scene);
    ~DoriaxPhysics() override;
    void create(EntityId id, const PhysicsProperties& config, const PhysicsState& state) override;
    void remove(EntityId id) override;
    PhysicsState read(EntityId id) const override;
    void teleport(EntityId id, Position position) override;
    void impulse(EntityId id, Position impulse) override;
    void velocity(EntityId id, Position velocity) override;
    void wake(EntityId id) override;
    bool rotation(EntityId id,std::array<double,4> rotation) override;
    bool resizeBox(EntityId,const PhysicsProperties&,Position) override;
    bool shiftOrigin(Position delta) override;
    bool supportsMaterialProperties()const override{return true;}
    bool setMaterialProperties(EntityId,const PhysicsProperties&)override;
    physics::Backend* models()override;
    std::size_t bodyCount() const { return bodies_.size(); }
    // Read the engine's interpolated transform. Never write it back to Jolt.
    const doriax::Object* renderObject(EntityId id) const {
        const auto it = bodies_.find(id);
        return it == bodies_.end() ? nullptr : it->second.object.get();
    }
    double liveMass(EntityId id) const;
    bool hasGroundSupport(const doriax::Body3D& body, float distance) const;
    void prepareFixedStep();
    void registerExternal(const doriax::Body3D& body, ContactKind kind);
    void unregisterExternal(const doriax::Body3D& body);
    std::vector<PhysicsContact> takeContacts() override;
    EntityId entityForBody(const JPH::BodyID& body) const;
private:
    friend void verifyMaterials(class WorldView&,class ClientBridge&,int);
    // Reserve room for 128 regions (up to two compound bodies each) and room/player.
    static constexpr std::size_t contactSlots = metrics::maxSessionPhysicsBodies + 288;
    static constexpr std::size_t contactPairCount = contactSlots * (contactSlots - 1) / 2;
    struct ContactSlot { bool used=false; ContactEndpoint endpoint; };
    struct ContactCounter { int count=0, delta=0; bool added=false, dirty=false; };
    ContactCounter& contactCounter(std::size_t lo, std::size_t hi) {
        return contactCounters_[lo * (2 * contactSlots - lo - 1) / 2 + hi - lo - 1];
    }
    bool hasGroundSupport(const JPH::BodyID&, Position, float distance) const;
    void bind(const doriax::Body3D& body, ContactEndpoint endpoint);
    void unbind(const doriax::Body3D& body);
    void recordContact(doriax::Body3D a, doriax::Body3D b, bool begin);
    void flushContacts();
    struct BodyOwner {
        std::unique_ptr<doriax::Object> object; // Object owns the entity and removes its body.
        std::unique_ptr<doriax::Body3D> body; // Handle only, destroyed before Object.
        BodyMotion motion;
    };
    doriax::Scene& scene_;
    std::map<EntityId, BodyOwner> bodies_;
    std::map<doriax::Entity,std::size_t> contactIndices_; // Immutable while Jolt jobs are running.
    std::array<ContactSlot,contactSlots> contactSlots_{};
    std::vector<ContactCounter> contactCounters_;
    std::vector<std::uint32_t> dirtyContactPairs_;
    std::mutex contactMutex_;
    std::vector<PhysicsContact> contacts_;
    std::string contactTag_;
    std::unique_ptr<physics::JoltAccess>modelAccess_;
};
}
