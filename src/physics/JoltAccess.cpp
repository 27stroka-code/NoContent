#include "JoltAccess.h"
#include "AuditedConstraint.h"
#include "SpringEnergyBalance.h"
#include <Jolt/Geometry/Plane.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/BodyLockMulti.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/EstimateCollisionResponse.h>
#include <Jolt/Physics/Collision/GroupFilterTable.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <mutex>
#include <stdexcept>
namespace nc::physics {
namespace {
JPH::Vec3 vec(Position p) { return {float(p.x), float(p.y), float(p.z)}; }
JPH::RVec3 rvec(Position p) { return {JPH::Real(p.x), JPH::Real(p.y), JPH::Real(p.z)}; }
Position pos(JPH::Vec3Arg p) { return {p.GetX(), p.GetY(), p.GetZ()}; }
JPH::Quat quat(std::array<double, 4> q) { return {float(q[1]), float(q[2]), float(q[3]), float(q[0])}; }
JPH::Ref<JPH::TwoBodyConstraint> fixedFromFrame(JPH::Body &a, JPH::Body &b, const FlexureFrame &frame) {
    JPH::FixedConstraintSettings settings;
    settings.mSpace = JPH::EConstraintSpace::LocalToBodyCOM;
    settings.mPoint1 = rvec(frame.anchorA);
    settings.mPoint2 = rvec(frame.anchorB);
    const auto orientation = quat(frame.inverseRest).Normalized();
    settings.mAxisX2 = orientation * JPH::Vec3::sAxisX();
    settings.mAxisY2 = orientation * JPH::Vec3::sAxisY();
    return settings.Create(a, b);
}
JPH::RefConst<JPH::Shape> shape(const ColliderPart &p) {
    if (p.shape == ColliderShape::sphere)
        return new JPH::SphereShape(float(p.size.x * .5));
    if (p.shape == ColliderShape::cylinder)
        return new JPH::CylinderShape(float(p.size.y * .5), float(p.size.x * .5));
    if (p.shape == ColliderShape::convexPrism) {
        JPH::Array<JPH::Vec3> points;
        for (double z : {-p.size.z * .5, p.size.z * .5})
            for (const auto &v : p.polygon)
                points.push_back({float(v.x), float(v.y), float(z)});
        auto result = JPH::ConvexHullShapeSettings(points).Create();
        if (result.HasError())
            return nullptr;
        return result.Get();
    }
    return new JPH::BoxShape(vec(mul(p.size, .5)),
                             std::min(.02f, float(std::min({p.size.x, p.size.y, p.size.z}) * .1)));
}
} // namespace
struct JoltAccess::Impl : JPH::ContactListener {
    JPH::PhysicsSystem &world;
    JPH::ContactListener *previous = nullptr;
    std::map<EntityId, JPH::BodyID> bodies;
    std::map<JPH::uint32, EntityId> reverse;
    std::map<EntityId, BodyOptions> options;
    std::map<EntityId, Position> preVelocity;
    struct EnergyState {
        Position position, force, torque;
        double kinetic = 0, damping = 0, torqueWork = 0;
        bool torqueWorkSupported = false;
        bool valid = true;
        unsigned limitations = 0;
    };
    std::map<EntityId, EnergyState> preEnergy;
    std::uint64_t nextLedger = 1;
    static double kinetic(const JPH::Body &b, JPH::Vec3Arg v, JPH::Vec3Arg omega) {
        if (!b.IsDynamic()) return 0;
        const auto *mp = b.GetMotionProperties();
        const auto inv = mp->GetInverseMass();
        if (inv <= 0) return 0;
        const auto axes = b.GetRotation() * mp->GetInertiaRotation();
        const auto w = axes.Conjugated() * omega;
        const auto diagonal = mp->GetInverseInertiaDiagonal();
        double result = .5 * double(v.LengthSq()) / inv;
        for (int i = 0; i < 3; ++i)
            if (diagonal[i] > 0) result += .5 * double(w[i]) * w[i] / diagonal[i];
        return result;
    }
    struct JointObservation {
        bool available = false;
        double coordinate = 0, potential = 0, stiffness = 0, damping = 0, rate = 0, supportRate = 0;
        bool supportWorkAvailable = false;
        double effectiveMass = 0, extension = 0;
        Position axis;
        bool dynamicA = false, dynamicB = false;
        JointLossStatus lossStatus = JointLossStatus::unsupportedJoint;
    };
    struct Joint {
        JointDesc desc;
        JPH::Ref<JPH::TwoBodyConstraint> constraint;
        JPH::Ref<JPH::TwoBodyConstraint> solverConstraint;
        AuditedConstraint *audit = nullptr;
        JointObservation before;
        JointEnergyState energy;
        bool releaseConsumed = false;
        Position sectionAxis;
        double plasticTravel = 0;
    };
    // Only sampled on the authority thread with Jolt jobs stopped. No second solver.
    JointObservation observe(const Joint &joint) const {
        JointObservation out;
        const auto *a = world.GetBodyLockInterfaceNoLock().TryGetBody(bodies.at(joint.desc.a));
        const auto *b = world.GetBodyLockInterfaceNoLock().TryGetBody(bodies.at(joint.desc.b));
        if (!a || !b) return out;
        const auto *c = joint.constraint.GetPtr();
        const auto &kind = joint.desc.kind;
        const bool movingSupport = (a->IsKinematic() && (a->GetLinearVelocity().LengthSq()>0 || a->GetAngularVelocity().LengthSq()>0))
            || (b->IsKinematic() && (b->GetLinearVelocity().LengthSq()>0 || b->GetAngularVelocity().LengthSq()>0));
        out.supportWorkAvailable = !movingSupport;
        if (kind == "distance" || kind == "spring") {
            const auto *distance = static_cast<const JPH::DistanceConstraint *>(c);
            const auto pa = a->GetCenterOfMassTransform() * c->GetConstraintToBody1Matrix().GetTranslation();
            const auto pb = b->GetCenterOfMassTransform() * c->GetConstraintToBody2Matrix().GetTranslation();
            const auto delta = JPH::Vec3(pb - pa);
            const auto length = double(delta.Length());
            if (length < 1e-8) return out; // Axis undefined; never guess one for energy.
            const auto axis = delta / float(length);
            auto inverseMass = [&](const JPH::Body &body, JPH::RVec3Arg point) {
                if (!body.IsDynamic()) return 0.;
                const auto r = JPH::Vec3(point - body.GetCenterOfMassPosition()).Cross(axis);
                const auto *mp = body.GetMotionProperties();
                return double(mp->GetInverseMass()) + double(r.Dot(mp->MultiplyWorldSpaceInverseInertiaByVector(body.GetRotation(), r)));
            };
            const double inverse = inverseMass(*a, pa) + inverseMass(*b, pb);
            if (inverse <= 1e-12) return out;
            const double extension = length - std::clamp(length, double(distance->GetMinDistance()), double(distance->GetMaxDistance()));
            const double omega = 2 * 3.14159265358979323846 * joint.desc.frequency;
            out.effectiveMass = 1 / inverse; out.extension = extension; out.axis = pos(axis);
            out.dynamicA = a->IsDynamic(); out.dynamicB = b->IsDynamic();
            out.stiffness = omega * omega / inverse;
            // Jolt frequency spring k=m_eff*w^2, c=2*m_eff*zeta*w.
            // Effective mass is configuration-dependent for offset anchors.
            out.damping = extension != 0 || distance->GetMinDistance() == distance->GetMaxDistance()
                ? 2 * joint.desc.damping * omega / inverse : 0;
            out.potential = .5 * out.stiffness * extension * extension;
            out.coordinate = length;
            out.rate = double((b->GetPointVelocity(pb) - a->GetPointVelocity(pa)).Dot(axis));
            out.supportRate = (a->IsKinematic() ? double(a->GetPointVelocity(pa).Dot(axis)) : 0)
                - (b->IsKinematic() ? double(b->GetPointVelocity(pb).Dot(axis)) : 0);
            out.supportWorkAvailable = true;
            out.lossStatus = JointLossStatus::closedAxial;
            if(joint.desc.frequency<=0) out.lossStatus=JointLossStatus::unsupportedJoint;
            else if(distance->GetMinDistance()!=distance->GetMaxDistance()) out.lossStatus=JointLossStatus::rangedLimit;
            else if(c->GetConstraintToBody1Matrix().GetTranslation().Length()>1e-6f ||
                    c->GetConstraintToBody2Matrix().GetTranslation().Length()>1e-6f)out.lossStatus=JointLossStatus::offsetAnchor;
            else for(const auto *body:{a,b}) {
                if(body->IsStatic())continue;
                if(body->IsKinematic()) {out.lossStatus=JointLossStatus::externalInput;break;}
                const auto *mp=body->GetMotionProperties();
                if(mp->GetInverseMass()<=0) {out.lossStatus=JointLossStatus::externalInput;break;}
                const auto totalForce=body->GetAccumulatedForce()+world.GetGravity()*float(mp->GetGravityFactor()/mp->GetInverseMass());
                if(!body->IsActive()) {out.lossStatus=JointLossStatus::inactiveBody;break;}
                if(totalForce.Length()>1e-7f || body->GetAccumulatedTorque().Length()>1e-7f ||
                    mp->GetLinearDamping()!=0 || mp->GetAngularDamping()!=0 || body->GetApplyGyroscopicForce() ||
                    static_cast<unsigned>(mp->GetAllowedDOFs())!=63 || body->GetLinearVelocity().Length()>=mp->GetMaxLinearVelocity()*.9999f) {
                    out.lossStatus=JointLossStatus::externalInput;break;
                }
                if(body->GetAngularVelocity().Length()>1e-7f ||
                    body->GetLinearVelocity().Cross(axis).Length()>1e-6f*std::max(1.f,body->GetLinearVelocity().Length())) {
                    out.lossStatus=JointLossStatus::nonAxialMotion;break;
                }
            }
        } else if (kind == "hinge") {
            const auto *hinge = static_cast<const JPH::HingeConstraint *>(c);
            const auto axis = a->GetRotation() * hinge->GetLocalSpaceHingeAxis1();
            out.rate = double((b->GetAngularVelocity() - a->GetAngularVelocity()).Dot(axis));
            out.coordinate = hinge->GetCurrentAngle();
        } else if (kind == "slider") {
            out.coordinate = static_cast<const JPH::SliderConstraint *>(c)->GetCurrentPosition();
            const auto frame = c->GetConstraintToBody1Matrix();
            const auto axis = a->GetRotation() * frame.GetAxisX();
            const auto pa = a->GetCenterOfMassTransform() * frame.GetTranslation();
            const auto pb = b->GetCenterOfMassTransform() * c->GetConstraintToBody2Matrix().GetTranslation();
            out.rate = double((b->GetPointVelocity(pb) - a->GetPointVelocity(pa)).Dot(axis))
                + double(JPH::Vec3(pb - pa).Dot(a->GetAngularVelocity().Cross(axis)));
        } else return out;
        out.available = std::isfinite(out.coordinate) && std::isfinite(out.potential) && std::isfinite(out.stiffness)
            && std::isfinite(out.damping) && std::isfinite(out.rate);
        return out;
    }
    double energyDt = 0;
    std::map<Handle, Joint> joints;
    struct Record {
        ContactSample contact;
        double massA = 0, massB = 0;
        bool untrackedDynamic = false, movingKinematic = false;
        double supportWork = 0;
    };
    ContactPolicy contactPolicy; // Replaced only between Jolt updates.
    std::array<SlideContact, 256> slidingContacts{};
    std::size_t slidingCount = 0, slidingDropped = 0;
    std::array<Record, 512> records{};
    std::size_t count = 0;
    std::uint64_t overflow = 0;
    std::mutex mutex;
    bool captureEnabled = false, springAuditEnabled = false;
    struct SpringContact {
        EntityId partner = 0;
        Position normal;
        bool seen = false, staticOnly = true, samePartner = true, sameNormal = true;
    };
    std::map<EntityId,SpringContact> springContacts;
    std::set<EntityId> contactBodies; // At most the registered bodies, cleared every step.
    JPH::CollisionGroup::GroupID nextReleaseGroup = 1;
    bool auditConstraints = true;
    explicit Impl(JPH::PhysicsSystem &w, bool audit) : world(w), auditConstraints(audit) {
        previous = w.GetContactListener();
        w.SetContactListener(this);
    }
    ~Impl() {
        for (auto &j : joints)
            world.RemoveConstraint(j.second.solverConstraint);
        world.SetContactListener(previous);
    }
    EntityId id(const JPH::BodyID &b) const {
        auto i = reverse.find(b.GetIndexAndSequenceNumber());
        return i == reverse.end() ? 0 : i->second;
    }
    JPH::ValidateResult OnContactValidate(const JPH::Body &a, const JPH::Body &b, JPH::RVec3Arg base,
                                          const JPH::CollideShapeResult &r) override {
        auto ia = options.find(id(a.GetID())), ib = options.find(id(b.GetID()));
        const BodyOptions da = ia == options.end() ? BodyOptions{} : ia->second,
                          db = ib == options.end() ? BodyOptions{} : ib->second;
        if (!(da.category & db.mask) || !(db.category & da.mask))
            return JPH::ValidateResult::RejectAllContactsForThisBodyPair;
        return previous ? previous->OnContactValidate(a, b, base, r)
                        : JPH::ValidateResult::AcceptAllContactsForThisBodyPair;
    }
    void capture(const JPH::Body &a, const JPH::Body &b, const JPH::ContactManifold &m,
                 const JPH::ContactSettings &s, bool begin) {
        if(springAuditEnabled) {
            std::lock_guard<std::mutex> lock(mutex);
            auto audit=[&](const JPH::Body &target,const JPH::Body &other,Position normal) {
                const auto entity=id(target.GetID());if(!entity)return;
                contactBodies.insert(entity);
                if(!target.IsDynamic())return;
                auto &entry=springContacts[entity];const auto partner=id(other.GetID());
                if(!entry.seen){entry.partner=partner;entry.normal=normal;entry.seen=true;}
                else {entry.samePartner &= entry.partner==partner;entry.sameNormal &= dot(entry.normal,normal)>1-1e-5;}
                entry.staticOnly &= other.IsStatic();
            };
            audit(a,b,pos(m.mWorldSpaceNormal));audit(b,a,mul(pos(m.mWorldSpaceNormal),-1));
        }
        if (!captureEnabled || (!id(a.GetID()) && !id(b.GetID())))
            return;
        Record record;
        auto &c = record.contact;
        c.a = id(a.GetID());
        c.b = id(b.GetID());
        record.untrackedDynamic = (a.IsDynamic() && !c.a) || (b.IsDynamic() && !c.b);
        record.movingKinematic = (a.IsKinematic() && (a.GetLinearVelocity().LengthSq() > 0 || a.GetAngularVelocity().LengthSq() > 0)) ||
                                 (b.IsKinematic() && (b.GetLinearVelocity().LengthSq() > 0 || b.GetAngularVelocity().LengthSq() > 0));
        c.normal = pos(m.mWorldSpaceNormal);
        c.begin = begin;
        c.penetration = m.mPenetrationDepth;
        c.points = unsigned(m.mRelativeContactPointsOn1.size());
        if (!c.points)
            return;
        auto point = m.GetWorldSpaceContactPointOn1(0);
        for (unsigned i = 1; i < c.points; ++i) point += m.GetWorldSpaceContactPointOn1(i);
        point /= float(c.points); // Face centroid; independent of manifold point ordering.
        c.point = {point.GetX(), point.GetY(), point.GetZ()};
        c.relativeVelocity = pos(a.GetPointVelocity(point) - b.GetPointVelocity(point));
        if (!begin && !record.movingKinematic && dot(c.relativeVelocity, c.normal) < .05)
            return;
        c.linearA=pos(a.GetLinearVelocity());c.linearB=pos(b.GetLinearVelocity());
        c.angularA=pos(a.GetAngularVelocity());c.angularB=pos(b.GetAngularVelocity());
        const auto qa=a.GetRotation(),qb=b.GetRotation();
        c.rotationA={qa.GetW(),qa.GetX(),qa.GetY(),qa.GetZ()};
        c.rotationB={qb.GetW(),qb.GetX(),qb.GetY(),qb.GetZ()};
        if(c.points>=3){
            // Jolt does not guarantee point order. Sort the projected points around their centroid.
            const auto normal=m.mWorldSpaceNormal;
            const auto basis=(std::abs(normal.GetX())<.8f?JPH::Vec3::sAxisX():JPH::Vec3::sAxisY()).Cross(normal).Normalized();
            const auto tangent=normal.Cross(basis);
            struct Point { double x=0,y=0,angle=0; };
            std::array<Point,64> projected{};
            for(unsigned i=0;i<c.points;++i){
                const JPH::Vec3 delta(m.GetWorldSpaceContactPointOn1(i)-point);
                const double x=delta.Dot(basis),y=delta.Dot(tangent);
                projected[i]={x,y,std::atan2(y,x)};
            }
            std::sort(projected.begin(),projected.begin()+c.points,[](const Point& p,const Point& q){return p.angle<q.angle;});
            for(unsigned i=0;i<c.points;++i){
                const auto& p=projected[i];const auto& q=projected[(i+1)%c.points];
                c.patchArea+=p.x*q.y-p.y*q.x;
            }
            c.patchArea=std::abs(c.patchArea)*.5;
        }
        JPH::CollisionEstimationResult estimated;
        JPH::EstimateCollisionResponse(a, b, m, estimated, s.mCombinedFriction, s.mCombinedRestitution,
                                       world.GetPhysicsSettings().mMinVelocityForRestitution, 4);
#if JPH_VERSION_MAJOR == 5 && JPH_VERSION_MINOR < 6
        unsigned contactIndex = 0;
        for (const auto &i : estimated.mImpulses) {
            c.normalImpulse += i.mContactImpulse;
            c.tangentImpulse += std::hypot(i.mFrictionImpulse1, i.mFrictionImpulse2);
            // EstimateCollisionResponse applies -P to A and +P to B.
            // Work supplied by a prescribed support is minus work on that support.
            const auto impulse = m.mWorldSpaceNormal*i.mContactImpulse
                + estimated.mTangent1*i.mFrictionImpulse1 + estimated.mTangent2*i.mFrictionImpulse2;
            if (a.IsKinematic()) record.supportWork += double(impulse.Dot(a.GetPointVelocity(m.GetWorldSpaceContactPointOn1(contactIndex))));
            if (b.IsKinematic()) record.supportWork -= double(impulse.Dot(b.GetPointVelocity(m.GetWorldSpaceContactPointOn2(contactIndex))));
            ++contactIndex;
        }
#else
        for (unsigned i = 0; i < estimated.mContactImpulse.size(); ++i) {
            const float normalImpulse = estimated.mContactImpulse[i];
            const auto impulse = m.mWorldSpaceNormal * normalImpulse;
            c.normalImpulse += normalImpulse;
            if (a.IsKinematic()) record.supportWork += double(impulse.Dot(a.GetPointVelocity(m.GetWorldSpaceContactPointOn1(i))));
            if (b.IsKinematic()) record.supportWork -= double(impulse.Dot(b.GetPointVelocity(m.GetWorldSpaceContactPointOn2(i))));
        }
        // Jolt 5.6 estimates one friction impulse for the entire manifold.
        c.tangentImpulse = std::hypot(estimated.mFrictionImpulse1, estimated.mFrictionImpulse2);
        const auto friction = estimated.mTangent1 * estimated.mFrictionImpulse1 + estimated.mTangent2 * estimated.mFrictionImpulse2;
        const auto frictionPoint = m.mBaseOffset + estimated.mFrictionPoint;
        const auto angularFriction = m.mWorldSpaceNormal * estimated.mAngularFrictionImpulse;
        if (a.IsKinematic()) record.supportWork += double(friction.Dot(a.GetPointVelocity(frictionPoint)) + angularFriction.Dot(a.GetAngularVelocity()));
        if (b.IsKinematic()) record.supportWork -= double(friction.Dot(b.GetPointVelocity(frictionPoint)) + angularFriction.Dot(b.GetAngularVelocity()));
#endif
        if (a.IsDynamic() && a.GetMotionProperties()->GetInverseMass() > 0)
            record.massA = 1 / a.GetMotionProperties()->GetInverseMass();
        if (b.IsDynamic() && b.GetMotionProperties()->GetInverseMass() > 0)
            record.massB = 1 / b.GetMotionProperties()->GetInverseMass();
        std::lock_guard<std::mutex> lock(mutex);
        if (count < records.size())
            records[count++] = record;
        else
            ++overflow;
    }
    void applyContactPolicy(const JPH::Body &a, const JPH::Body &b, const JPH::ContactManifold &m,
                            JPH::ContactSettings &settings) {
        if (settings.mIsSensor || (contactPolicy.rules.empty() && contactPolicy.slideObservers.empty()))
            return;
        const auto entityA = id(a.GetID()), entityB = id(b.GetID());
        // A world collider without a NoContent entity has no material ID here.
        if (!entityA || !entityB)
            return;
        const auto rule = contactPolicy.rules.find(std::minmax(entityA, entityB));
        if (rule != contactPolicy.rules.end()) {
            if (rule->second.friction)
                settings.mCombinedFriction = float(*rule->second.friction);
            if (rule->second.restitution)
                settings.mCombinedRestitution = float(*rule->second.restitution);
        }
        if ((!contactPolicy.slideObservers.count(entityA) && !contactPolicy.slideObservers.count(entityB)) ||
            m.mRelativeContactPointsOn1.empty())
            return;
        auto point = m.GetWorldSpaceContactPointOn1(0);
        for (unsigned i = 1; i < m.mRelativeContactPointsOn1.size(); ++i)
            point += m.GetWorldSpaceContactPointOn1(i);
        point /= float(m.mRelativeContactPointsOn1.size());
        const auto relative = a.GetPointVelocity(point) - b.GetPointVelocity(point);
        const auto normal = m.mWorldSpaceNormal;
        const auto speed = (relative - normal * relative.Dot(normal)).Length();
        if (!std::isfinite(speed) || speed < .08f)
            return;
        const SlideContact sample{entityA, entityB, {point.GetX(), point.GetY(), point.GetZ()}, pos(normal),
                                  speed, settings.mCombinedFriction, settings.mCombinedRestitution,
                                  rule != contactPolicy.rules.end()};
        std::lock_guard<std::mutex> lock(mutex);
        if (slidingCount < slidingContacts.size())
            slidingContacts[slidingCount++] = sample;
        else
            ++slidingDropped;
    }
    void OnContactAdded(const JPH::Body &a, const JPH::Body &b, const JPH::ContactManifold &m,
                        JPH::ContactSettings &s) override {
        if (previous)
            previous->OnContactAdded(a, b, m, s);
        applyContactPolicy(a, b, m, s);
        capture(a, b, m, s, true);
    }
    void OnContactPersisted(const JPH::Body &a, const JPH::Body &b, const JPH::ContactManifold &m,
                            JPH::ContactSettings &s) override {
        if (previous)
            previous->OnContactPersisted(a, b, m, s);
        applyContactPolicy(a, b, m, s);
        capture(a, b, m, s, false);
    }
    void OnContactRemoved(const JPH::SubShapeIDPair &p) override {
        if (previous)
            previous->OnContactRemoved(p);
    }
};
JoltAccess::JoltAccess(JPH::PhysicsSystem &w, bool audit) : impl_(std::make_unique<Impl>(w,audit)) {}
JoltAccess::~JoltAccess() = default;
void JoltAccess::track(EntityId id, JPH::BodyID b) {
    impl_->bodies.emplace(id, b);
    impl_->reverse.emplace(b.GetIndexAndSequenceNumber(), id);
}
JPH::BodyID JoltAccess::body(EntityId id) const {
    auto i = impl_->bodies.find(id);
    return i == impl_->bodies.end() ? JPH::BodyID() : i->second;
}
void JoltAccess::untrack(EntityId id) {
    for (auto i = impl_->joints.begin(); i != impl_->joints.end();)
        if (i->second.desc.a == id || i->second.desc.b == id) {
            impl_->world.RemoveConstraint(i->second.solverConstraint);
            i = impl_->joints.erase(i);
        } else
            ++i;
    impl_->reverse.erase(body(id).GetIndexAndSequenceNumber());
    impl_->bodies.erase(id);
    impl_->options.erase(id);
    impl_->preVelocity.erase(id);
}
bool JoltAccess::force(EntityId id, const Force &f) {
    const auto b = body(id);
    if (b.IsInvalid())
        return false;
    auto &api = impl_->world.GetBodyInterface();
    if (f.impulse) {
        if (f.torque)
            api.AddAngularImpulse(b, vec(f.value));
        else if (f.atPoint)
            api.AddImpulse(b, vec(f.value), rvec(f.point));
        else
            api.AddImpulse(b, vec(f.value));
    } else if (f.torque)
        api.AddTorque(b, vec(f.value));
    else if (f.atPoint)
        api.AddForce(b, vec(f.value), rvec(f.point));
    else
        api.AddForce(b, vec(f.value));
    return true;
}
bool JoltAccess::configure(EntityId id, const BodyOptions &o) {
    auto b = body(id);
    if (b.IsInvalid())
        return false;
    {
        JPH::BodyLockWrite lock(impl_->world.GetBodyLockInterface(), b);
        if (!lock.Succeeded())
            return false;
        auto &value = lock.GetBody();
        value.SetAllowSleeping(o.sleeping);
        if (!value.IsStatic()) {
            auto *m = value.GetMotionProperties();
            m->SetGravityFactor(float(o.gravity));
            m->SetLinearDamping(float(o.linearDamping));
            m->SetAngularDamping(float(o.angularDamping));
            m->SetMaxLinearVelocity(float(o.maxLinearSpeed));
            m->SetMaxAngularVelocity(float(o.maxAngularSpeed));
            m->SetNumVelocityStepsOverride(o.velocityIterations);
            m->SetNumPositionStepsOverride(o.positionIterations);
            if (value.IsDynamic() && o.mass > 0) {
                auto mass = value.GetShape()->GetMassProperties();
                mass.ScaleToMass(float(o.mass));
                m->SetMassProperties(JPH::EAllowedDOFs(o.allowedDofs), mass);
            }
        }
    }
    auto &api = impl_->world.GetBodyInterface();
    if (api.GetMotionType(b) == JPH::EMotionType::Dynamic)
        api.SetMotionQuality(b, o.ccd ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete);
    api.InvalidateContactCache(b);
    impl_->options[id] = o;
    return true;
}
BodyInfo JoltAccess::info(EntityId id, std::optional<double> level) const {
    BodyInfo result;
    if (auto before = impl_->preEnergy.find(id); before != impl_->preEnergy.end()) {
        result.sampledForce = before->second.force; result.sampledTorque = before->second.torque;
        result.forceSampleAvailable = true;
        result.sampledTorqueWork = before->second.torqueWork; result.energySampleDt = impl_->energyDt;
        result.torqueWorkAvailable = true; result.torqueWorkSupported = before->second.torqueWorkSupported;
    }
    JPH::BodyLockRead lock(impl_->world.GetBodyLockInterface(), body(id));
    if (!lock.Succeeded())
        return result;
    const auto &b = lock.GetBody();
    auto p = b.GetCenterOfMassPosition();
    result.centerOfMass = {p.GetX(), p.GetY(), p.GetZ()};
    const auto &bounds = b.GetWorldSpaceBounds();
    result.boundsMin = pos(bounds.mMin);
    result.boundsMax = pos(bounds.mMax);
    if (b.IsDynamic()) {
        result.gravityFactor = b.GetMotionProperties()->GetGravityFactor();
        auto m = b.GetInverseInertia();
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col)
                result.inverseInertia[row * 3 + col] = m(col, row);
    }
    if (level) {
        float total = 0, submerged = 0;
        JPH::Vec3 center;
        auto transform = b.GetCenterOfMassTransform().ToMat44();
        b.GetShape()->GetSubmergedVolume(transform, JPH::Vec3::sReplicate(1),
                                         JPH::Plane(JPH::Vec3::sAxisY(), float(-*level)), total, submerged,
                                         center
#ifdef JPH_DEBUG_RENDERER
                                         ,
                                         JPH::RVec3::sZero()
#endif
        );
        result.totalVolume = b.GetShape()->GetVolume();
        result.submergedVolume =
            total > 0 ? result.totalVolume * std::clamp(double(submerged / total), 0., 1.) : 0;
        result.buoyancyCenter = pos(center);
    }
    return result;
}
Position JoltAccess::gravity() const { return pos(impl_->world.GetGravity()); }
void JoltAccess::captureContacts(bool enabled) { impl_->captureEnabled = enabled; }
void JoltAccess::setContactPolicy(ContactPolicy next) {
    const auto &previous = impl_->contactPolicy.rules;
    if (previous != next.rules) {
        std::set<EntityId> affected;
        const auto collect = [&](const auto &from, const auto &to) {
            for (const auto &[pair, coefficients] : from) {
                const auto found = to.find(pair);
                if (found == to.end() || !(coefficients == found->second)) {
                    affected.insert(pair.first);
                    affected.insert(pair.second);
                }
            }
        };
        collect(previous, next.rules);
        collect(next.rules, previous);
        auto &interface = impl_->world.GetBodyInterface();
        for (auto entity : affected) {
            const auto id = body(entity);
            if (id.IsInvalid())
                continue;
            interface.InvalidateContactCache(id);
            if (interface.GetMotionType(id) == JPH::EMotionType::Dynamic)
                interface.ActivateBody(id);
        }
    }
    impl_->contactPolicy = std::move(next);
}
SlideContactBatch JoltAccess::takeSlidingContacts() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    SlideContactBatch batch;
    batch.contacts.assign(impl_->slidingContacts.begin(), impl_->slidingContacts.begin() + impl_->slidingCount);
    batch.dropped = impl_->slidingDropped;
    impl_->slidingCount = impl_->slidingDropped = 0;
    return batch;
}
bool JoltAccess::separateContacts(const std::vector<EntityId> &members) {
    if (members.empty() || members.size() > 64)
        return false;
    for (auto id : members)
        if (body(id).IsInvalid())
            return false;
    JPH::Ref<JPH::GroupFilterTable> filter = new JPH::GroupFilterTable(unsigned(members.size()));
    for (unsigned i = 0; i < members.size(); ++i)
        for (unsigned j = i + 1; j < members.size(); ++j)
            filter->DisableCollision(i, j);
    const auto group = impl_->nextReleaseGroup++;
    auto &api = impl_->world.GetBodyInterface();
    for (unsigned i = 0; i < members.size(); ++i) {
        {
            JPH::BodyLockWrite lock(impl_->world.GetBodyLockInterface(), body(members[i]));
            if (!lock.Succeeded())
                return false;
            lock.GetBody().SetCollisionGroup({filter, group, i});
        }
        api.InvalidateContactCache(body(members[i]));
    }
    return true;
}
void JoltAccess::restoreContacts(EntityId id) {
    if (body(id).IsInvalid())
        return;
    {
        JPH::BodyLockWrite lock(impl_->world.GetBodyLockInterface(), body(id));
        if (lock.Succeeded())
            lock.GetBody().SetCollisionGroup({});
    }
    impl_->world.GetBodyInterface().InvalidateContactCache(body(id));
}
void JoltAccess::beforeStep(double dt) {
    impl_->energyDt = dt;
    impl_->contactBodies.clear(); impl_->springContacts.clear(); impl_->springAuditEnabled=false;
    for(const auto &entry:impl_->joints)impl_->springAuditEnabled |=
        (entry.second.desc.kind=="spring" || entry.second.desc.kind=="distance") && entry.second.desc.frequency>0;
    for (auto &entry : impl_->joints) {
        if(entry.second.audit)entry.second.audit->resetWork();
        entry.second.before = impl_->observe(entry.second);
        entry.second.energy = {};
    }
    impl_->preVelocity.clear();
    impl_->preEnergy.clear();
    for (const auto &entry : impl_->bodies) {
        JPH::BodyLockRead lock(impl_->world.GetBodyLockInterface(), entry.second);
        if (!lock.Succeeded()) continue;
        const auto &b = lock.GetBody();
        impl_->preVelocity.emplace(entry.first, pos(b.GetLinearVelocity()));
        if (!b.IsDynamic()) continue;
        const auto *mp = b.GetMotionProperties();
        if (mp->GetInverseMass() <= 0) continue;
        Impl::EnergyState state;
        state.position = pos(b.GetCenterOfMassPosition());
        state.kinetic = Impl::kinetic(b, b.GetLinearVelocity(), b.GetAngularVelocity());
        const auto mass = 1. / mp->GetInverseMass();
        state.force = add(pos(b.GetAccumulatedForce()), mul(gravity(), mass * mp->GetGravityFactor()));
        state.torque = pos(b.GetAccumulatedTorque());
        // Match Jolt's free integration damping; excludes damping from damage.
        const auto v = b.GetLinearVelocity() + vec(mul(state.force, dt / mass));
        const auto w = b.GetAngularVelocity() + float(dt) * mp->MultiplyWorldSpaceInverseInertiaByVector(b.GetRotation(), b.GetAccumulatedTorque());
        state.damping = b.IsActive() ? std::max(0., Impl::kinetic(b, v, w) -
            Impl::kinetic(b, v * std::max(0.f, 1.f - mp->GetLinearDamping() * float(dt)),
                             w * std::max(0.f, 1.f - mp->GetAngularDamping() * float(dt)))) : 0;
        // Work of Jolt's force/torque integration stage, before damping/contact solve.
        // Endpoint velocity after collision must not be used to re-charge this work.
        state.torqueWork = b.IsActive() ? .5 * dt * dot(state.torque, add(pos(b.GetAngularVelocity()), pos(w))) : 0;
        const auto inverse = mp->GetInverseInertiaDiagonal();
        const double smallest = std::min({double(inverse[0]),double(inverse[1]),double(inverse[2])});
        const double largest = std::max({double(inverse[0]),double(inverse[1]),double(inverse[2])});
        // Constant spherical inertia permits a verified force-stage energy account.
        // Anisotropic / locked-axis bodies retain limitation 4 when driven by torque.
        state.torqueWorkSupported = smallest>0 && largest-smallest<=largest*1e-6 && !b.GetApplyGyroscopicForce();
        if (length(state.torque) >= 1e-9 && !state.torqueWorkSupported) state.limitations |= 4;
        if (b.GetApplyGyroscopicForce()) state.limitations |= 8;
        if ((v * std::max(0.f, 1.f - mp->GetLinearDamping() * float(dt))).Length() >= mp->GetMaxLinearVelocity() ||
            (w * std::max(0.f, 1.f - mp->GetAngularDamping() * float(dt))).Length() >= mp->GetMaxAngularVelocity())
            state.limitations |= 16;
        state.valid = state.limitations == 0;
        impl_->preEnergy.emplace(entry.first, state);
    }
}
std::vector<ContactSample> JoltAccess::interactions() {
    std::vector<ContactSample> result;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    // One ledger per connected contact component. A body's lost energy may not
    // be spent once per manifold, per damage model, or per wall.
    std::map<EntityId, EntityId> parents;
    auto root = [&](EntityId id) {
        while (parents.at(id) != id) id = parents.at(id);
        return id;
    };
    auto join = [&](EntityId a, EntityId b) {
        if (a) parents.emplace(a, a);
        if (b) parents.emplace(b, b);
        if (a && b) parents[root(b)] = root(a);
    };
    for (std::size_t i = 0; i < impl_->count; ++i)
        join(impl_->records[i].contact.a, impl_->records[i].contact.b);
    std::map<EntityId,unsigned> jointDegrees;
    for (const auto &j : impl_->joints) {
        join(j.second.desc.a, j.second.desc.b);
        ++jointDegrees[j.second.desc.a]; ++jointDegrees[j.second.desc.b];
    }
    std::map<EntityId, std::shared_ptr<ImpactEnergyLedger>> ledgers;
    for (const auto &entry : parents) {
        auto &ledger = ledgers[root(entry.first)];
        if (!ledger) { ledger = std::make_shared<ImpactEnergyLedger>(); ledger->id = impl_->nextLedger++; }
        const auto before = impl_->preEnergy.find(entry.first);
        if (before == impl_->preEnergy.end()) continue; // Static: zero kinetic energy/work.
        JPH::BodyLockRead bodyLock(impl_->world.GetBodyLockInterface(), body(entry.first));
        if (!bodyLock.Succeeded()) { ledger->complete = false; ledger->limitations |= 256; continue; }
        const auto &b = bodyLock.GetBody();
        const auto &state = before->second;
        if (b.IsDynamic()) {
            const auto *mp = b.GetMotionProperties();
            if (b.GetLinearVelocity().Length() >= mp->GetMaxLinearVelocity() * .9999f ||
                b.GetAngularVelocity().Length() >= mp->GetMaxAngularVelocity() * .9999f) {
                ledger->complete = false; ledger->limitations |= 16;
            }
        }
        ledger->kineticBefore += state.kinetic;
        ledger->kineticAfter += Impl::kinetic(b, b.GetLinearVelocity(), b.GetAngularVelocity());
        ledger->externalWork += dot(state.force, sub(pos(b.GetCenterOfMassPosition()), state.position)) + state.torqueWork;
        ledger->torqueWork += state.torqueWork;
        ledger->dampingLoss += state.damping;
        ledger->complete &= state.valid && std::isfinite(ledger->balance());
        ledger->limitations |= state.limitations;
        if (!std::isfinite(ledger->balance())) ledger->limitations |= 128;
        if (!ledger->complete && !ledger->limitations) ledger->limitations |= 16;
    }
    // Diagnostic accounting is separate from eligibility for irreversible damage.
    // Implicit spring damping / constraint stabilization are not material fracture.
    for (auto &j : impl_->joints) {
        auto &joint = j.second;
        const auto after = impl_->observe(joint);
        const auto &before = joint.before;
        auto &e = joint.energy;
        const double dt = impl_->energyDt;
        e.available = before.available && after.available && dt > 0;
        if (e.available) {
            e.potentialBefore = before.potential; e.potentialAfter = after.potential;
            e.stiffness = after.stiffness;
            e.supportWorkAvailable = before.supportWorkAvailable;
            if (e.supportWorkAvailable && (joint.desc.kind=="distance" || joint.desc.kind=="spring"))
                e.supportWork = static_cast<JPH::DistanceConstraint *>(joint.constraint.GetPtr())->GetTotalLambdaPosition() * before.supportRate;
            e.dampingLoss = .5 * dt * (before.damping * before.rate * before.rate + after.damping * after.rate * after.rate);
            if (joint.desc.motor) {
                double impulse = 0, rate = 0;
                if (joint.desc.kind == "hinge") {
                    impulse = static_cast<JPH::HingeConstraint *>(joint.constraint.GetPtr())->GetTotalLambdaMotor();
                    rate = .5 * (before.rate + after.rate);
                } else if (joint.desc.kind == "slider") {
                    impulse = static_cast<JPH::SliderConstraint *>(joint.constraint.GetPtr())->GetTotalLambdaMotor();
                    rate = .5 * (before.rate + after.rate);
                }
                // Signed work; a braking motor can absorb mechanical energy.
                e.motorWork = impulse * rate;
            }
            e.available = std::isfinite(e.motorWork) && std::isfinite(e.dampingLoss) && std::isfinite(e.supportWork);
            if (!e.available) e = {};
        }
        if(joint.audit) {
            const auto work=joint.audit->work();
            e.solverWorkAvailable=work.available();e.solverWorkLimited=work.limited;
            e.solverWarmWork=work.warmWork;e.solverVelocityWork=work.velocityWork;
            e.solverPositionKineticWork=work.positionKineticWork;
            e.solverWarmCalls=work.warmCalls;e.solverVelocityCalls=work.velocityCalls;e.solverPositionCalls=work.positionCalls;
        }
        if(e.available) {
            e.lossStatus=before.lossStatus==JointLossStatus::closedAxial?after.lossStatus:before.lossStatus;
            const auto axialStatus=e.lossStatus;
            const bool singleConstraint=(!before.dynamicA || jointDegrees[joint.desc.a]==1) &&
                (!before.dynamicB || jointDegrees[joint.desc.b]==1);
            const bool sameGeometry=dot(before.axis,after.axis)>1-1e-6 &&
                std::abs(before.effectiveMass-after.effectiveMass)<=1e-6*before.effectiveMass &&
                std::abs(before.stiffness-after.stiffness)<=1e-6*before.stiffness;
            if((before.dynamicA && impl_->contactBodies.count(joint.desc.a)) ||
               (before.dynamicB && impl_->contactBodies.count(joint.desc.b)))e.lossStatus=JointLossStatus::contact;
            else if((before.dynamicA && jointDegrees[joint.desc.a]!=1) ||
                    (before.dynamicB && jointDegrees[joint.desc.b]!=1))e.lossStatus=JointLossStatus::sharedConstraint;
            if(e.lossStatus==JointLossStatus::contact) {
                e.contactStatus=JointContactStatus::unsupportedGeometry;
                if(axialStatus==JointLossStatus::closedAxial && singleConstraint && sameGeometry && before.dynamicA!=before.dynamicB) {
                    const auto found=impl_->springContacts.find(before.dynamicA?joint.desc.a:joint.desc.b);
                    if(found!=impl_->springContacts.end()) {
                        const auto &contact=found->second;
                        if(!contact.partner)e.contactStatus=JointContactStatus::unknownPartner;
                        else if(!contact.staticOnly)e.contactStatus=JointContactStatus::nonStaticPartner;
                        else if(!contact.samePartner || !contact.sameNormal)e.contactStatus=JointContactStatus::mixedContacts;
                        else if(std::abs(dot(contact.normal,before.axis))>1-1e-5) {
                            // A convention for distributing NET step work, not a solver iteration trace.
                            // Actual spring lambda + measured momentum give the net contact impulse.
                            const double mass=before.effectiveMass,average=.5*(before.rate+after.rate);
                            e.contactPartner=contact.partner;
                            e.springImpulse=static_cast<JPH::DistanceConstraint *>(joint.constraint.GetPtr())->GetTotalLambdaPosition();
                            e.netContactImpulse=mass*(after.rate-before.rate)-e.springImpulse;
                            e.springKineticWork=e.springImpulse*average;e.contactKineticWork=e.netContactImpulse*average;
                            e.springChannelBalance=-e.springKineticWork-(after.potential-before.potential);
                            e.mechanicalLoss=.5*mass*(before.rate*before.rate-after.rate*after.rate)+before.potential-after.potential;
                            e.partitionResidual=e.mechanicalLoss-(e.springChannelBalance-e.contactKineticWork);
                            e.contactPositionResidual=(after.extension-before.extension)-dt*after.rate;
                            if(std::isfinite(e.partitionResidual) && std::isfinite(e.contactPositionResidual) &&
                               std::isfinite(e.springKineticWork) && std::isfinite(e.contactKineticWork) &&
                               std::isfinite(e.springChannelBalance) && std::isfinite(e.mechanicalLoss))
                                e.contactStatus=JointContactStatus::midpointEstimate;
                            else e.contactStatus=JointContactStatus::numericalMismatch;
                        }
                    }
                }
            }
            if(e.lossStatus==JointLossStatus::closedAxial) {
                const bool same=dot(before.axis,after.axis)>1-1e-6 &&
                    std::abs(before.effectiveMass-after.effectiveMass)<=1e-6*before.effectiveMass &&
                    std::abs(before.stiffness-after.stiffness)<=1e-6*before.stiffness;
                if(!same)e.lossStatus=JointLossStatus::changingGeometry;
                else {
                    const auto split=springEnergyBalance(before.effectiveMass,before.stiffness,before.damping,dt,
                        before.extension,after.extension,before.rate,after.rate);
                    e.balanceResidual=split.residual;
                    if(!split.valid)e.lossStatus=JointLossStatus::solverMismatch;
                    else {e.dampingLoss=split.physical; e.numericalLoss=split.numerical;}
                }
            }
        }
        if(e.contactStatus==JointContactStatus::midpointEstimate && e.solverWorkAvailable && !e.solverWorkLimited) {
            const double work=e.solverWarmWork+e.solverVelocityWork+e.solverPositionKineticWork;
            const auto dynamicId=before.dynamicA?joint.desc.a:joint.desc.b;
            const auto initial=impl_->preEnergy.find(dynamicId);
            const auto *body=impl_->world.GetBodyLockInterfaceNoLock().TryGetBody(this->body(dynamicId));
            if(initial!=impl_->preEnergy.end() && body) {
                const double kineticDelta=Impl::kinetic(*body,body->GetLinearVelocity(),body->GetAngularVelocity())-initial->second.kinetic;
                e.contactRemainderWork=kineticDelta-work;
                e.tracedSpringChannelBalance=-work-(after.potential-before.potential);
                e.mechanicalLoss=-kineticDelta+before.potential-after.potential;
                e.partitionResidual=e.mechanicalLoss-(e.springChannelBalance-e.contactKineticWork);
                e.contactRemainderAvailable=std::isfinite(e.contactRemainderWork) && std::isfinite(e.tracedSpringChannelBalance);
            }
        }
        auto &ledger = ledgers[root(joint.desc.a)];
        if(e.solverWorkAvailable) {
            ++ledger->jointSolverSamples;
            ledger->jointSolverVelocityWork+=e.solverVelocityWork;
            ledger->jointSolverWarmWork+=e.solverWarmWork;
            ledger->jointSolverPositionWork+=e.solverPositionKineticWork;
        }
        if(e.contactRemainderAvailable) {++ledger->jointContactRemainderSamples;ledger->jointContactRemainderWork+=e.contactRemainderWork;}
        if (e.available) {
            if(e.contactStatus==JointContactStatus::midpointEstimate) {
                ++ledger->jointContactPartitions;
                ledger->jointContactMidpointWork+=e.contactKineticWork;
                ledger->jointSpringChannelBalance+=e.springChannelBalance;
            }
            ledger->potentialBefore += e.potentialBefore;
            ledger->potentialAfter += e.potentialAfter;
            ledger->jointDampingLoss += e.dampingLoss;
            if(e.lossStatus==JointLossStatus::closedAxial)ledger->solverLoss+=e.numericalLoss;
            ledger->motorWork += e.motorWork;
            ledger->externalWork += e.motorWork + e.supportWork;
            ledger->supportWork += e.supportWork; ledger->jointSupportWork += e.supportWork;
            // motor_work and support_work are subsets of external_work, never extra income.
        }
        ledger->complete = false; ledger->limitations |= 32;
        if (!std::isfinite(ledger->balance())) ledger->limitations |= 128;
    }
    for (std::size_t i = 0; i < impl_->count; ++i) {
        auto &record = impl_->records[i];
        record.contact.energy = ledgers[root(record.contact.a ? record.contact.a : record.contact.b)];
        record.contact.energy->complete &= !record.untrackedDynamic && !record.movingKinematic && impl_->overflow == 0;
        if (record.untrackedDynamic) record.contact.energy->limitations |= 1;
        if (record.movingKinematic) {
            record.contact.energy->limitations |= 2;
            record.contact.energy->supportWork += record.supportWork;
            record.contact.energy->contactSupportWork += record.supportWork;
            record.contact.energy->externalWork += record.supportWork;
            if (!std::isfinite(record.contact.energy->balance())) record.contact.energy->limitations |= 128;
        }
        if (impl_->overflow) record.contact.energy->limitations |= 64;
    }
    result.reserve(impl_->count);
    for (std::size_t i = 0; i < impl_->count; ++i) {
        auto c = impl_->records[i].contact;
        auto delta = [&](EntityId id, double mass) {
            auto before = impl_->preVelocity.find(id);
            if (!id || before == impl_->preVelocity.end())
                return Position{};
            return mul(sub(pos(impl_->world.GetBodyInterface().GetLinearVelocity(body(id))), before->second),
                       mass);
        };
        c.momentumChangeA = delta(c.a, impl_->records[i].massA);
        c.momentumChangeB = delta(c.b, impl_->records[i].massB);
        result.push_back(c);
    }
    impl_->count = 0;
    impl_->overflow = 0;
    return result;
}
bool JoltAccess::joint(Handle handle, const JointDesc &d) {
    if (impl_->joints.count(handle) || body(d.a).IsInvalid() || body(d.b).IsInvalid())
        return false;
    // Called on the authority thread, while Jolt jobs are stopped.
    auto *a = impl_->world.GetBodyLockInterfaceNoLock().TryGetBody(body(d.a));
    auto *b = impl_->world.GetBodyLockInterfaceNoLock().TryGetBody(body(d.b));
    if (!a || !b || a == b)
        return false;
    JPH::Ref<JPH::TwoBodyConstraint> c;
    const auto axis = vec(normalized(d.axis));
    const auto normal = axis.GetNormalizedPerpendicular();
    auto pointA = d.automatic ? a->GetCenterOfMassPosition() : rvec(d.anchorA),
         pointB = d.automatic ? b->GetCenterOfMassPosition() : rvec(d.anchorB);
    if (d.kind == "fixed") {
        JPH::FixedConstraintSettings s;
        s.mAutoDetectPoint = d.automatic;
        s.mPoint1 = pointA;
        s.mPoint2 = pointB;
        c = d.flexureFrame ? fixedFromFrame(*a, *b, *d.flexureFrame)
                            : JPH::Ref<JPH::TwoBodyConstraint>(s.Create(*a, *b));
    } else if (d.kind == "point") {
        JPH::PointConstraintSettings s;
        s.mPoint1 = pointA;
        s.mPoint2 = d.automatic ? pointA : pointB;
        c = s.Create(*a, *b);
    } else if (d.kind == "distance" || d.kind == "spring") {
        JPH::DistanceConstraintSettings s;
        s.mPoint1 = pointA;
        s.mPoint2 = pointB;
        s.mMinDistance = float(d.minimum);
        s.mMaxDistance = float(d.maximum);
        s.mLimitsSpringSettings =
            JPH::SpringSettings(JPH::ESpringMode::FrequencyAndDamping, float(d.frequency), float(d.damping));
        c = s.Create(*a, *b);
    } else if (d.kind == "hinge") {
        JPH::HingeConstraintSettings s;
        s.mPoint1 = pointA;
        s.mPoint2 = d.automatic ? pointA : pointB;
        s.mHingeAxis1 = s.mHingeAxis2 = axis;
        s.mNormalAxis1 = s.mNormalAxis2 = normal;
        s.mLimitsMin = float(d.minimum);
        s.mLimitsMax = float(d.maximum);
        s.mMotorSettings.mMaxTorqueLimit = float(d.motorForce);
        s.mMotorSettings.mMinTorqueLimit = -float(d.motorForce);
        c = s.Create(*a, *b);
    } else if (d.kind == "slider") {
        JPH::SliderConstraintSettings s;
        s.mAutoDetectPoint = d.automatic;
        s.mPoint1 = pointA;
        s.mPoint2 = pointB;
        s.mSliderAxis1 = s.mSliderAxis2 = axis;
        s.mNormalAxis1 = s.mNormalAxis2 = normal;
        s.mLimitsMin = float(d.minimum);
        s.mLimitsMax = float(d.maximum);
        s.mMotorSettings.mMaxForceLimit = float(d.motorForce);
        s.mMotorSettings.mMinForceLimit = -float(d.motorForce);
        c = s.Create(*a, *b);
    } else
        return false;
    Impl::Joint joint;joint.desc=d;joint.constraint=c;joint.solverConstraint=c;
    if (d.flexure) {
        joint.sectionAxis = d.flexureFrame ? d.flexureFrame->axis :
            pos(a->GetRotation().Conjugated() * axis);
        joint.plasticTravel = d.flexureFrame ? d.flexureFrame->plasticTravel : 0.;
    }
    if(impl_->auditConstraints && (d.kind=="spring" || d.kind=="distance")) {
        auto *audit=new AuditedConstraint(c);joint.audit=audit;joint.solverConstraint=audit;
    }
    impl_->world.AddConstraint(joint.solverConstraint);
    impl_->joints.emplace(handle,std::move(joint));
    if (d.motor)
        motor(handle, d.motorSpeed, d.motorForce, true);
    return true;
}
bool JoltAccess::motor(Handle h, double speed, double limit, bool enabled) {
    auto i = impl_->joints.find(h);
    if (i == impl_->joints.end())
        return false;
    auto *c = i->second.constraint.GetPtr();
    if (i->second.desc.kind == "hinge") {
        auto &v = *static_cast<JPH::HingeConstraint *>(c);
        v.GetMotorSettings().mMaxTorqueLimit = float(limit);
        v.GetMotorSettings().mMinTorqueLimit = -float(limit);
        v.SetTargetAngularVelocity(float(speed));
        v.SetMotorState(enabled ? JPH::EMotorState::Velocity : JPH::EMotorState::Off);
    } else if (i->second.desc.kind == "slider") {
        auto &v = *static_cast<JPH::SliderConstraint *>(c);
        v.GetMotorSettings().mMaxForceLimit = float(limit);
        v.GetMotorSettings().mMinForceLimit = -float(limit);
        v.SetTargetVelocity(float(speed));
        v.SetMotorState(enabled ? JPH::EMotorState::Velocity : JPH::EMotorState::Off);
    } else
        return false;
    i->second.desc.motor = enabled;
    i->second.desc.motorSpeed = speed;
    i->second.desc.motorForce = limit;
    return true;
}
std::optional<FlexureFrame> JoltAccess::flexureFrame(Handle h) const {
    auto it = impl_->joints.find(h);
    if (it == impl_->joints.end() || !it->second.desc.flexure)
        return {};
    const auto &joint = it->second;
    const auto a = joint.constraint->GetConstraintToBody1Matrix();
    const auto b = joint.constraint->GetConstraintToBody2Matrix();
    const auto invRest = b.GetQuaternion().Normalized();
    return FlexureFrame{pos(a.GetTranslation()), pos(b.GetTranslation()), joint.sectionAxis,
                        {invRest.GetW(), invRest.GetX(), invRest.GetY(), invRest.GetZ()}, joint.plasticTravel};
}
bool JoltAccess::advanceFlexure(Handle h, Position offset) {
    auto frame = flexureFrame(h);
    if (!frame)
        return false;
    auto &joint = impl_->joints.at(h);
    const double angle = length(offset);
    if (!std::isfinite(angle) || angle < 1e-7 ||
        joint.plasticTravel + angle > joint.desc.flexure->plasticLimit + 1e-9)
        return false;
    auto *a = impl_->world.GetBodyLockInterfaceNoLock().TryGetBody(body(joint.desc.a));
    auto *b = impl_->world.GetBodyLockInterfaceNoLock().TryGetBody(body(joint.desc.b));
    if (!a || !b || !a->IsStatic() || !b->IsDynamic())
        return false;
    for (const auto &[otherHandle, other] : impl_->joints)
        if (otherHandle != h && (other.desc.a == joint.desc.b || other.desc.b == joint.desc.b))
            return false;
    const auto delta = JPH::Quat::sRotation(vec(mul(offset, 1. / angle)).Normalized(), float(angle));
    const auto target = (quat(frame->inverseRest) * delta.Conjugated()).Normalized();
    frame->inverseRest = {target.GetW(), target.GetX(), target.GetY(), target.GetZ()};
    auto replacement = fixedFromFrame(*a, *b, *frame);
    impl_->world.RemoveConstraint(joint.solverConstraint);
    joint.constraint = replacement;
    joint.solverConstraint = replacement;
    impl_->world.AddConstraint(replacement);
    joint.plasticTravel += angle;
    return true;
}
JointState JoltAccess::jointState(Handle h, double dt) const {
    JointState s;
    auto i = impl_->joints.find(h);
    if (i == impl_->joints.end())
        return s;
    s.exists = true;
    s.energy = i->second.energy;
    auto *c = i->second.constraint.GetPtr();
    double impulse = 0, angular = 0;
    const auto &type = i->second.desc.kind;
    if (type == "fixed") {
        auto *v = static_cast<JPH::FixedConstraint *>(c);
        impulse = v->GetTotalLambdaPosition().Length();
        angular = v->GetTotalLambdaRotation().Length();
        if (i->second.desc.flexure) {
            s.plasticTravel = i->second.plasticTravel;
            const auto *anchor = impl_->world.GetBodyLockInterfaceNoLock().TryGetBody(body(i->second.desc.a));
            if (anchor && c->IsActive() && dt > 0) {
                const auto local = pos(anchor->GetRotation().Conjugated() * v->GetTotalLambdaRotation());
                if (finiteVector(local))
                    s.jointMoment = mul(local, -1. / dt);
            }
        }
    } else if (type == "point")
        impulse = static_cast<JPH::PointConstraint *>(c)->GetTotalLambdaPosition().Length();
    else if (type == "distance" || type == "spring") {
        const double signedImpulse = static_cast<JPH::DistanceConstraint *>(c)->GetTotalLambdaPosition();
        impulse = std::abs(signedImpulse);
        s.coordinate = impl_->observe(i->second).coordinate;
        // Jolt's negative lambda pulls the anchors together. Sleeping constraints can retain an old lambda.
        if (i->second.desc.structural && c->IsActive() && s.coordinate > 1e-6 && dt > 0 &&
            std::isfinite(signedImpulse))
            s.axialForce = -signedImpulse / dt;
    }
    else if (type == "hinge") {
        auto *v = static_cast<JPH::HingeConstraint *>(c);
        impulse = v->GetTotalLambdaPosition().Length();
        auto r = v->GetTotalLambdaRotation();
        angular = std::hypot(r[0], r[1]) + std::abs(v->GetTotalLambdaMotor()) +
                  std::abs(v->GetTotalLambdaRotationLimits());
        s.coordinate = v->GetCurrentAngle();
    } else if (type == "slider") {
        auto *v = static_cast<JPH::SliderConstraint *>(c);
        auto p = v->GetTotalLambdaPosition();
        impulse = std::hypot(p[0], p[1]) + std::abs(v->GetTotalLambdaPositionLimits()) +
                  std::abs(v->GetTotalLambdaMotor());
        angular = v->GetTotalLambdaRotation().Length();
        s.coordinate = v->GetCurrentPosition();
    }
    s.force = impulse / std::max(dt, 1e-9);
    s.torque = angular / std::max(dt, 1e-9);
    return s;
}
JointRelease JoltAccess::releaseJointEnergy(Handle h, double budget) {
    JointRelease out;out.requested=budget;out.status=JointReleaseStatus::unsupported;
    auto it=impl_->joints.find(h);
    if(it==impl_->joints.end() || !std::isfinite(budget) || budget<0)return out;
    if(budget==0){out.status=JointReleaseStatus::noBudget;return out;}
    const auto &j=it->second;const auto &d=j.desc;
    if(j.releaseConsumed || (d.kind!="spring" && d.kind!="distance") || d.frequency<=0 || d.minimum!=d.maximum ||
       !j.energy.available || budget>j.energy.potentialAfter)return out;
    auto *constraint=j.constraint.GetPtr();
    if(constraint->GetConstraintToBody1Matrix().GetTranslation().Length()>1e-6f ||
       constraint->GetConstraintToBody2Matrix().GetTranslation().Length()>1e-6f)return out;
    for(const auto &other:impl_->joints)if(other.first!=h) {
        const auto &o=other.second.desc;
        if(o.a==d.a || o.a==d.b || o.b==d.a || o.b==d.b){out.status=JointReleaseStatus::sharedConstraint;return out;}
    }
    const JPH::BodyID ids[]={body(d.a),body(d.b)};
    JPH::BodyLockMultiWrite lock(impl_->world.GetBodyLockInterface(),ids,2);
    auto *a=lock.GetBody(0),*b=lock.GetBody(1);
    if(!a || !b || a->IsKinematic() || b->IsKinematic())return out;
    double inverse[2]={};JPH::Body *bodies[]={a,b};
    for(int i=0;i<2;++i)if(bodies[i]->IsDynamic()) {
        const auto *mp=bodies[i]->GetMotionProperties();
        if(!bodies[i]->IsActive() || unsigned(mp->GetAllowedDOFs())!=63)return out;
        if(impl_->contactBodies.count(i==0?d.a:d.b)){out.status=JointReleaseStatus::contact;return out;}
        inverse[i]=mp->GetInverseMass();
    }
    const double inv=inverse[0]+inverse[1];if(inv<=0)return out;
    const auto separation=pos(JPH::Vec3(b->GetCenterOfMassPosition()-a->GetCenterOfMassPosition()));
    const double distance=length(separation),extension=distance-d.minimum;
    if(distance<1e-8 || std::abs(extension)<1e-8)return out;
    const auto direction=mul(separation,(extension>0?1.:-1.)/distance);
    const auto va=a->GetLinearVelocity(),vb=b->GetLinearVelocity();
    const double rate=dot(sub(pos(va),pos(vb)),direction);
    // No instantaneous velocity reversal while the load still stretches/compresses
    // the spring. That path needs a finite-duration failure model.
    if(rate<0){out.status=JointReleaseStatus::opposedMotion;return out;}
    auto kinetic=[&](const JPH::Body &body,JPH::Vec3Arg velocity) {
        if(!body.IsDynamic())return 0.;
        const auto v=pos(velocity);
        return .5*dot(v,v)/body.GetMotionProperties()->GetInverseMass()+
            Impl::kinetic(body,JPH::Vec3::sZero(),body.GetAngularVelocity());
    };
    const double before=kinetic(*a,va)+kinetic(*b,vb);
    // Round toward an affordable result, then verify the actual float velocities.
    // Equal/opposite central impulses preserve linear and angular momentum.
    double target=budget*(1-1e-5);
    for(unsigned attempt=0;attempt<8;++attempt,target*=.99) {
        const double root=std::hypot(rate,std::sqrt(2*inv*target));
        const double impulse=rate>=0?2*target/(root+rate):(root-rate)/inv;
        if(!std::isfinite(impulse) || impulse<=0){out.status=JointReleaseStatus::numerical;return out;}
        const auto delta=mul(direction,impulse);
        const auto nextA=inverse[0]>0?vec(add(pos(va),mul(delta,inverse[0]))):va;
        const auto nextB=inverse[1]>0?vec(sub(pos(vb),mul(delta,inverse[1]))):vb;
        for(int i=0;i<2;++i)if(inverse[i]>0) {
            const auto v=i==0?nextA:nextB;
            if(!finiteVector(pos(v)) || v.Length()>=bodies[i]->GetMotionProperties()->GetMaxLinearVelocity()) {
                out.status=JointReleaseStatus::speedLimit;return out;
            }
        }
        Position actualA=inverse[0]>0?mul(sub(pos(nextA),pos(va)),1/inverse[0]):Position{};
        Position actualB=inverse[1]>0?mul(sub(pos(nextB),pos(vb)),1/inverse[1]):Position{};
        const double gained=.5*(dot(actualA,add(pos(nextA),pos(va)))+dot(actualB,add(pos(nextB),pos(vb))));
        if(!std::isfinite(gained) || gained<=0 || gained>budget)continue;
        if(inverse[0]>0 && inverse[1]>0 && length(add(actualA,actualB))>1e-5*std::max(1.,impulse))continue;
        // All rejection paths above leave both bodies unchanged. Jobs are stopped.
        if(inverse[0]>0)a->SetLinearVelocity(nextA);
        if(inverse[1]>0)b->SetLinearVelocity(nextB);
        it->second.releaseConsumed=true;
        out.status=JointReleaseStatus::applied;out.motion=gained;out.impulse=impulse;
        out.impulseA=actualA;out.impulseB=actualB;
        if(inverse[0]==0 || inverse[1]==0)out.supportImpulse=mul(add(actualA,actualB),-1);
        out.kineticBefore=before;out.kineticAfter=kinetic(*a,a->GetLinearVelocity())+kinetic(*b,b->GetLinearVelocity());
        return out;
    }
    out.status=JointReleaseStatus::numerical;return out;
}

