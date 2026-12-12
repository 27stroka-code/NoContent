#pragma once
#include "client/Workspace.h"
#include <memory>

namespace doriax {class Scene;}
namespace nc {
class BrowserWorkspace {
public:
    BrowserWorkspace(Workspace& workspace, World& world, doriax::Scene& scene);
    ~BrowserWorkspace();
    void update();
    bool available()const;
    enum class Control { none, back, forward, reload, address, go, close };
    std::string pageStatus() const;
    const std::string& pageUrl() const;
    static Position controlOffset(Position size, Control control);
    static Position pageOffset(Position size, int x, int y);
    static constexpr const char* owner="@browser";
    static constexpr const char* modId="your_browser";
    static constexpr const char* prefab="nocontent_builtin.browser_panel";
    static constexpr Position panelSize{1.78,1.08,.07};
    static bool supported();
    static PhysicsProperties panelPhysics();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
