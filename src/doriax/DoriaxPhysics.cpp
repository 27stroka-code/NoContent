#include "DoriaxPhysics.h"
#include "component/Body3DComponent.h"
#include "subsystem/PhysicsSystem.h"
#include "subsystem/RenderSystem.h"
#include "Jolt/Physics/Collision/RayCast.h"
#include "Jolt/Physics/Collision/CastResult.h"
#include "Jolt/Physics/Collision/NarrowPhaseQuery.h"
#include "Jolt/Physics/Collision/Shape/StaticCompoundShape.h"
#include "Jolt/Physics/Collision/Shape/ConvexHullShape.h"
#include "Jolt/Physics/Collision/Shape/BoxShape.h"
#include "Jolt/Physics/Body/BodyFilter.h"
#include "Jolt/Physics/Body/BodyLock.h"
#include "materials/MaterialRegistry.h"
#include "physics/JoltAccess.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace nc {
namespace {
doriax::Vector3 vector(Position p) { return {static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)}; }
Position position(doriax::Vector3 p) { return {p.x, p.y, p.z}; }
JPH::ShapeRefC makeSheetCompound(const PhysicsProperties& config) {
    JPH::StaticCompoundShapeSettings compound;
    for (const auto& prism : config.colliders) {
        JPH::Array<JPH::Vec3> points;
        for (double z : {-prism.size.z / 2, prism.size.z / 2})
            for (auto p : prism.polygon) points.emplace_back(float(p.x), float(p.y), float(z));
        JPH::ConvexHullShapeSettings hull(points, .001f);
        hull.SetDensity(float(config.density));
        auto result = hull.Create();
        if (result.HasError()) throw std::runtime_error(result.GetError().c_str());
        compound.AddShape(JPH::Vec3(float(prism.offset.x), float(prism.offset.y), float(prism.offset.z)),
                          JPH::Quat::sIdentity(), result.Get());
    }
    auto result = compound.Create();
    if (result.HasError()) throw std::runtime_error(result.GetError().c_str());
    return result.Get();
}
}
DoriaxPhysics::DoriaxPhysics(doriax::Scene& scene) : scene_(scene), contactCounters_(contactPairCount) {
    auto* world=scene_.getSystem<doriax::PhysicsSystem>()->getWorld3D();
    world->SetCombineFriction([](const JPH::Body&a,const JPH::SubShapeID&,const JPH::Body&b,const JPH::SubShapeID&){return float(materials::combineFriction(a.GetFriction(),b.GetFriction()));});
    world->SetCombineRestitution([](const JPH::Body&a,const JPH::SubShapeID&,const JPH::Body&b,const JPH::SubShapeID&){return float(materials::combineRestitution(a.GetRestitution(),b.GetRestitution()));});
    contacts_.reserve(8192);
    // Jolt callbacks can enqueue each pair once between flushes without allocating.
    dirtyContactPairs_.reserve(contactPairCount);
    contactTag_="nc_contacts_"+std::to_string(reinterpret_cast<std::uintptr_t>(this));
    auto physics=scene_.getSystem<doriax::PhysicsSystem>();
    physics->onContactAdded3D.add(contactTag_,[this](doriax::Body3D a,doriax::Body3D b,doriax::Contact3D) { recordContact(a,b,true); });
    physics->onContactRemoved3D.add(contactTag_,[this](doriax::Body3D a,doriax::Body3D b,unsigned long,unsigned long) { recordContact(a,b,false); });
    modelAccess_=std::make_unique<physics::JoltAccess>(*world);
}
physics::Backend* DoriaxPhysics::models(){return modelAccess_.get();}
DoriaxPhysics::~DoriaxPhysics() {
    auto physics=scene_.getSystem<doriax::PhysicsSystem>();
    physics->onContactAdded3D.remove(contactTag_);
    physics->onContactRemoved3D.remove(contactTag_);
}
bool DoriaxPhysics::rotation(EntityId id,std::array<double,4> q){auto it=bodies_.find(id);if(it==bodies_.end())return false;it->second.body->setRotation({float(q[0]),float(q[1]),float(q[2]),float(q[3])});it->second.body->activate();return true;}
bool DoriaxPhysics::resizeBox(EntityId id,const PhysicsProperties& config,Position center){
    const auto item=bodies_.find(id);
    if(item==bodies_.end())return false;
    const auto size=config.colliders.front().size;
    const float radius=float(std::min({size.x,size.y,size.z})*.1);
    JPH::BoxShapeSettings settings(JPH::Vec3(float(size.x*.5),float(size.y*.5),float(size.z*.5)),radius);
    settings.SetDensity(float(config.density));
    const auto shape=settings.Create();
    if(shape.HasError())return false;
    auto& component=item->second.body->getComponent<doriax::Body3DComponent>();
    auto& bodies=scene_.getSystem<doriax::PhysicsSystem>()->getWorld3D()->GetBodyInterface();
    bodies.SetShape(component.body,shape.Get(),true,JPH::EActivation::DontActivate);
    bodies.SetPosition(component.body,JPH::RVec3(center.x,center.y,center.z),JPH::EActivation::Activate);
    bodies.SetLinearAndAngularVelocity(component.body,JPH::Vec3::sZero(),JPH::Vec3::sZero());
    return true;
}
bool DoriaxPhysics::setMaterialProperties(EntityId id,const PhysicsProperties& config){
    auto at=bodies_.find(id);if(at==bodies_.end())return false;
    auto&handle=*at->second.body;auto&component=handle.getComponent<doriax::Body3DComponent>();
    auto*world=scene_.getSystem<doriax::PhysicsSystem>()->getWorld3D();
    JPH::BodyLockWrite lock(world->GetBodyLockInterface(),component.body);if(!lock.Succeeded())return false;
    auto&body=lock.GetBody();
    if(config.isDynamic()){
        auto mass=body.GetShape()->GetMassProperties();mass.ScaleToMass(float(config.mass));
        body.GetMotionProperties()->SetMassProperties(body.GetMotionProperties()->GetAllowedDOFs(),mass);
    }
    body.SetFriction(float(config.friction));body.SetRestitution(float(config.restitution));
    for(unsigned i=0;i<component.numShapes;++i)component.shapes[i].density=float(config.density);
    return true;
}
void DoriaxPhysics::bind(const doriax::Body3D& body,ContactEndpoint endpoint) {
    if(contactIndices_.count(body.getEntity())) throw std::runtime_error("duplicate_contact_binding");
    for(std::size_t i=0;i<contactSlots;++i) if(!contactSlots_[i].used) {
        contactIndices_.emplace(body.getEntity(),i);
        contactSlots_[i]={true,endpoint};
        return;
    }
    throw std::runtime_error("physics_contact_slot_limit");
}
void DoriaxPhysics::registerExternal(const doriax::Body3D& body,ContactKind kind) { bind(body,{0,kind}); }
void DoriaxPhysics::unregisterExternal(const doriax::Body3D& body) { unbind(body); }
void DoriaxPhysics::recordContact(doriax::Body3D a,doriax::Body3D b,bool begin) {
    // Called from Jolt jobs. Read stable routing IDs only; never touch Lua, World,
    // the ECS component arrays or allocate memory here.
    const auto aIt=contactIndices_.find(a.getEntity()),bIt=contactIndices_.find(b.getEntity());
    if(aIt==contactIndices_.end()||bIt==contactIndices_.end()) return;
    const auto lo=std::min(aIt->second,bIt->second),hi=std::max(aIt->second,bIt->second);
    if(lo==hi) return;
    std::lock_guard<std::mutex> lock(contactMutex_);
    auto& counter=contactCounter(lo,hi);
    if(!counter.dirty) dirtyContactPairs_.push_back(static_cast<std::uint32_t>(lo*contactSlots+hi));
    counter.delta+=begin?1:-1;
    counter.added=counter.added||begin;
    counter.dirty=true;
}
void DoriaxPhysics::flushContacts() {
    std::lock_guard<std::mutex> lock(contactMutex_);
    // Keep dispatch order independent of the order of parallel Jolt callbacks.
    std::sort(dirtyContactPairs_.begin(),dirtyContactPairs_.end());
    for(const auto key:dirtyContactPairs_) {
        const auto i=key/contactSlots, j=key%contactSlots;
        auto& counter=contactCounter(i,j);
        const int previous=counter.count;
        counter.count=std::max(0,counter.count+counter.delta);
        auto append=[&](bool begin) {
            if(contactSlots_[i].used&&contactSlots_[j].used&&contacts_.size()<8192)
                contacts_.push_back({begin,contactSlots_[i].endpoint,contactSlots_[j].endpoint});
        };
        if(previous==0&&counter.count>0) append(true);
        if(previous>0&&counter.count==0) append(false);
        if(previous==0&&counter.count==0&&counter.added) { append(true);append(false); }
        counter.delta=0;counter.added=false;counter.dirty=false;
    }
    dirtyContactPairs_.clear();
}
void DoriaxPhysics::unbind(const doriax::Body3D& body) {
    flushContacts();
    const auto found=contactIndices_.find(body.getEntity());
    if(found==contactIndices_.end()) return;
    const auto index=found->second;
    for(std::size_t other=0;other<contactSlots;++other) {
        if(index==other) continue;
        const auto lo=std::min(index,other),hi=std::max(index,other);
        auto& counter=contactCounter(lo,hi);
        if(counter.count>0&&contactSlots_[other].used&&contacts_.size()<8192)
            contacts_.push_back({false,contactSlots_[lo].endpoint,contactSlots_[hi].endpoint});
        counter={};
    }
    contactSlots_[index]={};
    contactIndices_.erase(found);
}
std::vector<PhysicsContact> DoriaxPhysics::takeContacts() {
    flushContacts();
    if(contacts_.empty()) return {};
    std::vector<PhysicsContact> result;
    result.swap(contacts_);
    contacts_.reserve(8192);
    return result;
}
void DoriaxPhysics::create(EntityId id, const PhysicsProperties& config, const PhysicsState& state) {
    if (bodies_.count(id)) throw std::runtime_error("duplicate_physics_body");
    BodyOwner owner;
    owner.motion = config.motion;
    owner.object = std::make_unique<doriax::Object>(&scene_);
    owner.object->setPosition(vector(state.position));
    auto body = owner.object->getBody3D();
#ifdef NC_DORIAX_LEGACY
    const bool largeCompound = config.colliders.size() > MAX_SHAPES;
#else
    const bool largeCompound = config.colliders.size() > MAX_SHAPES_3D;
#endif
    const auto compound = largeCompound ? makeSheetCompound(config) : JPH::ShapeRefC{};
    if (largeCompound) body.createBoxShape(.2f, .2f, .2f);
    for (const auto& part : config.colliders) {
        if (largeCompound) break;
        int index;
        const auto offset = vector(part.offset);
        // Doriax's box builder uses Jolt's default 5 cm convex radius. Thin
        // plates cannot contain it. The same eight-corner solid is a valid hull;
        // Jolt adapts its hull radius without changing the volume or dimensions.
        if (part.shape == ColliderShape::box && std::min({part.size.x,part.size.y,part.size.z}) <= .1) {
            std::vector<doriax::Vector3> points;
            for(double x:{-.5,.5})for(double y:{-.5,.5})for(double z:{-.5,.5})
                points.push_back({float(x*part.size.x),float(y*part.size.y),float(z*part.size.z)});
            index=body.createConvexHullShape(offset,doriax::Quaternion::IDENTITY,std::move(points));
        } else if (part.shape == ColliderShape::box)
            index = body.createBoxShape(offset, doriax::Quaternion::IDENTITY,
                static_cast<float>(part.size.x), static_cast<float>(part.size.y), static_cast<float>(part.size.z));
        else if (part.shape == ColliderShape::sphere)
            index = body.createSphereShape(offset, doriax::Quaternion::IDENTITY, static_cast<float>(part.size.x * 0.5));
        else if (part.shape == ColliderShape::capsule) {
            const float radius = float(part.size.x * 0.5);
            const float halfCylinder = float((part.size.y - part.size.x) * 0.5);
            index = halfCylinder > 0
                ? body.createCapsuleShape(offset, doriax::Quaternion::IDENTITY, halfCylinder, radius)
                : body.createSphereShape(offset, doriax::Quaternion::IDENTITY, radius);
        } else if (part.shape==ColliderShape::convexHull) {
            std::vector<doriax::Vector3> points;
            points.reserve(part.polygon.size());
            for (auto p:part.polygon) points.push_back(vector(p));
            index=body.createConvexHullShape(offset,doriax::Quaternion::IDENTITY,std::move(points));
        }
        else if(part.shape==ColliderShape::convexPrism){
            std::vector<doriax::Vector3> points;points.reserve(part.polygon.size()*2);
            for(double z:{-part.size.z*.5,part.size.z*.5})for(const auto&p:part.polygon)points.push_back({float(p.x),float(p.y),float(z)});
            index=body.createConvexHullShape(offset,doriax::Quaternion::IDENTITY,std::move(points));
        } else
            index = body.createCylinderShape(offset, doriax::Quaternion::IDENTITY,
                static_cast<float>(part.size.y * 0.5), static_cast<float>(part.size.x * 0.5));
        if (index < 0) throw std::runtime_error("physics_shape_capacity");
        // Doriax's setter warns when the runtime shape is not loaded yet; this is load-time data.
        body.getComponent<doriax::Body3DComponent>().shapes[index].density = static_cast<float>(config.density);
    }
    body.setType(config.motion == BodyMotion::dynamic ? doriax::BodyType::DYNAMIC
        : config.motion == BodyMotion::kinematic ? doriax::BodyType::KINEMATIC : doriax::BodyType::STATIC);
    body.setGravityFactor(static_cast<float>(config.gravity));
    body.setMotionQuality(config.motion == BodyMotion::dynamic
        ? doriax::Body3DMotionQuality::LINEAR_CAST : doriax::Body3DMotionQuality::DISCRETE);
    body.load();
    auto& component = body.getComponent<doriax::Body3DComponent>();
    if (component.body.IsInvalid()) throw std::runtime_error("physics_body_load_failed");
    if (largeCompound) {
        auto* physics = scene_.getSystem<doriax::PhysicsSystem>()->getWorld3D();
        physics->GetBodyInterface().SetShape(component.body, compound, true, JPH::EActivation::DontActivate);
        component.shapes[0].shape = compound;
    }
    body.setFriction(static_cast<float>(config.friction));
    body.setRestitution(static_cast<float>(config.restitution));
    if (config.motion != BodyMotion::staticBody) body.setAllowSleeping(config.allowSleeping);
    body.setPosition(vector(state.position));
    body.setRotation({static_cast<float>(state.rotation[0]), static_cast<float>(state.rotation[1]),
        static_cast<float>(state.rotation[2]), static_cast<float>(state.rotation[3])});
    if (config.motion != BodyMotion::staticBody) {
        body.setLinearVelocity(vector(state.velocity));
        body.setAngularVelocity(vector(state.angularVelocity));
        if (state.sleeping && config.allowSleeping) body.deactivate();
    }
    // Read effective inverse mass under a real Jolt lock. Body3D::getMass reads shape mass;
    // keeping density on every shape avoids the live-only setMass/reload inconsistency.
    owner.body = std::make_unique<doriax::Body3D>(body);
    bodies_.emplace(id, std::move(owner));
    modelAccess_->track(id,body.getComponent<doriax::Body3DComponent>().body);
    try {
        if (config.isDynamic() && std::abs(liveMass(id) - config.mass) > std::max(0.001, config.mass * 0.002))
            throw std::runtime_error("physics_mass_mismatch");
        bind(*bodies_.at(id).body,{id,ContactKind::entity});
    } catch (...) {
        modelAccess_->untrack(id);bodies_.erase(id);
        throw;
    }
}
void DoriaxPhysics::remove(EntityId id) {
    const auto found=bodies_.find(id);
    if(found!=bodies_.end()) {modelAccess_->untrack(id); unbind(*found->second.body); bodies_.erase(found); }
}
PhysicsState DoriaxPhysics::read(EntityId id) const {
    const auto& owner = bodies_.at(id);
    auto* world = scene_.getSystem<doriax::PhysicsSystem>()->getWorld3D();
    const auto bodyId = owner.body->getComponent<doriax::Body3DComponent>().body;
    PhysicsState state;
    float supportDistance;
    {
        JPH::BodyLockRead lock(world->GetBodyLockInterface(),bodyId);
        if(!lock.Succeeded()) throw std::runtime_error("physics_body_lock_failed");
        const auto& body = lock.GetBody();
        const auto p = body.GetPosition();
        const auto q = body.GetRotation();
        const auto v = body.GetLinearVelocity();
        const auto w = body.GetAngularVelocity();
        state.position = {p.GetX(), p.GetY(), p.GetZ()};
        state.rotation = {q.GetW(), q.GetX(), q.GetY(), q.GetZ()};
        state.velocity = {v.GetX(), v.GetY(), v.GetZ()};
        state.angularVelocity = {w.GetX(), w.GetY(), w.GetZ()};
        state.sleeping = owner.motion == BodyMotion::dynamic && !body.IsActive();
        supportDistance = .08f + std::max(0.f,float(p.GetY()) - body.GetWorldSpaceBounds().mMin.GetY());
    }
    state.grounded = hasGroundSupport(bodyId,state.position,supportDistance);
    return state;
}
void DoriaxPhysics::teleport(EntityId id, Position p) {
    auto& owner = bodies_.at(id);
    owner.body->setPosition(vector(p));
    if (owner.motion != BodyMotion::staticBody) {
        owner.body->setLinearVelocity(doriax::Vector3::ZERO);
        owner.body->setAngularVelocity(doriax::Vector3::ZERO);
        owner.body->activate();
    }
}
void DoriaxPhysics::impulse(EntityId id, Position impulse) {
    auto& body = *bodies_.at(id).body;
    body.activate();
    body.applyImpulse(vector(impulse));
}
void DoriaxPhysics::velocity(EntityId id, Position velocity) {
    auto& body = *bodies_.at(id).body;
    body.setLinearVelocity(vector(velocity));
    body.activate();
}
void DoriaxPhysics::wake(EntityId id) { bodies_.at(id).body->activate(); }
bool DoriaxPhysics::shiftOrigin(Position delta) {
    auto& bodyInterface=scene_.getSystem<doriax::PhysicsSystem>()->getWorld3D()->GetBodyInterface();
    for(auto& entry:bodies_){auto& body=*entry.second.body;const auto id=body.getComponent<doriax::Body3DComponent>().body;const bool sleeping=!bodyInterface.IsActive(id);
        body.setPosition(body.getPosition()-vector(delta));
        if(sleeping&&entry.second.motion!=BodyMotion::staticBody)bodyInterface.DeactivateBody(id);
    }return true;
}
EntityId DoriaxPhysics::entityForBody(const JPH::BodyID& body) const {
    for(const auto& pair:bodies_) if(pair.second.body->getComponent<doriax::Body3DComponent>().body==body) return pair.first;
    return 0;
}
double DoriaxPhysics::liveMass(EntityId id) const {
    const auto& owner = bodies_.at(id);
    if (owner.motion != BodyMotion::dynamic) return 0;
    auto* world = scene_.getSystem<doriax::PhysicsSystem>()->getWorld3D();
    JPH::BodyLockRead lock(world->GetBodyLockInterface(), owner.body->getComponent<doriax::Body3DComponent>().body);
    if (!lock.Succeeded()) throw std::runtime_error("physics_body_lock_failed");
    return 1.0 / lock.GetBody().GetMotionProperties()->GetInverseMass();
}
bool DoriaxPhysics::hasGroundSupport(const doriax::Body3D& body, float distance) const {
    return hasGroundSupport(body.getComponent<doriax::Body3DComponent>().body, position(body.getPosition()), distance);
}
bool DoriaxPhysics::hasGroundSupport(const JPH::BodyID& body, Position p, float distance) const {
    auto* world = scene_.getSystem<doriax::PhysicsSystem>()->getWorld3D();
    JPH::IgnoreSingleBodyFilter filter(body);
    JPH::RayCastResult hit;
    if (!world->GetNarrowPhaseQuery().CastRay(JPH::RRayCast(JPH::RVec3(p.x, p.y, p.z),
        JPH::Vec3(0, -distance, 0)), hit, {}, {}, filter)) return false;
    JPH::BodyLockRead lock(world->GetBodyLockInterface(), hit.mBodyID);
    if (!lock.Succeeded()) return false;
    const auto point = JPH::RVec3(p.x, p.y - distance * hit.mFraction, p.z);
    return lock.GetBody().GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, point).GetY() > 0.55f;
}
void DoriaxPhysics::prepareFixedStep() {
    flushContacts();
    // This Doriax version writes local poses after Jolt, but reads cached world poses before
    // the next step. Resolve them before EVERY step, including several steps in one frame.
    // All NoContent physical entities are scene roots; hierarchical bodies need a parent-first resolver.
    auto bodies = scene_.getComponentArray<doriax::Body3DComponent>();
    auto render = scene_.getSystem<doriax::RenderSystem>();
    for (std::size_t i = 0; i < bodies->size(); ++i) {
        const auto entity = bodies->getEntity(i);
        auto& transform = scene_.getComponent<doriax::Transform>(entity);
        if (transform.parent != NULL_ENTITY) throw std::runtime_error("parented_physics_body_unsupported");
        if (transform.needUpdate) {
#ifdef NC_DORIAX_LEGACY
            render->updateTransform(transform);
#else
            render->updateTransform(transform, entity);
#endif
        }
    }
}
}
