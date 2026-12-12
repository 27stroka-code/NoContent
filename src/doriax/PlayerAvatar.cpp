#include "PlayerAvatar.h"
#include "component/MeshComponent.h"
#include "subsystem/MeshSystem.h"
#include "Scene.h"
#include "server/WorldMetrics.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace nc {
using namespace doriax;
const std::array<PlayerAvatar::Definition, PlayerAvatar::partCount> PlayerAvatar::definition{{
    {{0, .30f, 0}, .42f, .34f},
    {{0, -.54f, 0}, .36f, .28f},
    // Build straight pyramids, then splay them at their tips. This keeps each
    // base perpendicular to its arm rather than cutting the bases horizontally.
    // The LOWEST base corner, not its centre, is 70 cm below the joint at rest.
    {{0, -(.70f-.12f*std::sin(armRestSplay))/std::cos(armRestSplay), 0}, .24f, .28f * (2.f / 3.f)},
    {{0, -(.70f-.12f*std::sin(armRestSplay))/std::cos(armRestSplay), 0}, .24f, .28f * (2.f / 3.f)}
}};
namespace {
Quaternion rotate(float radians, Vector3 axis) {
    const auto s = std::sin(radians * .5f);
    return {std::cos(radians * .5f), axis.x * s, axis.y * s, axis.z * s};
}
Quaternion poseRotation(Position degrees,float weight) {
    constexpr float rad=.01745329252f;
    return rotate(float(degrees.z)*rad*weight,{0,0,1})*
        rotate(float(degrees.y)*rad*weight,{0,1,0})*rotate(float(degrees.x)*rad*weight,{1,0,0});
}
std::array<Vector3, 5> vertices(const PlayerAvatar::Definition& d) {
    const float x=d.width*.5f, z=d.depth*.5f;
    return {{Vector3::ZERO, d.base+Vector3(-x,0,-z), d.base+Vector3(x,0,-z),
             d.base+Vector3(x,0,z), d.base+Vector3(-x,0,z)}};
}
float lowestPoint(const PlayerAvatar::Definition& part, const Quaternion& rotation) {
    float lowest=0;
    for(const auto& vertex:vertices(part))lowest=std::min(lowest,(rotation*vertex).y);
    return lowest;
}
void pyramid(Shape& shape, const PlayerAvatar::Definition& definition) {
    // Use the established Shape layout/material path; no new renderer primitive.
    shape.createBox(.01f,.01f,.01f);
    auto& m=shape.getComponent<MeshComponent>();
    m.buffer.clearAll(); m.indices.clear(); m.submeshes[0].attributes.clear();
    m.buffer.addAttribute(AttributeType::POSITION,3);
    m.buffer.addAttribute(AttributeType::NORMAL,3);
    m.buffer.addAttribute(AttributeType::TEXCOORD1,2);
    m.buffer.addAttribute(AttributeType::COLOR,4);
    const auto v=vertices(definition);
    const auto inside=definition.base*.8f;
    const unsigned faces[6][3]={{0,1,2},{0,2,3},{0,3,4},{0,4,1},{1,3,2},{1,4,3}};
    for(const auto& f:faces) {
        auto a=v[f[0]], b=v[f[1]], c=v[f[2]];
        auto normal=(b-a).crossProduct(c-a);
        if(normal.dotProduct((a+b+c)/3.f-inside)<0) { std::swap(b,c); normal=-normal; }
        normal.normalize();
        for(auto position:{a,b,c}) {
            m.buffer.addVector3(AttributeType::POSITION,position);
            m.buffer.addVector3(AttributeType::NORMAL,normal);
            m.buffer.addVector2(AttributeType::TEXCOORD1,{0,0});
            m.buffer.addVector4(AttributeType::COLOR,{1,1,1,1});
        }
    }
    m.vertexCount=m.submeshes[0].vertexCount=18;
    m.needUpdateBuffer=m.needUpdateAABB=true;
    shape.setFaceCulling(true); // Camera inside the head sees no interior faces.
    shape.setCastShadows(true); shape.setReceiveShadows(true); shape.setReceiveLights(true);
    auto material=shape.getMaterial(); material.metallicFactor=.04f; material.roughnessFactor=.82f;
    shape.setMaterial(material);
}
}
PlayerAvatar::PlayerAvatar(Scene& scene) {
    for(unsigned i=0;i<partCount;++i) {
        parts_[i]=std::make_unique<Shape>(&scene);
        pyramid(*parts_[i],definition[i]);
        // createBox's old 1 cm bounds are not recomputed by needUpdateAABB:
        // that flag transforms existing LOCAL bounds into world space. Refresh
        // the local geometry bounds too, or a camera beside the shared tip
        // incorrectly culls the whole torso/arm against the near plane.
        scene.getSystem<MeshSystem>()->calculateMeshAABB(parts_[i]->getComponent<MeshComponent>());
        parts_[i]->setColor(i==head?.68f:.59f,i==head?.70f:.63f,i==head?.69f:.64f);
    }
}
void PlayerAvatar::advanceMotion(float dt,bool grounded,float verticalSpeed) {
    if(!std::isfinite(dt)||dt<=0)return;
    // Only descent counts. Ground contact and ascent smoothly recover the pose;
    // mouse-look can call pose() repeatedly without advancing this timer.
    if(!grounded&&verticalSpeed<-.1f)
        fallProgress_=std::min(1.f,fallProgress_+dt/fallRaiseTime);
    else
        fallProgress_=std::max(0.f,fallProgress_-dt/fallReturnTime);
}
Vector3 PlayerAvatar::pose(Vector3 eye,float feetY,float yaw,float pitch,float phase,float movement,
                          float sprint,bool leftVisible,bool rightVisible,bool visible) {
    movement=std::clamp(movement,0.f,1.f); sprint=std::clamp(sprint,0.f,1.f);
    // Local +X is the player's right, -Z forward.
    const Vector3 right(-std::cos(yaw),0,std::sin(yaw)), up(0,1,0);
    const Vector3 back(-std::sin(yaw),0,-std::cos(yaw));
    const float swing=std::sin(phase), radians=.01745329252f;
    const auto lookBasis=Quaternion(right,up,back);
    const float bodyTurn=overridePose_.bodyYaw
        ? std::remainder(float(*overridePose_.bodyYaw)*radians-yaw,6.283185307f)*float(overridePose_.weight)
        : 0.f;
    const auto heading=lookBasis*rotate(bodyTurn,{0,1,0});
    const auto root=heading*poseRotation(overridePose_.root,float(overridePose_.weight));
    const auto armRoot=heading*poseRotation(overridePose_.root,float(overridePose_.weight*overridePose_.armRootWeight));
    const float falling=fallProgress_*fallProgress_*(3.f-2.f*fallProgress_);
    const float reach=(18.f+18.f*sprint)*radians*movement*(1.f-falling);
    const float spread=6.f*radians*sprint*movement*(1.f-falling);
    // Calibrate the actual lowest base corner: by 1.2 s it has risen by
    // one third of the arm's resting vertical reach (70/3 cm). The pyramids
    // rotate out/up at their shared tip and never translate or stretch.
    static const float fullFallSplay=[] {
        const auto& arm=definition[leftArm];
        const float length=-arm.base.y,halfWidth=arm.width*.5f;
        const float restDrop=length*std::cos(armRestSplay)+halfWidth*std::sin(armRestSplay);
        const float raisedDrop=restDrop*(1.f-fallLiftFraction);
        const float angle=std::atan2(halfWidth,length)+std::acos(raisedDrop/std::hypot(length,halfWidth));
        return angle-armRestSplay;
    }();
    const float fallSplay=fullFallSplay*falling;
    const float headSync=float(overridePose_.headFollowsTorso*overridePose_.weight);
    const float pitchWeight=1.f-float((1-overridePose_.headPitchWeight)*overridePose_.weight);
    const float lookPitch=std::clamp(pitch,-metrics::maxLookPitch,metrics::maxLookPitch)*(1.f-headSync)*pitchWeight;
    const auto headRoot=overridePose_.bodyYaw
        ? lookBasis*poseRotation(overridePose_.root,float(overridePose_.weight))
        : root;
    const auto headRotation=headRoot*poseRotation(overridePose_.torso,headSync)*rotate(lookPitch,{1,0,0})*poseRotation(overridePose_.head,float(overridePose_.weight)*(1.f-headSync));
    const auto leftPose=poseRotation(overridePose_.leftArm,float(overridePose_.weight));
    const auto rightPose=poseRotation(overridePose_.rightArm,float(overridePose_.weight));
    auto armRotation=[&](Part part,float weight){
        const float direction=part==leftArm?-1.f:1.f;
        return armRoot*rotate(direction*(armRestSplay+fallSplay+spread*weight),{0,0,1})
            *rotate(-direction*swing*reach*weight,{1,0,0})*(part==leftArm?leftPose:rightPose);
    };
    std::array<Quaternion,partCount> rotations{{headRotation,root*poseRotation(overridePose_.torso,float(overridePose_.weight)),
        armRotation(leftArm,0.f),armRotation(rightArm,0.f)}};
    const auto offset=overridePose_.localOffset;
    const auto visualOffset=heading*Vector3(float(offset.x),float(offset.y),float(offset.z));
    Vector3 joint=eye-heading*Vector3(0,.15f,0)+visualOffset*float(overridePose_.weight);
    // Translate the shared joint around the torso base without deforming the rig.
    // Lift by the base's lowest corner so it cannot sink into its support plane.
    const auto& torsoShape=definition[torso];
    const auto base=root*torsoShape.base;
    const auto tiltedBase=rotations[torso]*torsoShape.base;
    const float pivotWeight=float(overridePose_.weight*overridePose_.torsoBasePivot);
    if(pivotWeight>0.f){
        const float widthDrop=(rotations[torso]*Vector3(torsoShape.width*.5f,0,0)).y;
        const float depthDrop=(rotations[torso]*Vector3(0,0,torsoShape.depth*.5f)).y;
        // Smooth upper bound of the rectangular base's lowest corner.
        // The sub-millimetre rounding avoids a velocity cusp at the crossover.
        constexpr float rounding=.0006f;
        const float baseDrop=std::hypot(widthDrop,rounding)+std::hypot(depthDrop,rounding);
        joint+=(base-tiltedBase+up*baseDrop)*pivotWeight;
    }
    const float floorWeight=float(overridePose_.weight*overridePose_.floorContact);
    const float support=float(overridePose_.supportBias);
    const float balanceWeight=std::abs(support)*floorWeight;
    auto balance=Quaternion::IDENTITY;
    if(balanceWeight>.0001f){
        // Uniform-density pyramids: volume is proportional to base area times
        // height, and the centroid lies three quarters of the way to the base.
        Vector3 center=Vector3::ZERO;
        float totalMass=0.f;
        for(unsigned i=0;i<partCount;++i){
            const auto& part=definition[i];
            const float mass=part.width*part.depth*part.base.length();
            center+=(rotations[i]*part.base)*(.75f*mass);
            totalMass+=mass;
        }
        center=center/totalMass;
        const auto leftPalm=rotations[leftArm]*definition[leftArm].base;
        const auto rightPalm=rotations[rightArm]*definition[rightArm].base;
        const auto pivot=leftPalm+(rightPalm-leftPalm)*(.5f+.5f*support);
        const auto toCenter=center-pivot;
        const float horizontal=std::hypot(toCenter.x,toCenter.z);
        if(horizontal>.00001f){
            const auto axis=Vector3(-toCenter.z,0,toCenter.x)/horizontal;
            balance=rotate(std::atan2(horizontal,toCenter.y)*balanceWeight,axis);
            joint+=pivot-balance*pivot;
            for(auto& rotation:rotations)rotation=balance*rotation;
        }
    }
    // The crouch pose touches the support plane. Joint rotations may lower a
    // base corner, so lift the entire rigid rig AND eye instead of deforming it.
    float bottom=std::numeric_limits<float>::max();
    for(unsigned i=0;i<partCount;++i)
        bottom=std::min(bottom,lowestPoint(definition[i],rotations[i]));
    joint.y+=(feetY-(joint.y+bottom))*floorWeight;
    const float lift=std::max(0.f,feetY-(joint.y+bottom));
    joint.y+=lift;
    // Rotating just the view in place exposed the common apex when looking
    // down. Move the eye with the rigid head instead: its radius stays 15 cm,
    // and the apex remains beside the view plane rather than in front of it.
    const auto posedEye=joint+rotations[head]*Vector3(0,.15f,0);
    eye=posedEye+(eye-posedEye)*floorWeight;
    // Constrain the arm swing at the floor after settling the shared joint and eye.
    const float gaitWeight=1.f-floorWeight;
    if(movement>0.f&&gaitWeight>0.f)for(const auto part:{leftArm,rightArm}){
        float low=0.f,high=gaitWeight;
        const float clearance=joint.y-feetY+.00001f;
        const auto candidate=balance*armRotation(part,high);
        if(lowestPoint(definition[part],candidate)>=-clearance){
            rotations[part]=candidate;
            continue;
        }
        for(int i=0;i<8;++i){
            const float middle=(low+high)*.5f;
            if(lowestPoint(definition[part],balance*armRotation(part,middle))>=-clearance)low=middle;
            else high=middle;
        }
        rotations[part]=balance*armRotation(part,low);
    }
    for(unsigned i=0;i<partCount;++i) {
        parts_[i]->setPosition(joint); parts_[i]->setRotation(rotations[i]);
        parts_[i]->setVisible(visible && (i!=leftArm||leftVisible) && (i!=rightArm||rightVisible));
    }
    return eye;
}
}
