#include "WorldView.h"
#include "PlayerAvatar.h"
#include "Input.h"
#include <algorithm>
#include <cmath>
namespace nc {
void WorldView::pauseBody(bool paused) {
    if(!playerBody_||paused==bodyPaused_)return;
    if(paused){
        pausedVelocity_=playerBody_->getLinearVelocity();pausedType_=playerBody_->getType();
        pausedGravity_=playerBody_->getGravityFactor();pausedMass_=playerMass();
        playerBody_->setLinearVelocity({0,0,0});playerBody_->setType(doriax::BodyType::KINEMATIC);playerBody_->setGravityFactor(0);
    }else{
        playerBody_->setType(pausedType_);playerBody_->setGravityFactor(pausedGravity_);
        playerBody_->setLinearVelocity(pausedVelocity_);playerBody_->activate();
    }
    bodyPaused_=paused;
}
bool WorldView::setCameraMode(const std::string& owner,const CameraMode& mode) {
    if(bool(mode.position)!=bool(mode.target))return false;
    if(mode.position&&(!validPosition(*mode.position)||!validPosition(*mode.target)||(mode.mode=="player"||mode.mode=="follow")||
        physics::length(physics::sub(*mode.target,*mode.position))<.001))return false;
    const bool follow=mode.mode=="follow";
    if((mode.mode!="player"&&mode.mode!="free"&&mode.mode!="fixed"&&!follow)||
        !std::isfinite(mode.speed)||mode.speed<.1||mode.speed>50||
        !std::isfinite(mode.distance)||mode.distance<0||mode.distance>7||
        (mode.bodyControl&&mode.mode!="fixed"&&!follow))return false;
    if(mode.mode=="player"){
        if(!cameraOwner_.empty()&&cameraOwner_!=owner)return false;
        pauseBody(false);cameraOwner_.clear();cameraMode_={};resetMouseLook();updateCamera();
    }else{
        if(!playerBody_||minecraftState_.attached||!anchorOwner_.empty()||(!cameraOwner_.empty()&&cameraOwner_!=owner))return false;
        if(cameraOwner_.empty()){
            detachedPosition_=camera_.getPosition();auto forward=camera_.getTarget()-detachedPosition_;forward.normalize();
            detachedYaw_=std::atan2(forward.x,forward.z);detachedPitch_=std::asin(std::clamp(forward.y,-1.f,1.f));detachedUp_=camera_.getUp();
        }
        if(mode.position&&mode.target){
            const auto p=*mode.position,t=*mode.target;detachedPosition_={float(p.x),float(p.y),float(p.z)};
            auto direction=doriax::Vector3(float(t.x-p.x),float(t.y-p.y),float(t.z-p.z));direction.normalize();
            detachedYaw_=std::atan2(direction.x,direction.z);detachedPitch_=std::asin(std::clamp(direction.y,-1.f,1.f));
            auto right=doriax::Vector3(-std::cos(detachedYaw_),0,std::sin(detachedYaw_));detachedUp_=right.crossProduct(direction);
        }
        const bool continuousBodyLook=(follow&&bodyInputEnabled())||
            (cameraOwner_==owner&&cameraMode_.mode=="fixed"&&cameraMode_.bodyControl&&mode.mode=="fixed"&&mode.bodyControl);
        cameraOwner_=owner;cameraMode_=mode;cameraMode_.bodyControl=follow||mode.bodyControl;pauseBody(!cameraMode_.bodyControl);
        if(!continuousBodyLook)resetMouseLook();updateCamera();
    }
    for(auto& slot:modelSlots_)slot.second.model->setVisible(!externalView());
    for(auto& shape:weaponModel_)shape->setVisible(!externalView());
    return true;
}
CameraState WorldView::cameraState()const {
    const auto p=camera_.getPosition();auto d=camera_.getTarget()-p;d.normalize();
    return {cameraOwner_.empty()?"player":cameraMode_.mode,cameraOwner_,bodyInputEnabled(),{p.x,p.y,p.z},{d.x,d.y,d.z}};
}
void WorldView::updateDetachedCamera(float dt) {
    if(!cameraDetached()||cameraMode_.mode!="free"||cursorFree_)return;
    const float cp=std::cos(detachedPitch_);
    const doriax::Vector3 forward(std::sin(detachedYaw_)*cp,std::sin(detachedPitch_),std::cos(detachedYaw_)*cp);
    const doriax::Vector3 right(-std::cos(detachedYaw_),0,std::sin(detachedYaw_));
    auto key=[](int k){return doriax::Input::isKeyPressed(k)?1.f:0.f;};
    auto movement=forward*(key(D_KEY_W)-key(D_KEY_S))+right*(key(D_KEY_D)-key(D_KEY_A))+
        doriax::Vector3(0,key(D_KEY_SPACE)-std::max(key(D_KEY_LEFT_CONTROL),key(D_KEY_RIGHT_CONTROL)),0);
    if(movement.squaredLength()>1)movement.normalize();
    const float speed=float(cameraMode_.speed)*(key(D_KEY_LEFT_SHIFT)||key(D_KEY_RIGHT_SHIFT)?2.5f:1.f);
    detachedPosition_+=movement*speed*std::clamp(dt,0.f,.1f);detachedUp_=right.crossProduct(forward);
}
bool WorldView::setAvatarPose(const std::string& owner,const AvatarPose* pose) {
    if(!avatarOwner_.empty()&&avatarOwner_!=owner)return false;
    if(!playerAvatar_)return false;
    if(pose){avatarOwner_=owner;playerAvatar_->setPose(*pose);}
    else{avatarOwner_.clear();playerAvatar_->setPose({});}
    updateCamera();return true;
}
}
