#pragma once
#include <filesystem>
#include <string>
#include "json.hpp"

namespace nc::diagnostics {
using Json=nlohmann::json;
std::string utc(std::int64_t milliseconds);
std::int64_t nowMs();
Json loadJson(const std::filesystem::path& path);
Json loadTimeline(const std::filesystem::path& session,unsigned limit);
void sortTimeline(Json& timeline);
void writeJson(const std::filesystem::path& path,const Json& data);
void writeReport(const std::filesystem::path& stem,const Json& report);
Json publicReport(const Json& report);
}
