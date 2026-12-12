#pragma once
#include "ImpactEnergyLedger.h"
#include "materials/MaterialTypes.h"
#include "server/PrefabRegistry.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <variant>
namespace nc::physics {
inline Position add(Position a, Position b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Position sub(Position a, Position b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Position mul(Position a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline double dot(Position a, Position b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline double length(Position a) { return std::sqrt(dot(a, a)); }
inline bool finiteVector(Position a, double limit = 1e12) {
    return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z) && std::abs(a.x) <= limit &&
           std::abs(a.y) <= limit && std::abs(a.z) <= limit;
}
inline Position cross(Position a, Position b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline Position normalized(Position a) {
    const auto n = length(a);
    return n > 1e-12 ? mul(a, 1 / n) : Position{};
}
inline Position rotate(std::array<double, 4> q, Position v) {
    Position u{q[1], q[2], q[3]};
    return add(v, add(mul(cross(u, v), 2 * q[0]), mul(cross(u, cross(u, v)), 2)));
}
inline Position unrotate(std::array<double, 4> q, Position v) {
    q[1] = -q[1];
    q[2] = -q[2];
    q[3] = -q[3];
    return rotate(q, v);
}
using PhysicsModelId = std::string;
using Handle = std::uint64_t;
using Parameter = std::variant<double, bool, std::string>;
using PhysicsModelParameters = std::map<std::string, Parameter>;
inline double number(const PhysicsModelParameters &p, const char *k, double fallback = 0) {
    auto i = p.find(k);
    return i == p.end() ? fallback : std::get<double>(i->second);
}
inline std::string text(const PhysicsModelParameters &p, const char *k, std::string fallback = {}) {
    auto i = p.find(k);
    return i == p.end() ? fallback : std::get<std::string>(i->second);
}
inline bool flag(const PhysicsModelParameters &p, const char *k, bool fallback = false) {
    auto i = p.find(k);
    return i == p.end() ? fallback : std::get<bool>(i->second);
}
struct ParameterSpec {
    Parameter defaultValue = 0.;
    double minimum = -1e9, maximum = 1e9;
    std::string units;
};
struct PhysicsModelDefinition {
    PhysicsModelId id;
    std::string owner = "core", description, domain, complexity = "O(1)", limitation, exclusive;
    bool supported = true;
    int order = 100;
    std::map<std::string, ParameterSpec> parameters;
};
struct BodySample {
    EntityId id = 0;
    BodyMotion motion = BodyMotion::staticBody;
    Position position, centerOfMass, velocity, angularVelocity;
    std::array<double, 4> rotation{1, 0, 0, 0};
    std::array<double, 9> inverseInertia{};
    double mass = 0, volume = 0;
    Position sampledForce, sampledTorque;
    bool forceSampleAvailable = false;
    double sampledTorqueWork = 0, energySampleDt = 0;
    bool torqueWorkAvailable = false, torqueWorkSupported = false;
    PhysicsProperties physics;
    materials::Physical material;
};
struct ContactSample {
    EntityId a = 0, b = 0;
    Position point, normal, relativeVelocity; // normal A -> B, velocity A - B at contact
    double normalImpulse = 0, tangentImpulse = 0, penetration = 0, contactArea = 0;
    unsigned points = 0;
    double patchArea = 0; // Area of the sampled manifold, separate from the damage estimator.
    Position linearA, linearB, angularA, angularB;
    std::array<double,4> rotationA{1,0,0,0}, rotationB{1,0,0,0};
    bool begin = true, estimated = true;
    Position momentumChangeA, momentumChangeB; // Aggregate solver step change; not a per-point impulse.
    std::shared_ptr<ImpactEnergyLedger> energy; // Shared by ALL contacts of this step's connected island.
};
using BodyPair = std::pair<EntityId, EntityId>;
struct ContactCoefficients {
    std::optional<double> friction, restitution;
    bool operator==(const ContactCoefficients &other) const {
        return friction == other.friction && restitution == other.restitution;
    }
};
struct ContactPolicy {
    std::map<BodyPair, ContactCoefficients> rules;
    std::set<EntityId> slideObservers;
};
struct SlideContact {
    EntityId a = 0, b = 0;
    Position point, normal;
    double speed = 0, friction = 0, restitution = 0;
    bool pairRule = false;
};
struct SlideContactBatch {
    std::vector<SlideContact> contacts;
    std::size_t dropped = 0;
};
struct InteractionResult {
    std::uint64_t sequence = 0, tick = 0;
    EntityId entity = 0, other = 0;
    Handle model = 0;
    std::string kind, source = "server";
    Position point, normal;
    std::map<std::string, double> values;
    std::string material, otherMaterial; // Empty when authority has no material ID.
};
struct ModelState {
    std::map<std::string, double> values;
    std::vector<double> zones;
};
struct PhysicsModelInstance {
    Handle handle = 0;
    EntityId entity = 0;
    std::string owner;
    PhysicsModelId model;
    PhysicsModelParameters parameters;
    ModelState state;
};
struct Force {
    Position value, point;
    bool atPoint = false, torque = false, impulse = false;
};
struct PhysicsInteractionContext {
    const BodySample &body;
    const BodySample *other = nullptr;
    const ContactSample *contact = nullptr;
    Position gravity{0, -9.81, 0};
    double dt = 1. / 60;
    std::uint64_t tick = 0;
    double submergedVolume = 0;
    Position buoyancyCenter;
    double damageEnergyShare = 0; // Authority partitions the island budget before evaluating models.
};
struct PhysicsInteractionResult {
    std::vector<Force> forces;
    std::vector<InteractionResult> events;
    bool fracture = false;
    unsigned fractureZone = 0;
    bool spall = false;
    unsigned spallZone = 0;
};
class IPhysicsModel {
  public:
    virtual ~IPhysicsModel() = default;
    virtual const PhysicsModelDefinition &definition() const = 0;
    virtual const char *initialize(const PhysicsInteractionContext &, const PhysicsModelParameters &,
                                   ModelState &) const {
        return nullptr;
    }
    virtual PhysicsInteractionResult evaluate(const PhysicsInteractionContext &,
                                              const PhysicsModelParameters &, ModelState &) const = 0;
    virtual ModelState serialize(const ModelState &state) const { return state; }
    virtual bool restore(const ModelState &saved, ModelState &state) const {
        state = saved;
        return true;
    }
    virtual void removed(ModelState &) const {}
};
struct BodyOptions {
    double gravity = 1, linearDamping = .05, angularDamping = .05, maxLinearSpeed = 500,
           maxAngularSpeed = 100, mass = 0;
    bool ccd = true, sleeping = true;
    unsigned category = 1, mask = 65535, allowedDofs = 63, velocityIterations = 0, positionIterations = 0;
};
struct FluidVolume {
    Position minimum, maximum, flow; // World-aligned offsets from the volume entity.
    double density = 1000, drag = 4, temperature = 293.15, cooling = 0;
    bool valid() const {
        const auto size = sub(maximum, minimum);
        return validPosition(minimum) && validPosition(maximum) && size.x >= .01 && size.y >= .01 && size.z >= .01 &&
            finiteVector(flow, 100) && density >= .001 && density <= 20000 &&
            drag >= 0 && drag <= 120 && temperature >= 0 && temperature <= 5000 && cooling >= 0 && cooling <= 120;
    }
};
struct FluidSample {
    EntityId volume = 0;
    double fraction = 0;
    Position center;
};
struct BodyInfo {
    Position centerOfMass;
    std::array<double, 9> inverseInertia{};
    double submergedVolume = 0, totalVolume = 0;
    Position buoyancyCenter;
    Position boundsMin, boundsMax;
    double gravityFactor = 1;
    Position sampledForce, sampledTorque;
    bool forceSampleAvailable = false;
    double sampledTorqueWork = 0, energySampleDt = 0;
    bool torqueWorkAvailable = false, torqueWorkSupported = false;
};
struct StructuralSection {
    std::string material;
    double area = 0, fatigueCyclesAtLimit = 0;
    bool valid() const {
        return materials::validId(material) && std::isfinite(area) && area >= 1e-10 && area <= 1e4 &&
            (fatigueCyclesAtLimit == 0 || (fatigueCyclesAtLimit >= 1 && fatigueCyclesAtLimit <= 1e9));
    }
};
struct FlexureSection {
    std::string material;
    double radius = 0, plasticRate = 0, plasticLimit = 0;
    bool valid() const {
        return materials::validId(material) && radius >= .0001 && radius <= 10 &&
            plasticRate >= 0 && plasticRate <= .5 && plasticLimit >= 0 && plasticLimit <= .75 &&
            ((plasticRate > 0) == (plasticLimit > 0));
    }
};
struct FlexureFrame {
    Position anchorA, anchorB, axis{1, 0, 0};
    std::array<double, 4> inverseRest{1, 0, 0, 0};
    double plasticTravel = 0;
    bool valid(double limit) const {
        double norm = 0;
        for (double value : inverseRest)
            norm += value * value;
        return validPosition(anchorA) && validPosition(anchorB) && std::abs(length(axis) - 1) < 1e-4 &&
            std::abs(norm - 1) < 1e-4 && plasticTravel >= 0 && plasticTravel <= limit + 1e-9;
    }
};
struct JointDesc {
    std::string kind = "fixed";
    EntityId a = 0, b = 0;
    Position anchorA, anchorB, axis{0, 1, 0};
    bool automatic = true;
    double minimum = -1, maximum = -1, frequency = 0, damping = .5, motorSpeed = 0, motorForce = 1000,
           breakForce = 0, breakTorque = 0, breakMotionFraction = 0;
    bool motor = false;
    std::optional<StructuralSection> structural;
    std::optional<FlexureSection> flexure;
    std::optional<FlexureFrame> flexureFrame; // Stored COM-local anchors and relative rest orientation on restore.
};
enum class JointLossStatus { notSampled, closedAxial, unsupportedJoint, rangedLimit, offsetAnchor,
    externalInput, nonAxialMotion, inactiveBody, sharedConstraint, contact, changingGeometry, solverMismatch };
inline const char *jointLossStatusName(JointLossStatus s) {
    switch(s) {
    case JointLossStatus::closedAxial:return "closed_axial";
    case JointLossStatus::unsupportedJoint:return "unsupported_joint";
    case JointLossStatus::rangedLimit:return "ranged_limit";
    case JointLossStatus::offsetAnchor:return "offset_anchor";
    case JointLossStatus::externalInput:return "external_input_or_body_damping";
    case JointLossStatus::nonAxialMotion:return "non_axial_motion";
    case JointLossStatus::inactiveBody:return "inactive_body";
    case JointLossStatus::sharedConstraint:return "shared_constraint";
    case JointLossStatus::contact:return "contact";
    case JointLossStatus::changingGeometry:return "changing_geometry";
    case JointLossStatus::solverMismatch:return "solver_mismatch";
    default:return "not_sampled";
    }
}
enum class JointContactStatus { notContact, midpointEstimate, unsupportedGeometry, mixedContacts, nonStaticPartner, unknownPartner, numericalMismatch };
inline const char *jointContactStatusName(JointContactStatus s) {
    switch(s) {
    case JointContactStatus::midpointEstimate:return "midpoint_estimate";
    case JointContactStatus::unsupportedGeometry:return "unsupported_geometry_or_input";
    case JointContactStatus::mixedContacts:return "multiple_partners_or_normals";
    case JointContactStatus::nonStaticPartner:return "non_static_partner";
    case JointContactStatus::unknownPartner:return "unregistered_partner";
    case JointContactStatus::numericalMismatch:return "numerical_mismatch";
    default:return "not_contact";
    }
}
// Per-step diagnostic estimates, not additional spendable fracture energy.
struct JointEnergyState {
    bool available = false;
    double potentialBefore = 0, potentialAfter = 0, stiffness = 0;
    double motorWork = 0, dampingLoss = 0, supportWork = 0;
    bool supportWorkAvailable = false;
    JointLossStatus lossStatus = JointLossStatus::notSampled;
    double numericalLoss = 0, balanceResidual = 0;
    JointContactStatus contactStatus = JointContactStatus::notContact;
    EntityId contactPartner = 0;
    double springImpulse = 0, netContactImpulse = 0, springKineticWork = 0, contactKineticWork = 0;
    double springChannelBalance = 0, mechanicalLoss = 0, partitionResidual = 0, contactPositionResidual = 0;
    bool solverWorkAvailable = false, solverWorkLimited = false, contactRemainderAvailable = false;
    double solverWarmWork = 0, solverVelocityWork = 0, solverPositionKineticWork = 0;
    unsigned solverWarmCalls = 0, solverVelocityCalls = 0, solverPositionCalls = 0;
    double contactRemainderWork = 0, tracedSpringChannelBalance = 0;
};
// Instantaneous threshold-removal diagnostic, separate from the preceding solver step.
// Retired potential has no calibrated material sink and is not spendable damage.
enum class JointReleaseStatus { disabled, applied, unsupported, sharedConstraint, contact, speedLimit, numerical, noBudget, opposedMotion };
inline const char *jointReleaseStatusName(JointReleaseStatus s) {
    switch(s) {
    case JointReleaseStatus::applied:return "applied";
    case JointReleaseStatus::unsupported:return "unsupported_geometry_or_body";
    case JointReleaseStatus::sharedConstraint:return "shared_constraint";
    case JointReleaseStatus::contact:return "contact";
    case JointReleaseStatus::speedLimit:return "speed_limit";
    case JointReleaseStatus::numerical:return "unrepresentable_budget";
    case JointReleaseStatus::noBudget:return "no_budget";
    case JointReleaseStatus::opposedMotion:return "opposed_motion";
    default:return "disabled";
    }
}
struct JointRelease {
    JointReleaseStatus status = JointReleaseStatus::disabled;
    double requested = 0, motion = 0, impulse = 0, kineticBefore = 0, kineticAfter = 0;
    Position impulseA, impulseB, supportImpulse;
};
struct JointBreakEnergy {
    bool recorded = false, available = false;
    std::uint64_t tick = 0;
    double retiredPotential = 0, unresolvedLoss = 0;
    JointRelease release;
};
struct StructuralLoad {
    double stress = 0;
    std::optional<double> strength;
};
struct FlexureLoad {
    double bendingMoment = 0, twistMoment = 0;
    double bendingStress = 0, shearStress = 0, equivalentStress = 0;
    std::optional<double> yieldStrength;
};
struct JointState {
    bool exists = false, broken = false;
    double force = 0, torque = 0, coordinate = 0;
    JointEnergyState energy;
    JointBreakEnergy breakEnergy;
    std::optional<double> axialForce; // Positive in tension, negative in compression.
    std::optional<StructuralLoad> structural;
    std::optional<Position> jointMoment; // Applied moment in body A's local frame.
    std::optional<FlexureLoad> flexure;
    double plasticTravel = 0;
    bool yielding = false;
};
struct Query {
    std::string kind = "ray";
    ColliderPart shape;
    Position origin, direction{0, 0, -1};
    double distance = 10;
    std::array<double, 4> rotation{1, 0, 0, 0};
    EntityId ignore = 0;
    unsigned mask = 65535;
};
struct QueryHit {
    EntityId entity = 0;
    Position point, normal;
    double distance = 0;
};
class Backend {
  public:
    virtual ~Backend() = default;
    virtual bool force(EntityId, const Force &) = 0;
    virtual bool configure(EntityId, const BodyOptions &) = 0;
    virtual BodyInfo info(EntityId, std::optional<double> waterLevel = {}) const = 0;
    virtual std::vector<ContactSample> interactions() = 0;
    virtual bool joint(Handle, const JointDesc &) = 0;
    virtual bool motor(Handle, double, double, bool) = 0;
    virtual JointState jointState(Handle, double) const = 0;
    virtual std::optional<FlexureFrame> flexureFrame(Handle) const { return {}; }
    virtual bool advanceFlexure(Handle, Position) { return false; }
    virtual void removeJoint(Handle) = 0;
    // Host-only post-solve transaction. Implementations must reject without mutation.
    virtual JointRelease releaseJointEnergy(Handle, double budget) {
        JointRelease result; result.status=JointReleaseStatus::unsupported;result.requested=budget;return result;
    }
    virtual std::vector<QueryHit> query(const Query &) const = 0;
    virtual Position gravity() const = 0;
    virtual void beforeStep(double) = 0;
    virtual void captureContacts(bool) {}
    virtual bool supportsContactPolicy() const { return false; }
    virtual void setContactPolicy(ContactPolicy) {}
    virtual SlideContactBatch takeSlidingContacts() { return {}; }
    // Temporarily separate members of one newly fractured solid. World contacts
    // remain enabled. The authority restores each member after it clears the slab.
    virtual bool separateContacts(const std::vector<EntityId> &) { return false; }
    virtual void restoreContacts(EntityId) {}
};
} // namespace nc::physics
