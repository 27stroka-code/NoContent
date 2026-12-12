#pragma once
#include "Diagnostics.h"

namespace nc::diagnostics {
void armWatcher(const Options& options,const std::filesystem::path& session) noexcept;
void openReport(const Options& options,const std::filesystem::path& text) noexcept;
void consoleLine(Level level,std::string_view line) noexcept;
unsigned processId() noexcept;
void recordHost() noexcept;
std::uint64_t workingSet() noexcept;
}
