#pragma once
#include <string>
namespace nc {
class WorldView;
void verifyPlayerAvatar(WorldView&);
void preparePlayerAvatarCapture(WorldView&,const std::string&);
}
