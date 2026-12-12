#pragma once
namespace nc {
class WorldView;
struct ModRegistry;
struct RoomOptions;
void verifySessionWorld(WorldView& view,RoomOptions room,double sensitivity);
void verifyShadowStability(WorldView&,int frame);
void verifyStationaryJump(WorldView&,int frame);
// Executes against the game's actual scene/Jolt adapter before automatic gameplay smoke.
void verifyPhysics(WorldView& view);
void addPhysicsRenderFixtures(ModRegistry& mods);
void addLightingRenderFixtures(ModRegistry& mods);
void spawnPhysicsRenderFixtures(WorldView& view);
void verifyPhysicsRendering(WorldView& view);
void verifyRoomGraphics(WorldView& view);
void verifyContactEvents(WorldView& view);
void verifySandbox(WorldView& view);
void verifyUltrakill(WorldView& view);
}
