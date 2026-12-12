#include "CameraAnimationChecks.h"
#include "doriax/WorldView.h"
#include "doriax/PlayerAvatar.h"
#include "client/ClientBridge.h"
#include "subsystem/PhysicsSystem.h"
#include "Engine.h"
#include "Input.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
namespace nc {
void verifyCameraAnimationMods(WorldView& view,ClientBridge& client,int frame) {
    static bool prepared=false,finished=false;
    static doriax::Vector3 originalBody,fixedEye,fixedDirection;
    static float mass=0,height=0;
    auto check=[](bool ok,const char*m){if(!ok)throw std::runtime_error(m);};
    auto press=[](int key){doriax::Engine::systemKeyDown(key,false,0);doriax::Engine::systemKeyUp(key,false,0);};
    auto step=[&](int count,double animationDt=.05){for(int i=0;i<count;++i){client.update(animationDt);view.fixedUpdatePlayer(1.f/60);view.scene_.getSystem<doriax::PhysicsSystem>()->fixedUpdate(1.f/60);view.updatePlayer(.05);}};
    if(frame==35&&!prepared){
        check(client.isEnabled("you_are_a_camera")&&client.isEnabled("player_animations"),"camera_animation_mods_missing");
        check(view.ready(),"camera_animation_scene_not_ready");
        originalBody=view.playerBody_->getPosition();mass=view.playerMass();height=view.playerColliderHeight();
        press(D_KEY_C);check(view.cameraDetached()&&view.bodyPaused_&&view.playerBody_->getType()==doriax::BodyType::KINEMATIC,"camera_C_did_not_pause_physical_body");
        const auto start=view.camera_.getPosition();
        doriax::Engine::systemKeyDown(D_KEY_W,false,0);step(10);doriax::Engine::systemKeyUp(D_KEY_W,false,0);
        check((view.camera_.getPosition()-start).length()>2.5f,"camera_WASD_did_not_fly");
        doriax::Engine::systemKeyDown(D_KEY_SPACE,false,0);step(2);doriax::Engine::systemKeyUp(D_KEY_SPACE,false,0);
        check(view.camera_.getPosition().y>start.y+.5f,"camera_space_did_not_fly_up");
        check((view.playerBody_->getPosition()-originalBody).length()<.001f&&std::abs(view.playerMass()-mass)<.001f&&view.playerColliderHeight()==height,"camera_flight_moved_or_replaced_body");
        view.resetMouseLook();view.look(0,0);view.look(-3.14159265f/view.mouseSensitivity,.30f/view.mouseSensitivity);
        press(D_KEY_F);check(view.cameraMode_.mode=="fixed"&&view.bodyPaused_,"camera_F_did_not_fix");
        fixedEye=view.camera_.getPosition();fixedDirection=view.camera_.getTarget()-fixedEye;
        press(D_KEY_M);check(!view.bodyPaused_&&view.bodyInputEnabled(),"camera_M_did_not_enable_body");
        doriax::Engine::systemKeyDown(D_KEY_W,false,0);step(15);doriax::Engine::systemKeyUp(D_KEY_W,false,0);
        check((view.playerBody_->getPosition()-originalBody).length()>.15f,"camera_M_WASD_did_not_move_body");
        view.look(0,0);view.look(20,0);
        check((view.camera_.getPosition()-fixedEye).length()<.0001f&&(view.camera_.getTarget()-fixedEye-fixedDirection).length()<.0001f,"camera_fixed_pose_moved_with_body_or_mouse");
        press(D_KEY_M);check(view.bodyPaused_,"camera_M_did_not_stop_body");
        const auto& torso=view.playerAvatar_->part(PlayerAvatar::torso);
        const auto neutral=torso.getRotation()*PlayerAvatar::definition[PlayerAvatar::torso].base;
        const auto torsoInclination=[&]{
            const auto axis=torso.getRotation()*PlayerAvatar::definition[PlayerAvatar::torso].base;
            return std::atan2(-axis.y,std::hypot(axis.x,axis.z))*180.f/3.14159265f;
        };
        // A nonzero look pitch would tilt the head away from the torso if
        // the animation's head synchronization were ignored.
        view.pitch_=.35f;
        press(D_KEY_G);step(10,.0325);
        const float lowTilt=torsoInclination();
        const auto centeredJoint=torso.getPosition();
        const auto& supportHand=view.playerAvatar_->part(PlayerAvatar::rightArm);
        const auto supportDirection=supportHand.getRotation()*PlayerAvatar::definition[PlayerAvatar::rightArm].base;
        step(6,.0325);
        check(view.avatarOwner_=="player_animations","G_did_not_start_real_avatar_gesture");
        const auto turned=torso.getRotation()*PlayerAvatar::definition[PlayerAvatar::torso].base;
        check((turned-neutral).length()>.25f,"baby_swipes_torso_did_not_turn");
        const auto headAxis=view.playerAvatar_->part(PlayerAvatar::head).getRotation()*doriax::Vector3(0,1,0);
        const auto torsoAxis=torso.getRotation()*doriax::Vector3(0,1,0);
        check((headAxis-torsoAxis).length()<.001f,"baby_swipes_head_did_not_follow_torso");
        const auto shift=torso.getPosition()-centeredJoint;
        check(shift.x*supportDirection.x+shift.z*supportDirection.z>.03f,"baby_swipes_did_not_shift_towards_support_hand");
        const auto& hand=view.playerAvatar_->part(PlayerAvatar::rightArm);
        const auto& handShape=PlayerAvatar::definition[PlayerAvatar::rightArm];
        float lowest=hand.getPosition().y;
        for(float x:{-.5f,.5f})for(float z:{-.5f,.5f}){
            const auto corner=handShape.base+doriax::Vector3(x*handShape.width,0,z*handShape.depth);
            lowest=std::min(lowest,hand.getPosition().y+(hand.getRotation()*corner).y);
        }
        check(std::abs(lowest-view.playerContext().feet.y)<.02,"baby_swipes_support_hand_not_on_floor");
        const auto checkBalance=[&](PlayerAvatar::Part arm){
            doriax::Vector3 center=doriax::Vector3::ZERO;
            float totalMass=0.f;
            for(unsigned i=0;i<PlayerAvatar::partCount;++i){
                const auto& def=PlayerAvatar::definition[i];
                const float mass=def.width*def.depth*def.base.length();
                center+=(view.playerAvatar_->part(static_cast<PlayerAvatar::Part>(i)).getRotation()*def.base)*(.75f*mass);
                totalMass+=mass;
            }
            const auto palm=view.playerAvatar_->part(arm).getRotation()*PlayerAvatar::definition[arm].base;
            const auto error=center/totalMass-palm;
            check(std::hypot(error.x,error.z)<.002f&&error.y>0,"baby_swipes_center_not_above_support_hand");
        };
        checkBalance(PlayerAvatar::rightArm);
        step(4,.0325);
        const float highTilt=torsoInclination();
        check(std::abs(lowTilt-56.f)<2.f&&highTilt<lowTilt-15.f,"baby_swipes_mesh_tilt_range");
        std::cout<<"[BABY_SWIPES_TILT] low="<<lowTilt<<" high="<<highTilt<<'\n';
        step(8,.0325);
        checkBalance(PlayerAvatar::leftArm);
        check(!view.setCameraMode("other_owner",{"free",false,6}),"foreign_mod_stole_camera");
        AvatarPose other;check(!view.setAvatarPose("other_owner",&other),"foreign_mod_stole_avatar_pose");
        const auto context=view.playerContext();
        check((doriax::Vector3(float(context.eye.x),float(context.eye.y),float(context.eye.z))-fixedEye).length()>.5f,"detached_camera_replaced_player_eye_query");
        prepared=true;std::cout<<"[CAMERA_MODS] actual_C_fly_F_fixed_M_real_Jolt_WASD_G_swipes_input_capture_mass_capsule_ownership=PASS\n";
    }
    if(frame<0&&!finished){
        check(prepared,"camera_mods_native_not_exercised");
        check((view.camera_.getPosition()-fixedEye).length()<.0001f,"fixed_camera_drift_during_swipes");
        step(85);check(view.avatarOwner_.empty(),"baby_swipes_pose_did_not_finish");
        press(D_KEY_C);check(!view.cameraDetached()&&!view.bodyPaused_&&view.playerBody_->getType()==doriax::BodyType::DYNAMIC,"camera_C_did_not_restore_dynamic_body");
        check((view.camera_.getPosition()-view.bodyEye_).length()<.0001f,"camera_did_not_return_to_current_body");
        press(D_KEY_C);press(D_KEY_G);step(4);
        client.disableMod("player_animations","test","test","native lifecycle check");
        client.disableMod("you_are_a_camera","test","test","native lifecycle check");
        check(view.avatarOwner_.empty()&&!view.cameraDetached()&&!view.bodyPaused_&&std::abs(view.playerMass()-mass)<.001f,"mod_unload_did_not_release_camera_pose_and_body");
        finished=true;std::cout<<"[CAMERA_MODS] return_current_body_swipes_completion_unload_restores_physics_and_pose=PASS\n";
    }
}
}

