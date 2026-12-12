#pragma once
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <vector>
namespace nc {
// Only sampled by the opt-in isolated native test path, never normal gameplay.
struct NativeSessionMetrics {
    std::chrono::steady_clock::time_point previous{};
    std::vector<double> frameMs;
    std::size_t peakBodies = 0;
    void frame(std::size_t bodies) {
        const auto now = std::chrono::steady_clock::now();
        peakBodies = std::max(peakBodies, bodies);
        if (previous.time_since_epoch().count() && frameMs.size() < 6000)
            frameMs.push_back(std::chrono::duration<double, std::milli>(now - previous).count());
        previous = now;
    }
    void save(const std::filesystem::path &path) const {
        if (frameMs.empty())
            return;
        auto sorted = frameMs;
        std::sort(sorted.begin(), sorted.end());
        double total = 0;
        for (auto ms : frameMs)
            total += ms;
        std::ofstream(path) << "frames=" << frameMs.size()
                            << "\naverage_fps=" << 1000 * frameMs.size() / total
                            << "\nframe_median_ms=" << sorted[sorted.size() / 2]
                            << "\nframe_p95_ms=" << sorted[(sorted.size() - 1) * 95 / 100]
                            << "\nframe_max_ms=" << sorted.back() << "\npeak_bodies=" << peakBodies << '\n';
    }
};
inline NativeSessionMetrics &nativeSessionMetrics() {
    static NativeSessionMetrics metrics;
    return metrics;
}
} // namespace nc
