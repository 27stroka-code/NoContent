#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace nc {
struct SessionFileEntry { std::string name,kind; std::uintmax_t size=0; };
struct SessionText { std::string text,revision; };
// A reusable per-mod directory in the active session. No OS paths or shell are
// exposed to Lua. All operations anchor native handles and reject links.
class SessionFiles {
public:
    static constexpr std::size_t maxText=128*1024;
    void setSession(std::filesystem::path directory){session_=directory.empty()?std::filesystem::path{}:std::filesystem::absolute(directory).lexically_normal();}
    bool available()const{return !session_.empty();}
    std::vector<SessionFileEntry> list(const std::string& owner,const std::string& path)const;
    SessionText read(const std::string& owner,const std::string& path)const;
    std::string write(const std::string& owner,const std::string& path,const std::string& text,const std::string* expected=nullptr)const;
    void mkdir(const std::string& owner,const std::string& path)const;
    void rename(const std::string& owner,const std::string& path,const std::string& target)const;
    void remove(const std::string& owner,const std::string& path)const;
    // Host-only session deletion. Never exposed to Lua.
    static void eraseDirectory(const std::filesystem::path& directory);
private:
    std::filesystem::path session_;
};
}
