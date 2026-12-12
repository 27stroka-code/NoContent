#pragma once
#include <Jolt/Jolt.h>
#include <Jolt/Physics/Body/MotionProperties.h>
#include <Jolt/Physics/Constraints/TwoBodyConstraint.h>
#include <algorithm>
#include <cmath>
namespace nc::physics {
struct ConstraintWorkSample {
    double warmWork=0, velocityWork=0, positionKineticWork=0;
    unsigned warmCalls=0, velocityCalls=0, positionCalls=0;
    bool finite=true, limited=false;
    bool available() const {return finite && (warmCalls+velocityCalls)>0;}
};
// No replacement solver: every operation delegates exactly once. Jolt's island
// scheduler excludes concurrent constraints on the same bodies. Read/reset only
// on the authority thread after jobs stop. Bounded sums, no iteration log/allocations.
class AuditedConstraint final : public JPH::TwoBodyConstraint {
    JPH::Ref<JPH::TwoBodyConstraint> inner_;
    ConstraintWorkSample sample_;
    static double kinetic(const JPH::Body &body) {
        if(!body.IsDynamic())return 0;
        const auto *mp=body.GetMotionProperties();
        if(mp->GetInverseMass()<=0)return 0;
        const auto axes=body.GetRotation()*mp->GetInertiaRotation();
        const auto w=axes.Conjugated()*body.GetAngularVelocity();
        const auto diagonal=mp->GetInverseInertiaDiagonal();
        double value=.5*double(body.GetLinearVelocity().LengthSq())/mp->GetInverseMass();
        for(int i=0;i<3;++i)if(diagonal[i]>0)value+=.5*double(w[i])*w[i]/diagonal[i];
        return value;
    }
    double energy() {
        for(const auto *body:{mBody1,mBody2})if(body->IsDynamic()) {
            const auto *mp=body->GetMotionProperties();
            sample_.limited |= body->GetLinearVelocity().Length()>=mp->GetMaxLinearVelocity()*.9999f ||
                body->GetAngularVelocity().Length()>=mp->GetMaxAngularVelocity()*.9999f;
        }
        return kinetic(*mBody1)+kinetic(*mBody2);
    }
    void record(double before,double &channel) {
        const double after=energy();
        if(!std::isfinite(before)||!std::isfinite(after)){sample_.finite=false;return;}
        channel+=after-before;
        sample_.finite &= std::isfinite(channel);
    }
public:
    JPH_OVERRIDE_NEW_DELETE
    explicit AuditedConstraint(JPH::Ref<JPH::TwoBodyConstraint> inner)
        :JPH::TwoBodyConstraint(*inner->GetBody1(),*inner->GetBody2(),
            static_cast<const JPH::TwoBodyConstraintSettings &>(*inner->GetConstraintSettings().GetPtr())),inner_(inner) {}
    JPH::EConstraintSubType GetSubType() const override {return JPH::EConstraintSubType::User1;}
    bool IsActive() const override {return GetEnabled() && inner_->IsActive();}
    void resetWork(){sample_={};}
    ConstraintWorkSample work() const{return sample_;}
    void NotifyShapeChanged(const JPH::BodyID &id,JPH::Vec3Arg delta) override {inner_->NotifyShapeChanged(id,delta);}
    void ResetWarmStart() override {inner_->ResetWarmStart();}
    void SetupVelocityConstraint(float dt) override {inner_->SetupVelocityConstraint(dt);}
    void WarmStartVelocityConstraint(float ratio) override {
        const double before=energy();inner_->WarmStartVelocityConstraint(ratio);
        ++sample_.warmCalls;record(before,sample_.warmWork);
    }
    bool SolveVelocityConstraint(float dt) override {
        const double before=energy();const bool changed=inner_->SolveVelocityConstraint(dt);
        ++sample_.velocityCalls;record(before,sample_.velocityWork);return changed;
    }
    bool SolvePositionConstraint(float dt,float baumgarte) override {
        const double before=energy();const bool changed=inner_->SolvePositionConstraint(dt,baumgarte);
        ++sample_.positionCalls;record(before,sample_.positionKineticWork);return changed;
    }
    JPH::Mat44 GetConstraintToBody1Matrix() const override{return inner_->GetConstraintToBody1Matrix();}
    JPH::Mat44 GetConstraintToBody2Matrix() const override{return inner_->GetConstraintToBody2Matrix();}
    void SaveState(JPH::StateRecorder &stream) const override {JPH::Constraint::SaveState(stream);inner_->SaveState(stream);}
    void RestoreState(JPH::StateRecorder &stream) override {JPH::Constraint::RestoreState(stream);inner_->RestoreState(stream);resetWork();}
    JPH::Ref<JPH::ConstraintSettings> GetConstraintSettings() const override {return inner_->GetConstraintSettings();}
#ifdef JPH_DEBUG_RENDERER
    void DrawConstraint(JPH::DebugRenderer *renderer) const override {inner_->DrawConstraint(renderer);}
    void DrawConstraintLimits(JPH::DebugRenderer *renderer) const override {inner_->DrawConstraintLimits(renderer);}
    void DrawConstraintReferenceFrame(JPH::DebugRenderer *renderer) const override {inner_->DrawConstraintReferenceFrame(renderer);}
#endif
};
} // namespace nc::physics
