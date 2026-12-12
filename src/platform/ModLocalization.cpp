#include "ModLocalization.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <regex>
#include <thread>
#include <unordered_map>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace nc::modLocalization {
namespace {
using namespace std::chrono_literals;
constexpr std::size_t queueLimit = 256, cacheLimit = 4096, sourceLimit = 1600;

bool needsTranslation(const std::string& s, bool russian) {
    if (s.empty() || s.size() > sourceLimit) return false;
    unsigned latin = 0, cyrillic = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) ++latin;
        else if (i + 1 < s.size() && (c == 0xd0 || c == 0xd1)) {
            const auto next = static_cast<unsigned char>(s[i + 1]);
            if ((c == 0xd0 && (next == 0x81 || (next >= 0x90 && next <= 0xbf))) ||
                (c == 0xd1 && ((next >= 0x80 && next <= 0x8f) || next == 0x91))) ++cyrillic;
            ++i;
        }
    }
    return russian ? latin >= 2 && latin > cyrillic * 2 : cyrillic >= 2 && cyrillic > latin / 2;
}
struct Template {
    std::string format;
    std::vector<std::string> numbers;
};
Template makeTemplate(const std::string& text) {
    // Preserve values and avoid generating a separate request for every FPS/position update.
    static const std::regex number(R"((?:[0-9]+(?:[.,][0-9]+)?))");
    Template result;
    std::size_t end = 0;
    for (std::sregex_iterator i(text.begin(), text.end(), number), last; i != last; ++i) {
        const auto start = std::size_t(i->position());
        if (start && ((text[start - 1] >= 'A' && text[start - 1] <= 'Z') ||
                      (text[start - 1] >= 'a' && text[start - 1] <= 'z') ||
                      text[start - 1] == '_' || text[start - 1] == '#')) continue;
        result.format.append(text, end, start - end);
        result.format += "\x1f" + std::to_string(result.numbers.size()) + "\x1f";
        result.numbers.push_back(i->str());
        end = start + std::size_t(i->length());
    }
    result.format.append(text, end);
    return result;
}
std::string restore(std::string copy, const std::vector<std::string>& values, const std::string& fallback) {
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto marker = "\x1f" + std::to_string(i) + "\x1f";
        const auto at = copy.find(marker);
        if (at == std::string::npos || copy.find(marker, at + marker.size()) != std::string::npos) return fallback;
        copy.replace(at, marker.size(), values[i]);
    }
    return copy.find('\x1f') == std::string::npos ? copy : fallback;
}
std::string hex(const std::string& s) {
    std::string result;
    result.reserve(s.size() * 2);
    constexpr char digits[] = "0123456789abcdef";
    for (auto c : s) {
        const auto byte = static_cast<unsigned char>(c);
        result.push_back(digits[byte >> 4]);
        result.push_back(digits[byte & 15]);
    }
    return result;
}
std::string unhex(const std::string& s) {
    if (s.size() % 2 != 0) return {};
    std::string result;
    auto value = [](char c) { return c >= '0' && c <= '9' ? int(c - '0') :
                                   c >= 'a' && c <= 'f' ? int(c - 'a' + 10) : -1; };
    for (std::size_t i = 0; i < s.size(); i += 2) {
        const int a = value(s[i]), b = value(s[i + 1]);
        if (a < 0 || b < 0) return {};
        result.push_back(char(a * 16 + b));
    }
    return result;
}

#ifdef _WIN32
class Handle {
public:
    HANDLE value = nullptr;
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { reset(); }
    void reset() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); value = nullptr; }
};
class TranslatorProcess {
    Handle process_, input_, output_;
public:
    ~TranslatorProcess() {
        input_.reset();
        if (process_.value && WaitForSingleObject(process_.value, 30) == WAIT_TIMEOUT)
            TerminateProcess(process_.value, 0);
    }
    bool launch(const std::filesystem::path& root) {
        SECURITY_ATTRIBUTES permissions{sizeof(permissions), nullptr, TRUE};
        Handle childIn, childOut, errors;
        if (!CreatePipe(&childIn.value, &input_.value, &permissions, 8192) ||
            !CreatePipe(&output_.value, &childOut.value, &permissions, 8192) ||
            !SetHandleInformation(input_.value, HANDLE_FLAG_INHERIT, 0) ||
            !SetHandleInformation(output_.value, HANDLE_FLAG_INHERIT, 0)) return false;
        errors.value = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &permissions, OPEN_EXISTING, 0, nullptr);
        if (errors.value == INVALID_HANDLE_VALUE) return false;
        const auto exe = root / "python/python.exe";
        std::wstring command = L"\"" + exe.wstring() + L"\" -I -B -u \"" + (root / "worker.py").wstring() + L"\"";
        SIZE_T bytes = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
        if (!bytes) return false;
        std::vector<unsigned char> attributes(bytes);
        auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        if (!InitializeProcThreadAttributeList(list, 1, 0, &bytes)) return false;
        HANDLE handles[] = {childIn.value, childOut.value, errors.value};
        const bool assigned = UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                                        handles, sizeof(handles), nullptr, nullptr) != FALSE;
        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = childIn.value;
        startup.StartupInfo.hStdOutput = childOut.value;
        startup.StartupInfo.hStdError = errors.value;
        startup.lpAttributeList = list;
        PROCESS_INFORMATION child{};
        const bool started = assigned && CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE,
                            CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, root.c_str(), &startup.StartupInfo, &child);
        DeleteProcThreadAttributeList(list);
        if (!started) return false;
        process_.value = child.hProcess;
        CloseHandle(child.hThread);
        return true;
    }
    bool ask(const std::string& key, const std::atomic<bool>& stop, std::string& result) {
        const auto input = key.substr(0, 2) + " " + hex(key.substr(2)) + "\n";
        DWORD written = 0;
        if (!WriteFile(input_.value, input.data(), DWORD(input.size()), &written, nullptr) ||
            written != input.size()) return false;
        std::string output;
        auto end = std::chrono::steady_clock::now() + 12s;
        while (!stop && std::chrono::steady_clock::now() < end) {
            DWORD available = 0;
            if (!PeekNamedPipe(output_.value, nullptr, 0, nullptr, &available, nullptr)) return false;
            if (!available) { std::this_thread::sleep_for(8ms); continue; }
            char buffer[4096];
            DWORD count = 0;
            if (!ReadFile(output_.value, buffer, std::min<DWORD>(available, sizeof(buffer)), &count, nullptr))
                return false;
            output.append(buffer, count);
            if (output.size() > 16000) return false;
            const auto newline = output.find('\n');
            if (newline != std::string::npos) {
                if (newline && output[newline - 1] == '\r') output.resize(newline - 1);
                else output.resize(newline);
                result = unhex(output);
                return true;
            }
        }
        return false;
    }
};
#endif

