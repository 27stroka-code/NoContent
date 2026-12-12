#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace nc {
class ModFileSystem : public std::enable_shared_from_this<ModFileSystem> {
public:
    virtual ~ModFileSystem() = default;
    virtual bool exists(const std::string& relativePath) const = 0;
    virtual std::vector<std::uint8_t> readBytes(const std::string& relativePath) const = 0;
    virtual std::vector<std::string> files() const = 0;
    virtual const std::string& source() const = 0;
    virtual bool editable() const { return false; }

    static std::shared_ptr<const ModFileSystem> fromDirectory(const std::filesystem::path& root);
};

class ZipArchive;
class ZipArchive {
public:
    explicit ZipArchive(const std::filesystem::path& path);
    ~ZipArchive();
    ZipArchive(const ZipArchive&) = delete;
    ZipArchive& operator=(const ZipArchive&) = delete;
    std::vector<std::string> files() const;
    bool contains(const std::string& relativePath) const;
    std::vector<std::uint8_t> readBytes(const std::string& relativePath) const;
    const std::string& source() const;
private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
std::shared_ptr<ZipArchive> openZipArchive(const std::filesystem::path& path);
std::shared_ptr<const ModFileSystem> zipModRoot(
    const std::shared_ptr<ZipArchive>& archive, const std::string& prefix);
}
