#pragma once
#include <cstdint>

namespace nc::diagnostics {
struct CrashRecord {
    std::uint32_t signature=0x4e434453, code=0, thread=0;
    std::uintptr_t address=0, exceptionPointers=0;
};
}
