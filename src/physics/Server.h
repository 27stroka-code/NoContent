#pragma once
#include "ModelRegistry.h"
#include "SheetCut.h"
namespace nc {
class World;
}
namespace nc::physics {
struct Result {
    Handle handle = 0;
    const char *error = nullptr;
    explicit operator bool() const { return !error; }
};
struct JointFatigue {
    double damage = 0, peak = 0;
    // Sign of the pending excursion: positive tension, negative compression.
    int direction = 0;
    double sample(double signedUtilization, double cyclesAtLimit);
    bool valid() const;
};
struct JointInstance {
    Handle handle = 0;
    std::string owner;
    JointDesc description;
    JointState state;
    JointFatigue fatigue;
};
struct Inspection {
    EntityId entity = 0;
    std::uint64_t tick = 0;
    std::string owner, prefab, material;
    bool sleeping = false;
    std::optional<BodySample> body;
    std::vector<PhysicsModelInstance> models;
    std::vector<JointInstance> joints;
    std::vector<InteractionResult> events;
};
struct ThermalBody {
    double kelvin = 293.15, specificHeat = 500;
    double softenStart = 0, softenEnd = 0, minimumStrength = 1;
    bool valid() const {
        return kelvin >= 0 && kelvin <= 5000 && specificHeat >= 1 && specificHeat <= 1e5 &&
            minimumStrength >= .01 && minimumStrength <= 1 &&
            ((softenStart == 0 && softenEnd == 0 && minimumStrength == 1) ||
             (softenStart > 0 && softenEnd > softenStart && softenEnd <= 5000));
    }
    double strengthFactor() const {
        if (softenEnd <= softenStart) return 1;
        return 1 - (1 - minimumStrength) * std::clamp((kelvin - softenStart) / (softenEnd - softenStart), 0., 1.);
    }
};
struct CircuitBranch {
    double resistance = 1, emf = 0;
    EntityId heatBody = 0;
    bool enabled = true, requiresJoint = false;
    bool valid() const {
        return resistance >= .01 && resistance <= 1e6 && emf >= -1000 && emf <= 1000 && heatBody >= 0;
    }
};
struct CircuitSample {
    double current = 0, voltage = 0, power = 0, heat = 0;
    bool closed = false;
};
struct Save {
    unsigned version = 0;
    std::vector<PhysicsModelInstance> models;
    std::vector<JointInstance> joints;
    std::map<EntityId, double> debris;
    struct ContactRelease {
        std::vector<EntityId> members, pending;
        Position origin, normal;
        double halfDepth = 0, remaining = 1;
    };
    std::vector<ContactRelease> contactReleases;
    std::map<EntityId, ThermalBody> thermalBodies;
    std::map<BodyPair, double> thermalLinks;
    std::map<EntityId, FluidVolume> fluidVolumes;
    std::map<BodyPair, CircuitBranch> circuit;
    std::map<EntityId, sheet::Session> sheetCuts;
    std::vector<sheet::Deferred> deferredSheets;
};
struct ReplicaBody {
    EntityId id = 0;
    Position position, velocity, angularVelocity;
    std::array<double, 4> rotation{1, 0, 0, 0};
    std::string material;
    bool sleeping = false;
    std::vector<double> damage;
    std::string prefab;
};
struct ReplicationFrame {
    std::uint64_t tick = 0;
    double time = 0;
    std::vector<ReplicaBody> bodies;
    std::vector<InteractionResult> events;
    Position origin;
};
class Server {
  public:
    explicit Server(World &world) : world_(world) {}
    PhysicsModelRegistry &registry() { return registry_; }
    const PhysicsModelRegistry &registry() const { return registry_; }
    void attach(Backend *);
    void beforeStep(double);
    void afterStep();
    Result addModel(const std::string &owner, EntityId, const PhysicsModelId &,
                    const PhysicsModelParameters &);
    const char *updateModel(const std::string &owner, Handle, const PhysicsModelParameters &);
    const char *removeModel(const std::string &owner, Handle);
    std::optional<PhysicsModelInstance> getModel(const std::string &owner, Handle) const;
    std::vector<PhysicsModelInstance> models(const std::string &owner) const;
    Result createJoint(const std::string &owner, const JointDesc &);
    const char *removeJoint(const std::string &owner, Handle);
    const char *motor(const std::string &owner, Handle, double speed, double maxForce, bool enabled);
    std::optional<JointInstance> getJoint(const std::string &owner, Handle) const;
    std::vector<JointInstance> joints(const std::string &owner) const;
    const char *apply(const std::string &owner, EntityId, const Force &);
    std::optional<BodySample> body(EntityId, const std::string &owner = {}) const;
    std::vector<QueryHit> query(const Query &) const;
    const char *setContactRule(const std::string &owner, std::string materialA, std::string materialB,
                               std::optional<ContactCoefficients>);
    const char *observeSliding(const std::string &owner, EntityId, bool enabled);
    const char *setThermal(const std::string &owner, EntityId, const ThermalBody *);
    std::optional<ThermalBody> thermal(const std::string &owner, EntityId) const;
    const char *linkHeat(const std::string &owner, EntityId, EntityId, double wattsPerKelvin);
    const char *addHeat(const std::string &owner, EntityId, double joules);
    const char *setFluid(const std::string &owner, EntityId, const FluidVolume *);
    std::optional<FluidSample> fluid(const std::string &owner, EntityId) const;
    const char *setCircuit(const std::string &owner, EntityId, EntityId, const CircuitBranch *);
    std::optional<CircuitSample> circuit(const std::string &owner, EntityId, EntityId) const;
    const char *setSheet(const std::string &owner, EntityId);
    const char *beginSheetCut(const std::string &owner, EntityId, sheet::Drive, sheet::Pose);
    const char *sampleSheetCut(const std::string &owner, EntityId, sheet::Pose, bool finish);
    const char *queueSheetFinish(const std::string &owner, EntityId);
    const sheet::Session *sheetCut(const std::string &owner, EntityId) const;
    void removeBody(EntityId);
    void cleanup(const std::string &owner);
    std::vector<InteractionResult> events(const std::string &owner, std::uint64_t after) const;
    ReplicationFrame snapshot(const std::string &owner = {}) const;
    Inspection inspect(EntityId) const; // Host-only cross-owner read. Lua requires physics_debug.
    Save save() const;
    void restore(Save);
    void suspend();
    void shiftOrigin(Position);
    Position origin() const { return origin_; }
    std::uint64_t tick() const { return tick_; }
    std::size_t dropped() const { return dropped_; }
    bool available() const { return backend_ != nullptr; }

