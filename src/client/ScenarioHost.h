#pragma once
#include "ScenarioMedia.h"
#include <filesystem>
#include <memory>
#include <string>

namespace nc {
class World;

struct ScenarioStatus {
    std::string phase = "idle";
    std::string file;
    std::string runningFile;
    std::string diagnostic;
    unsigned ticks = 0;
};

class ScenarioHost {
public:
    explicit ScenarioHost(World& world);
    ~ScenarioHost();
    void setTools(std::filesystem::path directory);
    bool available() const;
    std::string example(const std::string& name) const;
    // A request snapshots the source. The compiler writes only to its working directory.
    std::string start(const std::string& owner, std::string file, std::string source);
    bool stop(const std::string& owner);
    const ScenarioStatus& status(const std::string& owner) const;
    void eraseOwner(const std::string& owner);
    bool active() const;
    void setMediaHost(const ScenarioMediaHost* media);
    bool worldClick(EntityId id);
    void fixedUpdate(double dt, Position playerFeet, Position look = {});
    bool transient(EntityId id) const;
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
