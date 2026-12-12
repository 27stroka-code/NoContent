#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace nc::modLocalization {
void configure(const std::filesystem::path& packageRoot, const std::string& language, bool enabled);
bool available();
// Presentation only. On a cache miss the original is shown while the worker translates.
std::string display(const std::string& authored);
std::uint64_t revision();
} // namespace nc::modLocalization
