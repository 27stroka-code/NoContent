#pragma once
#include "server/Spawn.h"
#include <string>
#include <optional>
namespace nc {
// Experimental v0 presentation contracts. Angles use degrees, distances metres.
struct CameraMode { std::string mode="player"; bool bodyControl=false; double speed=6; std::optional<Position> position,target; double distance=3.5; };
struct CameraState { std::string mode="player",owner; bool bodyControl=true; Position position,direction; };
struct AvatarPose {
    Position root,head,torso,leftArm,rightArm;
    double weight=1;
    double floorContact=0;
    double armRootWeight=1;
    double supportBias=0; // -1: left hand, +1: right hand
    double headFollowsTorso=0;
    double torsoBasePivot=0;
    double headPitchWeight=1;
    std::optional<double> bodyYaw;
    Position localOffset;
};
}
