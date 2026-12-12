#pragma once
#include "server/Spawn.h"
#include <cstdint>
#include <functional>
#include <vector>

namespace nc {
// Coordinates are metres in the owning entity's local XY plane.
struct ScenarioRect {
    float left, bottom, right, top;
    std::uint32_t rgb;
};

struct ScenarioMediaHost {
    std::function<bool(EntityId,int,const std::vector<ScenarioRect>&)> rectangles;
    std::function<bool(EntityId,int,const std::vector<float>&)> playPcm;
    std::function<double(EntityId)> position;
    std::function<void(EntityId)> stop;
    std::function<void(EntityId)> erase;
};
}
