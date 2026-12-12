#pragma once
#include <map>

namespace doriax { class Scene; }

namespace nc::reflections {
struct Controls {
    unsigned divisor=1;
    bool requested=false;
};

inline std::map<const doriax::Scene*,Controls> scenes;

inline bool enabled(const doriax::Scene* scene) {
    const auto it=scenes.find(scene);
    return it==scenes.end()||it->second.requested;
}

inline unsigned divisor(const doriax::Scene* scene) {
    const auto it=scenes.find(scene);
    return it==scenes.end()?1:it->second.divisor;
}
}