struct Service {
    std::mutex lock;
    std::condition_variable wake;
    std::filesystem::path runtime;
    std::string language = "en";
    bool installed = false, enabled = false, failed = false;
    std::atomic<bool> stop{false};
    std::atomic<std::uint64_t> generation{0};
    std::unordered_map<std::string, std::string> cache;
    std::deque<std::string> pending, completed;
    std::thread worker;
    ~Service() {
        {
            std::lock_guard<std::mutex> guard(lock);
            stop = true;
        }
        wake.notify_one();
        if (worker.joinable()) worker.join();
    }
#ifdef _WIN32
    void run(std::filesystem::path path) {
        TranslatorProcess helper;
        bool good = helper.launch(path);
        while (good && !stop) {
            std::string key;
            {
                std::unique_lock<std::mutex> guard(lock);
                wake.wait(guard, [&] { return stop || !pending.empty(); });
                if (stop) return;
                key = std::move(pending.front());
                pending.pop_front();
            }
            std::string translated;
            good = helper.ask(key, stop, translated);
            if (good) {
                std::lock_guard<std::mutex> guard(lock);
                cache[key] = translated.empty() ? key.substr(2) : std::move(translated);
                completed.push_back(std::move(key));
                if (completed.size() > cacheLimit) {
                    cache.erase(completed.front());
                    completed.pop_front();
                }
                ++generation;
            }
        }
        std::lock_guard<std::mutex> guard(lock);
        failed = true;
        pending.clear();
        ++generation;
    }
#endif
};
Service& service() { static Service s; return s; }
} // namespace

void configure(const std::filesystem::path& root, const std::string& language, bool enabled) {
    auto& s = service();
    std::lock_guard<std::mutex> guard(s.lock);
    if (s.runtime.empty()) {
        s.runtime = root / "localization";
#ifdef _WIN32
        std::error_code error;
        s.installed = std::filesystem::is_regular_file(s.runtime / "python/python.exe", error) &&
            std::filesystem::is_regular_file(s.runtime / "worker.py", error) &&
            std::filesystem::is_regular_file(s.runtime / "models/en_ru/model/model.bin", error) &&
            std::filesystem::is_regular_file(s.runtime / "models/ru_en/model/model.bin", error);
#endif
    }
    const std::string target = language == "ru" ? "ru" : "en";
    if (s.language == target && s.enabled == enabled) return;
    for (const auto& key : s.pending) s.cache.erase(key);
    s.pending.clear();
    s.language = target;
    s.enabled = enabled;
    ++s.generation;
}
bool available() {
    auto& s = service();
    std::lock_guard<std::mutex> guard(s.lock);
    return s.installed && !s.failed;
}
std::string display(const std::string& text) {
    auto& s = service();
    std::lock_guard<std::mutex> guard(s.lock);
    if (!s.enabled || !s.installed || s.failed || !needsTranslation(text, s.language == "ru") ||
        text.find('\x1f') != std::string::npos) return text;
    auto item = makeTemplate(text);
    const auto key = s.language + item.format;
    if (const auto found = s.cache.find(key); found != s.cache.end())
        return found->second.empty() ? text : restore(found->second, item.numbers, text);
#ifdef _WIN32
    if (s.pending.size() >= queueLimit || item.format.size() > 2000) return text;
    s.cache.emplace(key, "");
    s.pending.push_back(key);
    if (!s.worker.joinable()) s.worker = std::thread([&s, path = s.runtime] { s.run(path); });
    s.wake.notify_one();
#endif
    return text;
}
std::uint64_t revision() { return service().generation.load(); }
} // namespace nc::modLocalization
