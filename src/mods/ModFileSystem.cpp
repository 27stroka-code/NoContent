#include "ModFileSystem.h"
#include "miniz.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <stdexcept>
#include <unordered_map>

namespace nc {
namespace {
constexpr std::uint64_t maxArchiveBytes = 128ull * 1024 * 1024;
constexpr std::uint64_t maxFileBytes = 64ull * 1024 * 1024;
constexpr std::uint64_t maxExpandedBytes = 512ull * 1024 * 1024;
constexpr std::size_t maxEntries = 8192;
constexpr std::uint64_t maxCompressionRatio = 200;

std::string lowerAscii(std::string value) {
    for (char& c : value) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return value;
}

bool normalizeArchivePath(std::string& path, bool directory = false) {
    if (path.empty() || path.front() == '/' || path.front() == '\\'
        || path.find('\\') != std::string::npos || path.find(':') != std::string::npos ||
        path.find('\0') != std::string::npos) return false;
    if (directory && !path.empty() && path.back() == '/') path.pop_back();
    if (path.empty()) return false;
    std::size_t start = 0;
    while (start < path.size()) {
        const auto end = path.find('/', start);
        const auto segment = path.substr(start, end == std::string::npos ? end : end - start);
        if (segment.empty() || segment == "." || segment == "..") return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}

class DirectoryModFiles final : public ModFileSystem {
public:
    explicit DirectoryModFiles(const std::filesystem::path& root) {
        std::error_code ec;
        const auto status = std::filesystem::symlink_status(root, ec);
        if (ec || !std::filesystem::is_directory(status) || std::filesystem::is_symlink(status))
            throw std::runtime_error("invalid_mod_directory: " + root.u8string());
        root_ = std::filesystem::canonical(root, ec);
        if (ec) throw std::runtime_error("mod_directory_unavailable: " + root.u8string());
        source_ = root_.u8string();
        std::uint64_t total = 0;
        for (std::filesystem::recursive_directory_iterator it(root_), end; it != end; ++it) {
            const auto entryStatus = it->symlink_status(ec);
            if (ec) throw std::runtime_error("mod_file_stat_failed: " + it->path().u8string());
            if (std::filesystem::is_symlink(entryStatus))
                throw std::runtime_error("mod_symlink_forbidden: " + it->path().u8string());
            if (!std::filesystem::is_regular_file(entryStatus)) continue;
            const auto relative = std::filesystem::relative(it->path(), root_, ec);
            if (ec) throw std::runtime_error("mod_path_failed: " + it->path().u8string());
            const auto key = relative.generic_u8string();
            std::string normalized = key;
            if (!normalizeArchivePath(normalized)) throw std::runtime_error("invalid_mod_path: " + key);
            const auto bytes = it->file_size(ec);
            if (ec || bytes > maxFileBytes) throw std::runtime_error("mod_file_limit: " + key);
            total += bytes;
            if (total > maxExpandedBytes || files_.size() >= maxEntries)
                throw std::runtime_error("mod_directory_limit");
            if (!folded_.emplace(lowerAscii(normalized), normalized).second)
                throw std::runtime_error("duplicate_mod_path: " + normalized);
            files_.push_back(std::move(normalized));
        }
        std::sort(files_.begin(), files_.end());
    }

    bool exists(const std::string& path) const override { return folded_.count(lowerAscii(path)) != 0; }
    std::vector<std::uint8_t> readBytes(const std::string& path) const override {
        const auto found = folded_.find(lowerAscii(path));
        if (found == folded_.end()) throw std::runtime_error("missing_mod_file: " + path);
        const auto full = root_ / std::filesystem::u8path(found->second);
        std::error_code ec;
        const auto status = std::filesystem::symlink_status(full, ec);
        if (ec || std::filesystem::is_symlink(status) || !std::filesystem::is_regular_file(status))
            throw std::runtime_error("invalid_mod_file: " + path);
        const auto size = std::filesystem::file_size(full, ec);
        if (ec || size > maxFileBytes) throw std::runtime_error("mod_file_limit: " + path);
        std::ifstream stream(full, std::ios::binary);
        if (!stream) throw std::runtime_error("mod_file_read_failed: " + path);
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
        if (size && !stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size)))
            throw std::runtime_error("mod_file_read_failed: " + path);
        return bytes;
    }
    std::vector<std::string> files() const override { return files_; }
    const std::string& source() const override { return source_; }
    bool editable() const override { return true; }

private:
    std::filesystem::path root_;
    std::string source_;
    std::vector<std::string> files_;
    std::unordered_map<std::string, std::string> folded_;
};
}

