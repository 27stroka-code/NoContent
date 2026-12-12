#pragma once
#include "Types.h"
#include <Jolt/Jolt.h>
#include <Jolt/Physics/Body/BodyID.h>
namespace JPH {
class PhysicsSystem;
}
namespace nc::physics {
// The same server adapter is used with Doriax's Jolt world and a headless world.
class JoltAccess final : public Backend {
  public:
    explicit JoltAccess(JPH::PhysicsSystem &, bool auditConstraints = true);
    ~JoltAccess();
    void track(EntityId, JPH::BodyID);
    void untrack(EntityId);
    JPH::BodyID body(EntityId) const;
    bool force(EntityId, const Force &) override;
    bool configure(EntityId, const BodyOptions &) override;
    BodyInfo info(EntityId, std::optional<double>) const override;
    std::vector<ContactSample> interactions() override;
    bool joint(Handle, const JointDesc &) override;
    bool motor(Handle, double, double, bool) override;
    JointState jointState(Handle, double) const override;
    std::optional<FlexureFrame> flexureFrame(Handle) const override;
    bool advanceFlexure(Handle, Position) override;
    void removeJoint(Handle) override;
    JointRelease releaseJointEnergy(Handle, double budget) override;
    std::vector<QueryHit> query(const Query &) const override;
    Position gravity() const override;
    void beforeStep(double) override;
    void captureContacts(bool) override;
    bool supportsContactPolicy() const override { return true; }
    void setContactPolicy(ContactPolicy) override;
    SlideContactBatch takeSlidingContacts() override;
    bool separateContacts(const std::vector<EntityId> &) override;
    void restoreContacts(EntityId) override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace nc::physics
