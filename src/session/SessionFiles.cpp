#include "SessionFiles.h"
#include "client/TextBuffer.h"
#include <algorithm>
#include <atomic>
#include <sstream>
#include <stdexcept>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <cerrno>
#endif

namespace nc { namespace {
namespace fs=std::filesystem;
void require(bool value,const char* error){if(!value)throw std::runtime_error(error);}
std::vector<std::string> parts(const std::string& path,bool empty=true){
    require(path.size()<=1024&&validTextUtf8(path,false),"invalid_path");std::vector<std::string> out;
    if(path.empty()){require(empty,"root_operation_forbidden");return out;}
    std::size_t p=0;while(p<=path.size()){
        auto e=path.find('/',p);auto s=path.substr(p,e==std::string::npos?e:e-p);
        require(!s.empty()&&s!="."&&s!=".."&&s.size()<=120&&s.find_first_of("\\:*?\"<>|")==std::string::npos&&s.back()!='.'&&s.back()!=' ',"invalid_path");
        auto base=s.substr(0,s.find('.'));for(auto& c:base)if(c>='a'&&c<='z')c-=32;
        require(base!="CON"&&base!="PRN"&&base!="AUX"&&base!="NUL"&&!(base.size()==4&&(base.substr(0,3)=="COM"||base.substr(0,3)=="LPT")&&base[3]>='0'&&base[3]<='9'),"invalid_path");
        out.push_back(s);require(out.size()<=16,"path_depth_limit");if(e==std::string::npos)break;p=e+1;
    }return out;
}
std::string revision(const std::string& s){std::uint64_t hash=14695981039346656037ull;for(unsigned char c:s){hash^=c;hash*=1099511628211ull;}std::ostringstream o;o<<std::hex<<hash<<'-'<<s.size();return o.str();}
#ifdef _WIN32
using Native=HANDLE;const Native invalid=INVALID_HANDLE_VALUE;
// Extended paths disable DOS name interpretation and support the documented
// relative-path limit beyond MAX_PATH. Directory handles still pin every parent.
std::wstring wide(const fs::path& path){auto s=path.wstring();if(s.rfind(L"\\\\?\\",0)==0)return s;if(s.rfind(L"\\\\",0)==0)return L"\\\\?\\UNC\\"+s.substr(2);return L"\\\\?\\"+s;}
void close(Native h){if(h!=invalid)CloseHandle(h);}
struct Info {bool directory=false,blocked=false;std::uintmax_t size=0;};
Info info(Native h){BY_HANDLE_FILE_INFORMATION i{};require(GetFileInformationByHandle(h,&i)!=0,"stat_failed");return {bool(i.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY),bool(i.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||i.nNumberOfLinks>1,(std::uintmax_t(i.nFileSizeHigh)<<32)|i.nFileSizeLow};}
Native openDirectory(const fs::path& path){auto h=CreateFileW(wide(path).c_str(),FILE_LIST_DIRECTORY|FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);require(h!=invalid,"directory_unavailable");try{auto i=info(h);require(i.directory&&!i.blocked,"links_forbidden");return h;}catch(...){close(h);throw;}}
#else
using Native=int;const Native invalid=-1;
void close(Native h){if(h!=invalid)::close(h);}
struct Info {bool directory=false,blocked=false;std::uintmax_t size=0;};
Info info(Native h){struct stat i{};require(fstat(h,&i)==0,"stat_failed");return {bool(S_ISDIR(i.st_mode)),!(S_ISREG(i.st_mode)||S_ISDIR(i.st_mode))||(S_ISREG(i.st_mode)&&i.st_nlink>1),std::uintmax_t(i.st_size)};}
Native openDirectoryAt(Native parent,const fs::path& name){auto h=openat(parent,name.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);require(h!=invalid,"directory_unavailable_or_link");return h;}
#endif
struct Handle {Native h=invalid;explicit Handle(Native value):h(value){}~Handle(){close(h);}Handle(const Handle&)=delete;Handle& operator=(const Handle&)=delete;};
struct Directory {
    fs::path path;std::vector<Native> handles;
    explicit Directory(const fs::path& absolute){
        require(absolute.is_absolute(),"invalid_session_root");path=absolute.root_path();
        try{
#ifdef _WIN32
            handles.push_back(openDirectory(path));
#else
            handles.push_back(openDirectoryAt(AT_FDCWD,path));
#endif
            for(const auto& component:absolute.relative_path())descend(component,false);
        }catch(...){for(auto h:handles)close(h);throw;}
    }
    Directory(const Directory&)=delete;Directory& operator=(const Directory&)=delete;
    ~Directory(){for(auto it=handles.rbegin();it!=handles.rend();++it)close(*it);}
    Native native()const{return handles.back();}
    void descend(const fs::path& name,bool create){
        auto target=path/name;
#ifdef _WIN32
        if(create&&!CreateDirectoryW(wide(target).c_str(),nullptr))require(GetLastError()==ERROR_ALREADY_EXISTS,"mkdir_failed");
        auto h=openDirectory(target);
#else
        if(create&&mkdirat(native(),name.c_str(),0700)!=0)require(errno==EEXIST,"mkdir_failed");
        auto h=openDirectoryAt(native(),name);
#endif
        handles.push_back(h);path=std::move(target);
    }
    Native file(const std::string& name)const{
#ifdef _WIN32
        auto h=CreateFileW(wide(path/fs::u8path(name)).c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
#else
        auto h=openat(native(),name.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
#endif
        require(h!=invalid,"file_unavailable_or_link");try{auto i=info(h);require(!i.blocked&&!i.directory,"regular_unlinked_file_required");return h;}catch(...){close(h);throw;}
    }
    bool exists(const std::string& name)const{
#ifdef _WIN32
        auto attr=GetFileAttributesW(wide(path/fs::u8path(name)).c_str());if(attr!=INVALID_FILE_ATTRIBUTES)return true;auto e=GetLastError();require(e==ERROR_FILE_NOT_FOUND||e==ERROR_PATH_NOT_FOUND,"stat_failed");return false;
#else
        struct stat i{};if(fstatat(native(),name.c_str(),&i,AT_SYMLINK_NOFOLLOW)==0)return true;require(errno==ENOENT,"stat_failed");return false;
#endif
    }
    Info childInfo(const std::string& name)const{
#ifdef _WIN32
        Handle h(CreateFileW(wide(path/fs::u8path(name)).c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,nullptr));require(h.h!=invalid,"stat_failed");return info(h.h);
#else
        struct stat i{};require(fstatat(native(),name.c_str(),&i,AT_SYMLINK_NOFOLLOW)==0,"stat_failed");return {bool(S_ISDIR(i.st_mode)),!(S_ISREG(i.st_mode)||S_ISDIR(i.st_mode))||(S_ISREG(i.st_mode)&&i.st_nlink>1),std::uintmax_t(i.st_size)};
#endif
    }
    std::vector<SessionFileEntry> entries()const{
        std::vector<SessionFileEntry> out;
        auto add=[&](const std::string& n){if(n=="."||n=="..")return;require(out.size()<1024,"directory_entry_limit");auto i=childInfo(n);bool valid=true;try{parts(n,false);}catch(...){valid=false;}out.push_back({n,i.blocked||!valid?"blocked":i.directory?"directory":"file",i.size});};
#ifdef _WIN32
        WIN32_FIND_DATAW item{};auto search=FindFirstFileW(wide(path/L"*").c_str(),&item);if(search==INVALID_HANDLE_VALUE){require(GetLastError()==ERROR_FILE_NOT_FOUND,"list_failed");return out;}
        try{do{add(fs::path(item.cFileName).u8string());}while(FindNextFileW(search,&item));require(GetLastError()==ERROR_NO_MORE_FILES,"list_failed");}catch(...){FindClose(search);throw;}FindClose(search);
#else
        auto fd=openat(native(),".",O_RDONLY|O_DIRECTORY|O_CLOEXEC);require(fd>=0,"list_failed");auto dir=fdopendir(fd);if(!dir){::close(fd);throw std::runtime_error("list_failed");}try{while(true){errno=0;auto item=readdir(dir);if(!item){require(errno==0,"list_failed");break;}add(item->d_name);}}catch(...){closedir(dir);throw;}closedir(dir);
#endif
        std::sort(out.begin(),out.end(),[](auto& a,auto& b){if((a.kind=="directory")!=(b.kind=="directory"))return a.kind=="directory";return a.name<b.name;});return out;
    }
};
void mount(Directory& directory,const std::string& owner,const std::string& path,bool parent){
    auto ownerParts=parts(owner,false);require(ownerParts.size()==1,"invalid_owner");directory.descend(fs::u8path(owner),true);auto names=parts(path,!parent);for(std::size_t i=0;i<names.size()-(parent?1:0);++i)directory.descend(fs::u8path(names[i]),false);
}
std::string leaf(const std::string& s){return parts(s,false).back();}
SessionText readFile(const Directory& d,const std::string& name){
    Handle h(d.file(name));auto i=info(h.h);require(i.size<=SessionFiles::maxText,"text_size_limit");std::string s;char bytes[8192];
    while(true){
#ifdef _WIN32
        DWORD count=0;require(ReadFile(h.h,bytes,sizeof(bytes),&count,nullptr)!=0,"read_failed");
#else
        auto count=::read(h.h,bytes,sizeof(bytes));if(count<0&&errno==EINTR)continue;require(count>=0,"read_failed");
#endif
        if(!count)break;require(s.size()+count<=SessionFiles::maxText,"text_size_limit");s.append(bytes,count);
    }
    require(validTextUtf8(s),"not_utf8_text");return {s,revision(s)};
}
void eraseEntry(Directory& d,const std::string& name,bool perform,unsigned depth,std::size_t& count){
    require(depth<=32&&++count<=4096,"delete_tree_limit");auto i=d.childInfo(name);require(!i.blocked,"links_forbidden");
    if(i.directory){
        d.descend(fs::u8path(name),false);auto all=d.entries();for(auto& e:all){require(e.kind!="blocked","links_forbidden");eraseEntry(d,e.name,perform,depth+1,count);}close(d.handles.back());d.handles.pop_back();d.path=d.path.parent_path();
    }
    if(perform){
#ifdef _WIN32
        require((i.directory?RemoveDirectoryW(wide(d.path/fs::u8path(name)).c_str()):DeleteFileW(wide(d.path/fs::u8path(name)).c_str()))!=0,"delete_failed");
#else
        require(unlinkat(d.native(),name.c_str(),i.directory?AT_REMOVEDIR:0)==0,"delete_failed");
#endif
    }
}
}
std::vector<SessionFileEntry> SessionFiles::list(const std::string& o,const std::string& p)const{require(available(),"no_active_session");Directory d(session_);mount(d,o,p,false);return d.entries();}
SessionText SessionFiles::read(const std::string& o,const std::string& p)const{require(available(),"no_active_session");Directory d(session_);mount(d,o,p,true);return readFile(d,leaf(p));}
void SessionFiles::mkdir(const std::string& o,const std::string& p)const{
    require(available(),"no_active_session");Directory d(session_);mount(d,o,p,true);auto name=leaf(p);require(!d.exists(name),"already_exists");d.descend(fs::u8path(name),true);
}
std::string SessionFiles::write(const std::string& o,const std::string& p,const std::string& text,const std::string* expected)const{
    require(available(),"no_active_session");require(text.size()<=maxText&&validTextUtf8(text),"invalid_text_or_size");Directory d(session_);mount(d,o,p,true);auto name=leaf(p);auto exists=d.exists(name);
    if(exists){auto old=readFile(d,name);if(expected)require(!expected->empty()&&*expected==old.revision,"file_changed_externally");}else if(expected)require(expected->empty(),"file_changed_externally");
    static std::atomic<unsigned long long> sequence{0};std::string temp;Native h=invalid;
    for(int attempt=0;attempt<32&&h==invalid;++attempt){temp=".nc-write-"+std::to_string(++sequence)+".tmp";
#ifdef _WIN32
        h=CreateFileW(wide(d.path/fs::u8path(temp)).c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);if(h==invalid)require(GetLastError()==ERROR_FILE_EXISTS,"write_failed");
#else
        h=openat(d.native(),temp.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(h==invalid)require(errno==EEXIST,"write_failed");
#endif
    }require(h!=invalid,"write_failed");
    try{std::size_t n=0;while(n<text.size()){
#ifdef _WIN32
        DWORD written=0;require(WriteFile(h,text.data()+n,DWORD(text.size()-n),&written,nullptr)&&written>0,"write_failed");
#else
        auto written=::write(h,text.data()+n,text.size()-n);if(written<0&&errno==EINTR)continue;require(written>0,"write_failed");
#endif
        n+=written;}
#ifdef _WIN32
        require(FlushFileBuffers(h)!=0,"write_failed");close(h);h=invalid;
        if(expected){bool now=d.exists(name);require(now==exists&&(!now||readFile(d,name).revision==*expected),"file_changed_externally");}
        require(MoveFileExW(wide(d.path/fs::u8path(temp)).c_str(),wide(d.path/fs::u8path(name)).c_str(),(exists?MOVEFILE_REPLACE_EXISTING:0)|MOVEFILE_WRITE_THROUGH)!=0,"replace_failed");
#else
        require(fsync(h)==0,"write_failed");close(h);h=invalid;
        if(expected){bool now=d.exists(name);require(now==exists&&(!now||readFile(d,name).revision==*expected),"file_changed_externally");}
        if(exists)require(renameat(d.native(),temp.c_str(),d.native(),name.c_str())==0,"replace_failed");
        else {require(linkat(d.native(),temp.c_str(),d.native(),name.c_str(),0)==0,"already_exists_or_replace_failed");require(unlinkat(d.native(),temp.c_str(),0)==0,"replace_failed");}fsync(d.native());
#endif
    }catch(...){close(h);
#ifdef _WIN32
        DeleteFileW(wide(d.path/fs::u8path(temp)).c_str());
#else
        unlinkat(d.native(),temp.c_str(),0);
#endif
        throw;
    }return revision(text);
}
void SessionFiles::rename(const std::string& o,const std::string& p,const std::string& target)const{
    require(available(),"no_active_session");Directory from(session_),to(session_);mount(from,o,p,true);mount(to,o,target,true);auto name=leaf(p),dest=leaf(target);require(!from.childInfo(name).blocked,"links_forbidden");require(!to.exists(dest),"already_exists");
#ifdef _WIN32
    require(MoveFileExW(wide(from.path/fs::u8path(name)).c_str(),wide(to.path/fs::u8path(dest)).c_str(),MOVEFILE_WRITE_THROUGH)!=0,"rename_failed");
#else
    require(syscall(SYS_renameat2,from.native(),name.c_str(),to.native(),dest.c_str(),1 /* RENAME_NOREPLACE */)==0,"rename_failed");
#endif
}
void SessionFiles::remove(const std::string& o,const std::string& p)const{
    require(available(),"no_active_session");Directory d(session_);mount(d,o,p,true);auto name=leaf(p);std::size_t count=0;eraseEntry(d,name,false,0,count);count=0;eraseEntry(d,name,true,0,count);
}
void SessionFiles::eraseDirectory(const std::filesystem::path& path){
    require(path.is_absolute()&&!path.filename().empty(),"invalid_session_root");auto name=path.filename().u8string();parts(name,false);Directory parent(path.parent_path());std::size_t count=0;eraseEntry(parent,name,false,0,count);count=0;eraseEntry(parent,name,true,0,count);
}
}
