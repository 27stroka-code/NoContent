#pragma once
#include "mods/ModRegistry.h"
namespace nc {
class WorldView;class ClientBridge;class Workspace;class World;
void addWorkspaceFixtures(ModRegistry& mods);
void verifyWorkspaceUI(ClientBridge& client);
void verifyWorkspaceNativeDock(ClientBridge& client);
void verifyBrowserNative(Workspace& workspace, const World& world, const WorldView& view, int frame);
void workspaceNativeClick(double x,double y);
void verifyWorkspacePhysics(WorldView& view,Workspace& workspace);
void verifyWorkspaceCleanup(WorldView& view);
}
