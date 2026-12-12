#pragma once
#include <cstdint>

namespace nc::physics {
// Version one reserves sixteen adjacent particle streams per server event.
// Zero is reserved by the particle renderer for its ambient random stream.
inline constexpr unsigned eventSchemaVersion = 1;
inline constexpr std::uint32_t presentationSeed(std::uint64_t sequence) {
    return static_cast<std::uint32_t>((sequence % 134217727u) * 16u + 1u);
}
} // namespace nc::physics
