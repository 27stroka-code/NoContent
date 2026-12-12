#pragma once
#include "client/ScenarioMedia.h"
#include <memory>

namespace doriax { class Scene; }
namespace nc {
class World;
class ScenarioMediaView {
public:
    ScenarioMediaView(doriax::Scene&,const World&);
    ~ScenarioMediaView();
    ScenarioMediaHost host();
    void sync();
    bool ready() const;
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
