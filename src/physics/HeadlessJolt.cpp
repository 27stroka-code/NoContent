#include "HeadlessJolt.h"
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>
#include <mutex>
#include <stdexcept>
namespace nc::physics {
namespace {
struct Runtime {
    inline static unsigned refs = 0;
    inline static bool own = false;
    inline static std::mutex mutex;
    Runtime() {
        std::lock_guard<std::mutex> l(mutex);
        if (refs++ == 0 && !JPH::Factory::sInstance) {
            JPH::RegisterDefaultAllocator();
            JPH::Factory::sInstance = new JPH::Factory;
            JPH::RegisterTypes();
            own = true;
        }
    }
    ~Runtime() {
        std::lock_guard<std::mutex> l(mutex);
        if (--refs == 0 && own) {
            JPH::UnregisterTypes();
            delete JPH::Factory::sInstance;
            JPH::Factory::sInstance = nullptr;
            own = false;
        }
    }
};
struct Layers : JPH::BroadPhaseLayerInterface {
    JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer l) const override {
        return JPH::BroadPhaseLayer(JPH::uint8(l));
    }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char *GetBroadPhaseLayerName(JPH::BroadPhaseLayer) const override { return "physics_server"; }
#endif
};
struct Broad : JPH::ObjectVsBroadPhaseLayerFilter {
    bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override {
        return a != 0 || b.GetValue() != 0;
    }
};
struct Pairs : JPH::ObjectLayerPairFilter {
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override { return a != 0 || b != 0; }
};
JPH::Vec3 v(Position p) { return {float(p.x), float(p.y), float(p.z)}; }
JPH::RVec3 rv(Position p) { return {JPH::Real(p.x), JPH::Real(p.y), JPH::Real(p.z)}; }
Position position(JPH::Vec3Arg p) { return {p.GetX(), p.GetY(), p.GetZ()}; }
JPH::Quat q(std::array<double, 4> p) { return {float(p[1]), float(p[2]), float(p[3]), float(p[0])}; }
} // namespace
struct HeadlessJolt::Impl {
    Runtime runtime;
    Layers layers;
    Broad broad;
    Pairs pairs;
    JPH::PhysicsSystem world;
    JPH::TempAllocatorImpl temp{16 * 1024 * 1024};
    JPH::JobSystemThreadPool jobs;
    std::unique_ptr<JoltAccess> access;
    std::map<EntityId, PhysicsProperties> config;
    explicit Impl(unsigned workers, bool audit)
        : jobs(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, int(std::min(workers, 4u))) {
        world.Init(2048, 0, 4096, 2048, layers, broad, pairs);
        access = std::make_unique<JoltAccess>(world,audit);
    }
    ~Impl() {
        auto &api = world.GetBodyInterface();
        for (const auto &b : config) {
            auto id = access->body(b.first);
            access->untrack(b.first);
            api.RemoveBody(id);
            api.DestroyBody(id);
        }
        access.reset();
    }
};
HeadlessJolt::HeadlessJolt(unsigned workers, bool audit) : impl_(std::make_unique<Impl>(workers,audit)) {}
HeadlessJolt::~HeadlessJolt() = default;
void HeadlessJolt::create(EntityId id, const PhysicsProperties &p, const PhysicsState &s) {
    if (impl_->config.count(id))
        throw std::runtime_error("duplicate_physics_body");
    JPH::StaticCompoundShapeSettings compound;
    for (const auto &part : p.colliders) {
        JPH::RefConst<JPH::Shape> sh;
        if (part.shape == ColliderShape::sphere)
            sh = new JPH::SphereShape(float(part.size.x * .5));
        else if (part.shape == ColliderShape::cylinder)
            sh = new JPH::CylinderShape(float(part.size.y * .5), float(part.size.x * .5));
        else if (part.shape == ColliderShape::convexPrism) {
            JPH::Array<JPH::Vec3> points;
            for (double z : {-part.size.z * .5, part.size.z * .5})
                for (const auto &p : part.polygon)
                    points.push_back({float(p.x), float(p.y), float(z)});
            auto result = JPH::ConvexHullShapeSettings(points).Create();
            if (result.HasError())
                throw std::runtime_error(result.GetError().c_str());
            sh = result.Get();
        } else
            sh = new JPH::BoxShape(
                v(mul(part.size, .5)),
                std::min(.02f, float(std::min({part.size.x, part.size.y, part.size.z}) * .1)));
        compound.AddShape(v(part.offset), JPH::Quat::sIdentity(), sh);
    }
    auto shape = compound.Create();
    if (shape.HasError())
        throw std::runtime_error(shape.GetError().c_str());
    const auto motion = p.motion == BodyMotion::dynamic     ? JPH::EMotionType::Dynamic
                        : p.motion == BodyMotion::kinematic ? JPH::EMotionType::Kinematic
                                                            : JPH::EMotionType::Static;
    JPH::BodyCreationSettings settings(shape.Get(), rv(s.position), q(s.rotation), motion,
                                       p.motion == BodyMotion::staticBody ? 0 : 1);
    settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
    settings.mMassPropertiesOverride.mMass = float(p.mass);
    settings.mFriction = float(p.friction);
    settings.mRestitution = float(p.restitution);
    settings.mGravityFactor = float(p.gravity);
    settings.mAllowSleeping = p.allowSleeping;
    settings.mMotionQuality = p.isDynamic() ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
    settings.mLinearVelocity = v(s.velocity);
    settings.mAngularVelocity = v(s.angularVelocity);
    auto native = impl_->world.GetBodyInterface().CreateAndAddBody(
        settings, s.sleeping || !p.isDynamic() ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
    if (native.IsInvalid())
        throw std::runtime_error("physics_body_capacity");
    impl_->access->track(id, native);
    impl_->config.emplace(id, p);
}
void HeadlessJolt::remove(EntityId id) {
    if (!impl_->config.count(id))
        return;
    auto native = impl_->access->body(id);
    impl_->access->untrack(id);
    impl_->world.GetBodyInterface().RemoveBody(native);
    impl_->world.GetBodyInterface().DestroyBody(native);
    impl_->config.erase(id);
}
PhysicsState HeadlessJolt::read(EntityId id) const {
    auto native = impl_->access->body(id);
    auto &api = impl_->world.GetBodyInterface();
    auto p = api.GetPosition(native);
    auto rotation = api.GetRotation(native);
    return {{p.GetX(), p.GetY(), p.GetZ()},
            position(api.GetLinearVelocity(native)),
            position(api.GetAngularVelocity(native)),
            {rotation.GetW(), rotation.GetX(), rotation.GetY(), rotation.GetZ()},
            !api.IsActive(native),
            false};
}
void HeadlessJolt::teleport(EntityId id, Position p) {
    auto &api = impl_->world.GetBodyInterface();
    auto b = impl_->access->body(id);
    api.SetPosition(b, rv(p), JPH::EActivation::Activate);
    if (impl_->config.at(id).motion != BodyMotion::staticBody) {
        api.SetLinearVelocity(b, JPH::Vec3::sZero());
        api.SetAngularVelocity(b, JPH::Vec3::sZero());
    }
}
void HeadlessJolt::impulse(EntityId id, Position p) {
    impl_->world.GetBodyInterface().AddImpulse(impl_->access->body(id), v(p));
}
void HeadlessJolt::velocity(EntityId id, Position p) {
    impl_->world.GetBodyInterface().SetLinearVelocity(impl_->access->body(id), v(p));
}
void HeadlessJolt::wake(EntityId id) {
    impl_->world.GetBodyInterface().ActivateBody(impl_->access->body(id));
}
bool HeadlessJolt::rotation(EntityId id, std::array<double, 4> p) {
    if (!impl_->config.count(id))
        return false;
    impl_->world.GetBodyInterface().SetRotation(impl_->access->body(id), q(p), JPH::EActivation::Activate);
    return true;
}
bool HeadlessJolt::shiftOrigin(Position delta) {
    for (const auto &b : impl_->config) {
        auto native = impl_->access->body(b.first);
        auto &api = impl_->world.GetBodyInterface();
        api.SetPosition(native, api.GetPosition(native) - rv(delta), JPH::EActivation::DontActivate);
    }
    return true;
}
bool HeadlessJolt::setMaterialProperties(EntityId id, const PhysicsProperties &p) {
    if (!impl_->config.count(id))
        return false;
    JPH::BodyLockWrite lock(impl_->world.GetBodyLockInterface(), impl_->access->body(id));
    if (!lock.Succeeded())
        return false;
    auto &b = lock.GetBody();
    if (b.IsDynamic()) {
        auto mass = b.GetShape()->GetMassProperties();
        mass.ScaleToMass(float(p.mass));
        b.GetMotionProperties()->SetMassProperties(b.GetMotionProperties()->GetAllowedDOFs(), mass);
    }
    b.SetFriction(float(p.friction));
    b.SetRestitution(float(p.restitution));
    impl_->config[id] = p;
    return true;
}
Backend *HeadlessJolt::models() { return impl_->access.get(); }
void HeadlessJolt::step(double dt) {
    if (!std::isfinite(dt) || dt <= 0 || dt > .05)
        throw std::runtime_error("invalid_fixed_step");
    if (impl_->world.Update(float(dt), 1, &impl_->temp, &impl_->jobs) != JPH::EPhysicsUpdateError::None)
        throw std::runtime_error("jolt_update_error");
}
void HeadlessJolt::setGravity(Position p) { impl_->world.SetGravity(v(p)); }
} // namespace nc::physics