namespace nc {
// Own native QA only. These are engine callbacks, never OS keyboard/mouse events.
void verifyFixedCameraInput(WorldView& view,ClientBridge& client) {
    auto check=[](bool ok,const char*m){if(!ok)throw std::runtime_error(m);};
    check(view.cameraMode_.mode=="fixed"&&view.bodyInputEnabled()&&!view.bodyPaused_,"fixed_camera_control_not_active");
    const auto originalPosition=view.playerBody_->getPosition(),originalVelocity=view.playerBody_->getLinearVelocity();
    const auto originalYaw=view.yaw_,originalPitch=view.pitch_;const auto originalMode=view.cameraMode_;const auto owner=view.cameraOwner_;
    auto press=[](int key){doriax::Engine::systemKeyDown(key,false,0);doriax::Engine::systemKeyUp(key,false,0);};
    for(float renderDt:{1.f/30,1.f/144}) {
        view.playerBody_->setPosition(originalPosition);view.playerBody_->setLinearVelocity({0,0,0});view.yaw_=0;view.pitch_=0;
        view.resetMouseLook();view.look(0,0);view.look(12,2);
        auto step=[&](float seconds){float accumulator=0;for(int frame=0;frame<int(std::round(seconds/renderDt));++frame){
            accumulator+=renderDt;while(accumulator+1e-7f>=1.f/60){view.fixedUpdatePlayer(1.f/60);view.scene_.getSystem<doriax::PhysicsSystem>()->fixedUpdate(1.f/60);accumulator-=1.f/60;}
            view.updatePlayer(renderDt);
        }};
        doriax::Engine::systemKeyDown(D_KEY_W,false,0);step(.3f);
        const auto beforeYaw=view.yaw_,beforePitch=view.pitch_;const auto beforeVelocity=view.playerBody_->getLinearVelocity();
        const auto beforePosition=view.playerBody_->getPosition();const auto oldEye=view.camera_.getPosition();
        press(D_KEY_E);check(!client.workspace().active(),"E_camera_changed_workspace");
        check(view.yaw_==beforeYaw&&view.pitch_==beforePitch&&(view.playerBody_->getLinearVelocity()-beforeVelocity).length()<1e-6f,"camera_switch_changed_actor_orientation_or_speed");
        check((view.camera_.getPosition()-oldEye).length()>1,"E_camera_did_not_change_station");
        const auto station=view.camera_.getPosition(),direction=view.camera_.getTarget()-station;
        step(.3f);const auto delta=view.playerBody_->getPosition()-beforePosition;
        const auto forward=doriax::Vector3(std::sin(beforeYaw),0,std::cos(beforeYaw));
        check(delta.dotProduct(forward)>.25f,"held_W_changed_world_direction_after_camera_switch");
        view.look(18,4);check(view.yaw_!=beforeYaw&&view.pitch_!=beforePitch,"camera_switch_discarded_body_mouse_delta");
        check((view.camera_.getPosition()-station).length()<1e-6f&&(view.camera_.getTarget()-station-direction).length()<1e-6f,"surveillance_camera_followed_body_or_mouse");
        press(D_KEY_Q);check(!client.workspace().active(),"captured_Q_opened_Workspace");
        check((view.camera_.getPosition()-oldEye).length()<1e-6f,"Q_did_not_return_to_previous_station");
        doriax::Engine::systemKeyUp(D_KEY_W,false,0);
        std::cout<<"[FIXED_CAMERA_INPUT] render_dt="<<renderDt<<" held_W_QE_actor_mouse_station_pose PASS\n";
    }
    view.playerBody_->setPosition(originalPosition);view.playerBody_->setLinearVelocity(originalVelocity);view.yaw_=originalYaw;view.pitch_=originalPitch;
    check(view.setCameraMode(owner,originalMode),"restore_native_camera_QA");view.resetMouseLook();view.updateCamera();
}
}

