#pragma once
namespace nc {
class WorldView;
void prepareGraphicsCapture(WorldView& view);
void prepareLightingCapture(WorldView& view,bool shadows,double bias);
void updateLightingCaptureCamera(WorldView& view);
void queueGraphicsCapture();
bool graphicsCaptureSucceeded();
}