  private:
    Result createJointImpl(const std::string &owner, const JointDesc &, bool restoring);
    void publish(const std::string &owner, InteractionResult);
    PhysicsInteractionContext context(const BodySample &, double level = 0, bool submerged = false) const;
    void fracture(Handle, unsigned, bool partial = false);
    void fracturePrepared(Handle, unsigned, bool);
    void rejectFractureBudget(Handle, bool partial, unsigned requested, unsigned available);
    void updateContactReleases(double);
    void configureContacts();
    void exchangeHeat(double dt);
    void solveCircuits(double dt);
    void removeCircuitBody(EntityId id);
    std::map<BodyPair, CircuitBranch> circuit_;
    std::map<BodyPair, CircuitSample> circuitSamples_;
    void updateSheetCuts();
    void finishSheetCut(EntityId, sheet::Session &);
    void activateDeferredSheets();
    std::map<EntityId, sheet::Session> sheetCuts_;
    struct SheetSample { sheet::Pose pose; bool finish; };
    std::map<EntityId, SheetSample> sheetSamples_;
    std::vector<sheet::Deferred> deferredSheets_;
    void updateFluidVolumes(double dt);
    void removeFluid(EntityId id);
    std::map<EntityId, FluidVolume> fluidVolumes_;
    std::map<EntityId, FluidSample> fluidSamples_;
    void wakeThermalJoints(EntityId id);
    void removeThermal(EntityId id);
    double thermalStrength(EntityId id) const;
    std::map<EntityId, ThermalBody> thermalBodies_;
    std::map<BodyPair, double> thermalLinks_;
    struct SlideState {
        SlideContact sample;
        std::string owner, material, otherMaterial;
        double start = 0, lastSeen = 0, nextUpdate = 0;
        bool active = false;
    };
    void updateSlidingContacts(SlideContactBatch);
    void publishSlide(const SlideState &, const char *kind);
    void endSlidesFor(EntityId id, bool includePartner);
    struct ContactRule {
        std::string owner;
        ContactCoefficients coefficients;
    };
    std::map<std::pair<std::string, std::string>, ContactRule> contactRules_;
    std::set<EntityId> slideObservers_;
    std::map<BodyPair, SlideState> slides_;
    World &world_;
    PhysicsModelRegistry registry_;
    Backend *backend_ = nullptr;
    std::map<Handle, PhysicsModelInstance> models_;
    std::map<Handle, JointInstance> joints_;
    std::vector<std::pair<std::string, InteractionResult>> events_;
    std::vector<std::pair<EntityId, Force>> commands_;
    std::map<std::string, unsigned> commandCounts_;
    std::map<EntityId, double> debris_;
    std::vector<Save::ContactRelease> contactReleases_;
    std::shared_ptr<ImpactEnergyLedger> fractureEnergy_; // Only alive during synchronous fracture commit.
    std::optional<Save> pendingSave_;
    std::uint64_t tick_ = 0, sequence_ = 0;
    Handle next_ = 1;
    double time_ = 0, dt_ = 1. / 60;
    bool pending_ = false;
    std::size_t dropped_ = 0;
    Position origin_;
};
// Passive client: accepts only monotonic authority frames; never executes a model.
class Replica {
  public:
    bool accept(ReplicationFrame frame) {
        if (frame.tick <= current_.tick)
            return false;
        previous_ = std::move(current_);
        current_ = std::move(frame);
        return true;
    }
    std::optional<ReplicaBody> interpolate(EntityId, double alpha) const;
    const ReplicationFrame &current() const { return current_; }

  private:
    ReplicationFrame previous_, current_;
};
} // namespace nc::physics