class ZipArchive::Impl {
public:
    explicit Impl(const std::filesystem::path& path) : source(path.u8string()) {
        std::error_code ec;
        const auto size = std::filesystem::file_size(path, ec);
        if (ec || size == 0 || size > maxArchiveBytes) throw std::runtime_error("zip_archive_limit: " + source);
        std::ifstream stream(path, std::ios::binary);
        if (!stream) throw std::runtime_error("zip_archive_read_failed: " + source);
        bytes.resize(static_cast<std::size_t>(size));
        if (!stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size)))
            throw std::runtime_error("zip_archive_read_failed: " + source);
        if (!mz_zip_reader_init_mem(&zip, bytes.data(), bytes.size(), 0))
            throw std::runtime_error("invalid_zip_archive: " + source);
        initialized = true;
        try { index(); } catch (...) { mz_zip_reader_end(&zip); initialized = false; throw; }
    }
    ~Impl() { if (initialized) mz_zip_reader_end(&zip); }

    void index() {
        const auto count = mz_zip_reader_get_num_files(&zip);
        if (!count || count > maxEntries) throw std::runtime_error("zip_entry_limit: " + source);
        std::uint64_t totalExpanded = 0;
        std::unordered_map<std::string, bool> allNames;
        for (mz_uint i = 0; i < count; ++i) {
            mz_zip_archive_file_stat stat{};
            if (!mz_zip_reader_file_stat(&zip, i, &stat)) throw std::runtime_error("zip_index_failed: " + source);
            if (stat.m_is_encrypted || !stat.m_is_supported)
                throw std::runtime_error("zip_entry_unsupported: " + source + "!" + stat.m_filename);
            // Unix symlink entries must not be treated as ordinary files.
            const auto unixMode = (stat.m_external_attr >> 16) & 0170000u;
            if (unixMode == 0120000u)
                throw std::runtime_error(std::string("zip_symlink_forbidden: ") + stat.m_filename);
            std::string name(stat.m_filename);
            if (!normalizeArchivePath(name, stat.m_is_directory != 0))
                throw std::runtime_error(std::string("zip_path_forbidden: ") + stat.m_filename);
            if (!allNames.emplace(lowerAscii(name), stat.m_is_directory != 0).second)
                throw std::runtime_error("zip_duplicate_path: " + name);
            if (stat.m_is_directory) continue;
            if (stat.m_uncomp_size > maxFileBytes || stat.m_comp_size > maxArchiveBytes)
                throw std::runtime_error("zip_file_limit: " + name);
            if (stat.m_uncomp_size && (!stat.m_comp_size
                || stat.m_uncomp_size > stat.m_comp_size * maxCompressionRatio))
                throw std::runtime_error("zip_compression_ratio_limit: " + name);
            totalExpanded += stat.m_uncomp_size;
            if (totalExpanded > maxExpandedBytes) throw std::runtime_error("zip_expanded_size_limit: " + source);
            entries.emplace(lowerAscii(name), i);
            files.push_back(std::move(name));
        }
        std::sort(files.begin(), files.end());
    }

    std::vector<std::uint8_t> read(const std::string& path) const {
        const auto it = entries.find(lowerAscii(path));
        if (it == entries.end()) throw std::runtime_error("missing_mod_file: " + path);
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(const_cast<mz_zip_archive*>(&zip), it->second, &stat)
            || stat.m_uncomp_size > maxFileBytes) throw std::runtime_error("zip_file_limit: " + path);
        std::vector<std::uint8_t> result(static_cast<std::size_t>(stat.m_uncomp_size));
        if (!result.empty() && !mz_zip_reader_extract_to_mem(const_cast<mz_zip_archive*>(&zip), it->second,
            result.data(), result.size(), 0)) throw std::runtime_error("zip_extract_failed: " + path);
        return result;
    }

    std::vector<std::uint8_t> bytes;
    mutable mz_zip_archive zip{};
    bool initialized = false;
    std::string source;
    std::map<std::string, mz_uint> entries;
    std::vector<std::string> files;
};

ZipArchive::ZipArchive(const std::filesystem::path& path) : impl_(std::make_unique<Impl>(path)) {}
ZipArchive::~ZipArchive() = default;
std::vector<std::string> ZipArchive::files() const { return impl_->files; }
bool ZipArchive::contains(const std::string& path) const { return impl_->entries.count(lowerAscii(path)) != 0; }
std::vector<std::uint8_t> ZipArchive::readBytes(const std::string& path) const { return impl_->read(path); }
const std::string& ZipArchive::source() const { return impl_->source; }

namespace {
class ZipModFiles final : public ModFileSystem {
public:
    ZipModFiles(std::shared_ptr<ZipArchive> archive, std::string prefix)
        : archive_(std::move(archive)), prefix_(std::move(prefix)), source_(archive_->source() + "!/" + prefix_) {
        if (!prefix_.empty() && prefix_.back() != '/') prefix_.push_back('/');
        source_ = archive_->source() + "!/" + prefix_;
    }
    bool exists(const std::string& path) const override {
        std::string normalized = path;
        return normalizeArchivePath(normalized) && archive_->contains(prefix_ + normalized);
    }
    std::vector<std::uint8_t> readBytes(const std::string& path) const override {
        std::string normalized = path;
        if (!normalizeArchivePath(normalized)) throw std::runtime_error("invalid_mod_path: " + path);
        return archive_->readBytes(prefix_ + normalized);
    }
    std::vector<std::string> files() const override {
        std::vector<std::string> result;
        const auto foldedPrefix = lowerAscii(prefix_);
        for (const auto& file : archive_->files())
            if (lowerAscii(file).rfind(foldedPrefix, 0) == 0) result.push_back(file.substr(prefix_.size()));
        return result;
    }
    const std::string& source() const override { return source_; }
private:
    std::shared_ptr<ZipArchive> archive_;
    std::string prefix_;
    std::string source_;
};
}

std::shared_ptr<const ModFileSystem> ModFileSystem::fromDirectory(const std::filesystem::path& root) {
    return std::make_shared<DirectoryModFiles>(root);
}
std::shared_ptr<ZipArchive> openZipArchive(const std::filesystem::path& path) {
    return std::make_shared<ZipArchive>(path);
}
std::shared_ptr<const ModFileSystem> zipModRoot(
    const std::shared_ptr<ZipArchive>& archive, const std::string& prefix) {
    return std::make_shared<ZipModFiles>(archive, prefix);
}
}
