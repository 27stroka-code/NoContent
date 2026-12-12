#pragma once
#include "Shape.h"
#include "client/PlayerPresentation.h"
#include <array>
#include <memory>

namespace nc {
// Presentation only: four rigid meshes, with each local origin at the same joint.
// It owns no controller, physics body, input binding or mod-specific behaviour.
class PlayerAvatar {
public:
    enum Part { head, torso, leftArm, rightArm, partCount };
    static constexpr float armRestSplay = .4188790205f; // 24 degrees, about the shared tip.
    static constexpr float fallRaiseTime = 1.2f;
    static constexpr float fallReturnTime = .25f;
    static constexpr float fallLiftFraction = 1.f / 3.f;
    struct Definition { doriax::Vector3 base; float width, depth; };
    static const std::array<Definition, partCount> definition;
    explicit PlayerAvatar(doriax::Scene& scene);
    void advanceMotion(float dt, bool grounded, float verticalSpeed);
    void resetMotion() { fallProgress_ = 0; }
    float fallProgress() const { return fallProgress_; }
    void setPose(const AvatarPose& pose) { overridePose_=pose; }
    // eye is the neutral (level head) eye. Pitch rotates the head and returns
    // its actual centre on a 15 cm arc around the joint, leaving the body fixed.
    doriax::Vector3 pose(doriax::Vector3 eye, float feetY, float yaw, float pitch,
                        float phase, float movement, float sprint,
                        bool leftVisible, bool rightVisible, bool visible = true);
    doriax::Shape& part(Part index) { return *parts_[index]; }
    const doriax::Shape& part(Part index) const { return *parts_[index]; }
private:
    float fallProgress_ = 0;
    AvatarPose overridePose_;
    std::array<std::unique_ptr<doriax::Shape>, partCount> parts_;
};
}
