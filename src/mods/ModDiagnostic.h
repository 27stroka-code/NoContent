#pragma once
#include <functional>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>

namespace nc {
struct ModDiagnostic {
    std::string modId, stage, type, message, file, cause;
    int line = 0;
    std::string traceback, sourceExcerpt, function;
};
using DiagnosticSink = std::function<void(const ModDiagnostic&)>;
inline std::string diagnosticJson(const ModDiagnostic& d) {
    auto quote = [](const std::string& value) {
        std::ostringstream out;
        out << '"';
        for (std::size_t i = 0; i < value.size(); ++i) {
            const auto c = static_cast<unsigned char>(value[i]);
            if (c >= 128) {
                // Lua errors are binary strings. Preserve valid UTF-8 and replace
                // invalid/truncated sequences rather than writing malformed JSONL.
                const std::size_t length = c >= 0xc2 && c <= 0xdf ? 2
                    : c >= 0xe0 && c <= 0xef ? 3 : c >= 0xf0 && c <= 0xf4 ? 4 : 0;
                bool valid = length && length <= value.size() - i;
                for (std::size_t j = 1; valid && j < length; ++j)
                    valid = (static_cast<unsigned char>(value[i + j]) & 0xc0) == 0x80;
                if (valid) {
                    const auto next = static_cast<unsigned char>(value[i + 1]);
                    valid = !(c == 0xe0 && next < 0xa0) && !(c == 0xed && next >= 0xa0)
                        && !(c == 0xf0 && next < 0x90) && !(c == 0xf4 && next > 0x8f);
                }
                if (valid) { out.write(value.data() + i, static_cast<std::streamsize>(length)); i += length - 1; }
                else out << "\\ufffd";
                continue;
            }
            if (c == '"' || c == '\\') out << '\\' << c;
            else if (c < 32) out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << unsigned(c);
            else out << c;
        }
        out << '"';
        return out.str();
    };
    return "{\"mod_id\":" + quote(d.modId) + ",\"stage\":" + quote(d.stage)
        + ",\"type\":" + quote(d.type) + ",\"message\":" + quote(d.message)
        + ",\"file\":" + quote(d.file) + ",\"line\":" + std::to_string(d.line)
        + ",\"cause\":" + quote(d.cause) + ",\"traceback\":" + quote(d.traceback) + ",\"function\":" + quote(d.function) + ",\"source_excerpt\":" + quote(d.sourceExcerpt) + ",\"disabled\":true}";
}
// Resource failures are recoverable at the application/mod boundary; engine failures are not.
class ModResourceError : public std::runtime_error {
public:
    std::string modId, file;
    ModResourceError(std::string id, std::string path, const std::string& reason)
        : std::runtime_error(reason), modId(std::move(id)), file(std::move(path)) {}
};
}
