#include "PlayerAvatarChecks.h"
#include "doriax/WorldView.h"
#include "doriax/PlayerAvatar.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace nc {
namespace {
void check(bool condition,const char* message) { if(!condition)throw std::runtime_error(message); }
float bottom(PlayerAvatar& avatar,bool armsOnly=false) {
    float result=std::numeric_limits<float>::max();
    for(unsigned i=armsOnly?PlayerAvatar::leftArm:PlayerAvatar::head;i<PlayerAvatar::partCount;++i) {
        auto& shape=avatar.part(static_cast<PlayerAvatar::Part>(i));
        auto& m=shape.getComponent<doriax::MeshComponent>();
        auto* position=m.buffer.getAttribute(doriax::AttributeType::POSITION);
        for(unsigned v=0;v<m.buffer.getCount();++v)
            result=std::min(result,(shape.getRotation()*m.buffer.getVector3(position,v)+shape.getPosition()).y);
    }
    return result;
}
}
void verifyPlayerAvatar(WorldView& view) {
    auto& avatar=*view.playerAvatar_;
    avatar.resetMotion();
    const auto beforeBodies=view.physics_.bodyCount();
    check(view.ready(),"avatar_renderer_not_ready");
    auto eye=avatar.pose({0,float(metrics::standingEyeHeight),0},0,3.14159265f,0,0,0,0,true,true);
    check(std::abs(bottom(avatar)-.8f)<.0001f,"avatar_standing_ground_clearance");
    // The two bases are tilted with their arms; they must not be level cuts.
    const auto& armDefinition=PlayerAvatar::definition[PlayerAvatar::leftArm];
    const auto armRotation=avatar.part(PlayerAvatar::leftArm).getRotation();
    const float slope=(armRotation*doriax::Vector3(armDefinition.width,0,0)).y;
    check(std::abs(slope)>.09f,"avatar_arm_base_was_cut_horizontal");
    for(unsigned i=0;i<PlayerAvatar::partCount;++i) {
        auto& shape=avatar.part(static_cast<PlayerAvatar::Part>(i));
        auto& m=shape.getComponent<doriax::MeshComponent>();
        check(m.vertexCount==18&&m.buffer.getCount()==18,"avatar_closed_pyramid_geometry");
        check(shape.isFaceCulling()&&shape.isCastShadows()&&shape.isReceiveLights(),"avatar_world_material_flags");
        auto* p=m.buffer.getAttribute(doriax::AttributeType::POSITION);
        auto* n=m.buffer.getAttribute(doriax::AttributeType::NORMAL);
        const auto minimum=m.aabb.getMinimum(),maximum=m.aabb.getMaximum();
        check(maximum.y-minimum.y>.2f,"avatar_retained_tiny_placeholder_bounds");
        for(unsigned v=0;v<18;++v) {
            const auto point=m.buffer.getVector3(p,v);
            check(point.x>=minimum.x-.0001f&&point.y>=minimum.y-.0001f&&point.z>=minimum.z-.0001f&&
                  point.x<=maximum.x+.0001f&&point.y<=maximum.y+.0001f&&point.z<=maximum.z+.0001f,
                  "avatar_geometry_outside_culling_bounds");
        }
        for(unsigned v=0;v<18;v+=3) {
            const auto a=m.buffer.getVector3(p,v), b=m.buffer.getVector3(p,v+1), c=m.buffer.getVector3(p,v+2);
            const auto normal=m.buffer.getVector3(n,v);
            check((b-a).crossProduct(c-a).dotProduct(normal)>0,"avatar_pyramid_winding");
        }
    }
    const auto& head=avatar.part(PlayerAvatar::head);
    check((head.getPosition()+head.getRotation()*doriax::Vector3(0,.15f,0)-eye).length()<.0001f,
          "avatar_camera_not_in_head_centre");
    check(std::abs(PlayerAvatar::definition[PlayerAvatar::leftArm].width/
                   PlayerAvatar::definition[PlayerAvatar::torso].width-2.f/3.f)<.0001f,"avatar_arm_width_ratio");
    for(float phase:{0.f,.7f,1.57f,3.14f,4.71f}) {
        eye=avatar.pose({0,float(metrics::crouchedEyeHeight),0},0,.9f,0,phase,1,0,true,true);
        check(bottom(avatar)>=-.0001f,"avatar_crouch_floor_penetration");
        for(unsigned i=1;i<PlayerAvatar::partCount;++i)
            check((avatar.part(static_cast<PlayerAvatar::Part>(i)).getPosition()-avatar.part(PlayerAvatar::head).getPosition()).length()<.0001f,
                  "avatar_pivots_separated");
        check((avatar.part(PlayerAvatar::head).getPosition()+avatar.part(PlayerAvatar::head).getRotation()*doriax::Vector3(0,.15f,0)-eye).length()<.0001f,
              "avatar_eye_detached_during_swing");
    }
    avatar.pose({0,float(metrics::crouchedEyeHeight),0},0,3.14159265f,0,0,0,0,true,true);
    check(std::abs(bottom(avatar))<.0001f,"avatar_crouch_hands_do_not_touch_floor");
    avatar.pose({0,1.65f,0},0,3.14159265f,0,1.57f,1,0,true,true);
    auto relative=[&]{return avatar.part(PlayerAvatar::torso).getRotation().inverse()*avatar.part(PlayerAvatar::leftArm).getRotation()*PlayerAvatar::definition[PlayerAvatar::leftArm].base;};
    const float walkTravel=std::abs(relative().z);
    avatar.pose({0,1.65f,0},0,3.14159265f,0,1.57f,1,1,true,true);
    check(std::abs(relative().z)>walkTravel*1.7f,"avatar_sprint_swing_not_stronger");
    avatar.pose({0,1.65f,0},0,0,0,0,0,0,false,false);
    check(!avatar.part(PlayerAvatar::leftArm).isVisible()&&!avatar.part(PlayerAvatar::rightArm).isVisible()&&avatar.part(PlayerAvatar::torso).isVisible(),
          "avatar_viewmodel_arm_override");
    check(view.physics_.bodyCount()==beforeBodies,"avatar_added_physics_bodies");
    const auto savedPlayer=view.savePlayer();
    const float savedPhase=view.gaitPhase_,savedGait=view.gaitBlend_,savedSprint=view.gaitSprintBlend_;
    const float savedCrouch=view.crouchCameraOffset_,savedCrouchVelocity=view.crouchCameraVelocity_;
    const float savedImpulse=view.cameraImpulseOffset_,savedImpulseVelocity=view.cameraImpulseVelocity_;
    view.gaitPhase_=view.gaitBlend_=view.gaitSprintBlend_=0;
    view.cameraImpulseOffset_=view.cameraImpulseVelocity_=0;
    for(bool crouched:{false,true}) {
        view.setCrouched(crouched);
        view.crouchCameraOffset_=crouched?float(metrics::crouchedEyeHeight-metrics::standingEyeHeight):0.f;
        view.yaw_=.73f; view.pitch_=0; view.updateCamera();
        const auto neutralJoint=avatar.part(PlayerAvatar::torso).getPosition();
        const auto neutralTorso=avatar.part(PlayerAvatar::torso).getRotation();
        const auto neutralHead=avatar.part(PlayerAvatar::head).getRotation();
        const auto neutralEye=view.camera_.getPosition(),neutralTarget=view.camera_.getTarget();
        for(float sprint:{0.f,1.f})for(float phase=0;phase<6.28f;phase+=.11f){
            view.gaitPhase_=phase;
            view.gaitBlend_=1.f;
            view.gaitSprintBlend_=crouched?0.f:sprint;
            view.updateCamera();
            check((view.camera_.getPosition()-neutralEye).length()<.0001f&&
                  (view.camera_.getTarget()-neutralTarget).length()<.0001f,"camera_moves_with_gait");
            check((avatar.part(PlayerAvatar::torso).getPosition()-neutralJoint).length()<.0001f&&
                  avatar.part(PlayerAvatar::torso).getRotation()==neutralTorso&&
                  avatar.part(PlayerAvatar::head).getRotation()==neutralHead,"avatar_root_rocks_with_gait");
            if(crouched)check(bottom(avatar)>=neutralJoint.y-.7001f,"crouch_gait_crosses_floor");
        }
        view.gaitPhase_=view.gaitBlend_=view.gaitSprintBlend_=0;
        for(float pitch:{-metrics::maxLookPitch,-1.25f,-.7f,0.f,.7f,metrics::maxLookPitch}) {
            view.pitch_=pitch; view.updateCamera();
            const auto actualEye=view.camera_.getPosition(),joint=avatar.part(PlayerAvatar::torso).getPosition();
            auto forward=view.camera_.getTarget()-actualEye; forward.normalize();
            const auto up=view.camera_.getUp();
            check((joint-neutralJoint).length()<.0001f,"head_pitch_moved_body_joint");
            check(std::abs((actualEye-joint).length()-.15f)<.0001f,"head_eye_did_not_follow_fixed_radius_arc");
            check((avatar.part(PlayerAvatar::head).getPosition()+avatar.part(PlayerAvatar::head).getRotation()*doriax::Vector3(0,.15f,0)-actualEye).length()<.0001f,
                  "head_orbit_eye_not_in_head_centre");
            check((joint-actualEye).dotProduct(forward)<view.camera_.getNearClip(),"head_joint_visible_in_front_of_near_plane");
            check(std::isfinite(forward.x)&&std::isfinite(forward.y)&&std::isfinite(forward.z)&&up.length()>.99f&&std::abs(up.dotProduct(forward))<.0001f,
                  "head_vertical_camera_basis_singular");
            check(bottom(avatar)>=neutralJoint.y-.7001f,"head_pitch_changed_hand_floor_clearance");
        }
    }
    view.resetMouseLook(); view.look(0,0); view.look(0,1000000.f);
    check(view.pitch_==-metrics::maxLookPitch,"mouse_did_not_reach_exact_90_down");
    view.look(0,-1000000.f);
    check(view.pitch_==metrics::maxLookPitch,"mouse_did_not_reach_exact_90_up");
    // Check a physical height change, not just an internal blend value.
    auto neutral=[&]{avatar.pose({0,1.65f,0},0,3.14159265f,0,0,0,0,true,true);return bottom(avatar,true);};
    avatar.resetMotion();const float restingArms=neutral();
    avatar.advanceMotion(2.f,false,4.f);neutral();
    check(avatar.fallProgress()==0&&std::abs(bottom(avatar,true)-restingArms)<.0001f,"avatar_ascent_raised_arms");
    avatar.advanceMotion(2.f,true,-2.f);
    check(avatar.fallProgress()==0,"avatar_grounded_raised_arms");
    for(int fps:{15,60,144}) {
        avatar.resetMotion();float previous=restingArms;
        const int steps=int(std::ceil(PlayerAvatar::fallRaiseTime*fps));
        for(int i=0;i<steps;++i) {
            avatar.advanceMotion(std::min(1.f/fps,std::max(0.f,PlayerAvatar::fallRaiseTime-float(i)/fps)),false,-4.f);
            const float height=neutral();
            check(height>=previous-.0001f,"avatar_fall_arms_did_not_rise_smoothly");previous=height;
        }
        check(std::abs(bottom(avatar,true)-restingArms-.7f/3.f)<.0001f,"avatar_fall_lift_not_one_third_after_1_2s");
    }
    const float heldHeight=neutral();
    for(int i=0;i<100;++i)neutral();
    check(std::abs(bottom(avatar,true)-heldHeight)<.0001f,"avatar_mouse_pose_advanced_fall_timer");
    avatar.advanceMotion(5.f,false,-30.f);neutral();
    check(std::abs(bottom(avatar,true)-heldHeight)<.0001f,"avatar_long_fall_lift_exceeded_limit");
    avatar.advanceMotion(PlayerAvatar::fallReturnTime*.5f,true,0);const float halfReturn=neutral();
    check(halfReturn>restingArms&&halfReturn<heldHeight,"avatar_landing_did_not_blend_back");
    avatar.advanceMotion(PlayerAvatar::fallReturnTime,true,0);neutral();
    check(std::abs(bottom(avatar,true)-restingArms)<.0001f,"avatar_landing_arms_did_not_recover");
    // The real player update supplies contact/velocity and frame time once.
    const auto savedVelocity=view.playerBody_->getLinearVelocity();const bool savedGrounded=view.grounded_;
    view.playerBody_->setLinearVelocity({0,-4,0});view.grounded_=false;avatar.resetMotion();
    for(int i=0;i<24;++i)view.updatePlayer(.05f);
    check(avatar.fallProgress()>.999f,"avatar_worldview_descent_not_connected");
    view.grounded_=true;view.updatePlayer(.3f);
    check(avatar.fallProgress()==0,"avatar_worldview_ground_contact_not_connected");
    view.playerBody_->setLinearVelocity(savedVelocity);view.grounded_=savedGrounded;
    view.gaitPhase_=savedPhase;view.gaitBlend_=savedGait;view.gaitSprintBlend_=savedSprint;
    view.crouchCameraOffset_=savedCrouch;view.crouchCameraVelocity_=savedCrouchVelocity;
    view.cameraImpulseOffset_=savedImpulse;view.cameraImpulseVelocity_=savedImpulseVelocity;
    view.restorePlayer(savedPlayer);
    std::cout<<"[AVATAR_FALL] descent_only_1_2s_lift_23_33cm_frame_rates_15_60_144_landing_mouse_no_extra_physics=PASS\n";
    std::cout<<"[HEAD_ORBIT] rigid_head_tip_pivot_eye_arc_15cm_no_visible_joint_exact_90_up_down_crouch=PASS\n";
    std::cout<<"[GAIT] walk_sprint_crouch_camera_and_avatar_root_stable=PASS\n";
    std::cout<<"[PLAYER_AVATAR] four_rigid_pyramids_shared_pivot_1m_eye_clearance_crouch_contact_sprint_masks_no_physics=PASS\n";
}
void preparePlayerAvatarCapture(WorldView& view,const std::string& pose) {
    const bool crouch=pose.rfind("crouch",0)==0;
    view.setCrouched(crouch);
    view.crouchCameraOffset_=crouch?float(metrics::crouchedEyeHeight-metrics::standingEyeHeight):0.f;
    view.crouchCameraVelocity_=view.cameraImpulseOffset_=view.cameraImpulseVelocity_=0;
    view.gaitPhase_=.9f; view.gaitBlend_=(pose=="walk"||pose=="sprint")?1.f:0.f;
    view.gaitSprintBlend_=pose=="sprint"?1.f:0.f;
    view.playerAvatar_->resetMotion();
    if(pose.rfind("fall",0)==0)view.playerAvatar_->advanceMotion(pose=="fall_half"?.6f:1.2f,false,-5.f);
    view.pitch_=pose=="up90"?metrics::maxLookPitch:
        pose=="down90"||pose=="crouch_down90"?-metrics::maxLookPitch:
        pose=="down"||pose=="crouch_down"||pose=="fall_down"?-1.25f:0.f;
    view.yaw_=3.14159265f; view.updateCamera();
    if(pose!="down"&&pose!="crouch_down"&&pose!="fall_down"&&pose.find("90")==std::string::npos) {
        const auto centre=view.playerAvatar_->part(PlayerAvatar::torso).getPosition();
        view.camera_.setPosition(centre+doriax::Vector3(1.7f,.6f,-2.9f));
        view.camera_.setTarget(centre+doriax::Vector3(0,-.18f,0));
        view.camera_.setUp(0,1,0);
    }
    static unsigned captures=0;
    if(++captures==120) {
        std::cout<<"[HEAD_ORBIT_FRAME] eye="<<view.camera_.getPosition().toString()<<" target="<<view.camera_.getTarget().toString()<<'\n';
        for(auto index:{PlayerAvatar::head,PlayerAvatar::torso,PlayerAvatar::leftArm,PlayerAvatar::rightArm}) {
            auto& shape=view.playerAvatar_->part(index);auto& m=shape.getComponent<doriax::MeshComponent>();
            const auto local=PlayerAvatar::definition[index].base;
            const auto world=shape.getModelMatrix()*doriax::Vector4(local.x,local.y,local.z,1);
            const auto clip=view.camera_.getViewProjectionMatrix()*world;
            std::cout<<"[HEAD_ORBIT_FRAME] part="<<unsigned(index)<<" visible="<<shape.isVisible()<<" loaded="<<m.loaded<<" reload="<<m.needReload
                <<" origin="<<shape.getWorldPosition().toString()<<" base="<<world.toString();
            if(std::abs(clip.w)>.0001f)std::cout<<" ndc="<<(clip/clip.w).toString();
            else std::cout<<" on_eye_plane=1";
            std::cout<<'\n';
        }
    }
}
}