void JoltAccess::removeJoint(Handle h) {
    auto i = impl_->joints.find(h);
    if (i != impl_->joints.end()) {
        impl_->world.RemoveConstraint(i->second.solverConstraint);
        impl_->joints.erase(i);
    }
}
std::vector<QueryHit> JoltAccess::query(const Query &q) const {
    struct Filter : JPH::BodyFilter {
        const Impl &i;
        const Query &q;
        Filter(const Impl &v, const Query &r) : i(v), q(r) {}
        bool ShouldCollide(const JPH::BodyID &b) const override {
            const auto id = i.id(b);
            if (id && id == q.ignore)
                return false;
            auto o = i.options.find(id);
            return ((o == i.options.end() ? 1 : o->second.category) & q.mask) != 0;
        }
    } filter(*impl_, q);
    std::vector<QueryHit> hits;
    const auto direction = vec(mul(normalized(q.direction), q.distance));
    auto &n = impl_->world.GetNarrowPhaseQuery();
    if (q.kind == "ray") {
        JPH::RayCastResult r;
        if (n.CastRay(JPH::RRayCast(rvec(q.origin), direction), r, {}, {}, filter)) {
            auto p = add(q.origin, mul(normalized(q.direction), q.distance * r.mFraction));
            JPH::BodyLockRead lock(impl_->world.GetBodyLockInterface(), r.mBodyID);
            Position normal;
            if (lock.Succeeded())
                normal = pos(lock.GetBody().GetWorldSpaceSurfaceNormal(r.mSubShapeID2, rvec(p)));
            hits.push_back({impl_->id(r.mBodyID), p, normal, q.distance * r.mFraction});
        }
    } else {
        auto sh = shape(q.shape);
        auto transform = JPH::RMat44::sRotationTranslation(quat(q.rotation), rvec(q.origin));
        if (q.kind == "cast") {
            JPH::AllHitCollisionCollector<JPH::CastShapeCollector> collector;
            JPH::ShapeCastSettings settings;
            n.CastShape(
                JPH::RShapeCast::sFromWorldTransform(sh, JPH::Vec3::sReplicate(1), transform, direction),
                settings, JPH::RVec3::sZero(), collector, {}, {}, filter);
            for (const auto &r : collector.mHits)
                if (hits.size() < 64)
                    hits.push_back({impl_->id(r.mBodyID2), pos(r.mContactPointOn2),
                                    pos(-r.mPenetrationAxis.NormalizedOr(JPH::Vec3::sAxisY())),
                                    q.distance * r.mFraction});
        } else {
            JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
            JPH::CollideShapeSettings settings;
            n.CollideShape(sh, JPH::Vec3::sReplicate(1), transform, settings, JPH::RVec3::sZero(), collector,
                           {}, {}, filter);
            for (const auto &r : collector.mHits)
                if (hits.size() < 64)
                    hits.push_back({impl_->id(r.mBodyID2), pos(r.mContactPointOn2),
                                    pos(-r.mPenetrationAxis.NormalizedOr(JPH::Vec3::sAxisY())), 0});
        }
    }
    std::sort(hits.begin(), hits.end(), [](const auto &a, const auto &b) { return a.distance < b.distance; });
    return hits;
}
} // namespace nc::physics
