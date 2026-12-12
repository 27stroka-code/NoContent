#pragma once
#include <memory>
#include <cstdint>
namespace nc {
class WorldGIProfiler {
public:
    WorldGIProfiler();~WorldGIProfiler();
    void begin();void end();
    double gpuMs()const;double frameMs()const;
    std::uint64_t videoBytes()const;
    const char* backend()const;
private:struct State;std::unique_ptr<State> state_;
};
}