namespace nc {
void verifyMeadowMods(WorldView& view,ClientBridge& client) {
    const auto require=[](bool ok,const char* message){
        if(!ok)throw std::runtime_error(message);
    };
    auto key=[](int id,bool down){
        if(down)doriax::Engine::systemKeyDown(id,false,0);
        else doriax::Engine::systemKeyUp(id,false,0);
    };
    auto press=[&](int id){key(id,true);key(id,false);};
    auto scroll=[&](float delta){
        key(D_KEY_F3,true);
        doriax::Engine::systemMouseScroll(0,delta,0);
        client.pumpEvents();
        key(D_KEY_F3,false);
    };
    auto distance=[&]{
        const auto eye=view.playerContext().eye,p=view.cameraState().position;
        return std::hypot(p.x-eye.x,p.y-eye.y,p.z-eye.z);
    };
    require(view.playerContext().grounded,"meadow did not support player");
    press(D_KEY_F3);
    require(view.cameraState().mode=="follow"&&view.bodyInputEnabled()&&distance()>3,"F3 did not enter third person");
    scroll(-32);
    require(std::abs(distance()-7)<.02,"held F3 and wheel did not reach 7 metres");
    const auto ctx=view.playerContext();
    StaticRegion obstacle;
    obstacle.id="camera_obstacle";
    obstacle.boxes.push_back({ColliderShape::box,{ctx.eye.x-ctx.direction.x*1.15,ctx.eye.y,ctx.eye.z-ctx.direction.z*1.15},{.4,2,.4}});
    require(view.setRegion("test",obstacle),"could not place camera collision fixture");
    view.updatePlayer(.02);
    require(distance()<1.2,"follow camera passed through a wall");
    view.removeRegion("test",obstacle.id);
    view.updatePlayer(.02);
    scroll(32);
    require(view.cameraState().mode=="player"&&distance()<.02,"near distance did not return to first person");

    press(D_KEY_Q);
    auto& ws=client.workspace();
    require(ws.active(),"Q did not open Workspace");
    const auto click=[&](WorkspaceRect rect){
        ws.move(rect.x+rect.w*.5,rect.y+rect.h*.5);
        ws.button(0,true);ws.button(0,false);client.pumpEvents();
    };
    std::size_t index=0;
    while(index<ws.tools().size()&&ws.tools()[index].owner!="player_coordinates")++index;
    require(index<ws.tools().size(),"coordinate icon was not registered");
    click(ws.handleRect());
    click(ws.iconRect(index));
    const auto* window=ws.window("player_coordinates","coordinates");
    require(window&&window->open,"coordinate icon did not open panel");
    for(const char* axis:{"x","y","z"}){
        const auto* label=ws.widget("player_coordinates","coordinates",axis);
        require(label&&label->text.size()>=7&&label->text[label->text.size()-3]=='.',"coordinate label missed its decimal precision");
    }
    click(ws.handleRect());click(ws.iconRect(index));
    require(!ws.window("player_coordinates","coordinates")->open,"second click did not hide coordinates");
    press(D_KEY_Q);

    const auto before=view.playerContext().worldFeet;
    require(view.shiftOrigin("rolling_meadow",{256,0,0})&&
            std::abs(view.playerContext().worldFeet.x-before.x)<.01,"world coordinates changed after origin shift");
    require(view.shiftOrigin("rolling_meadow",{-256,0,0}),"could not restore origin");
    std::cout<<"[MEADOW_MODS_QA] PASS F3 wheel clamp wall first person Q coordinates origin\n";
}
}
