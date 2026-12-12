#include "client/ClientBridge.h"
#include "session/SessionStore.h"
#include "tests/TerminalScenario.h"
#include <fstream>
#include <iostream>
#include <chrono>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#endif
namespace {
int checks=0;
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);++checks;}
template<class F>void denied(F action,const char* message){try{action();}catch(const std::exception&){++checks;return;}throw std::runtime_error(message);}
void put(const std::filesystem::path& path,const std::string& text){std::ofstream f(path,std::ios::binary|std::ios::trunc);f<<text;check(bool(f),"external fixture write");}
class Script final:public nc::ModFileSystem {
    std::string text_,name_="terminal-isolation";
public:
    explicit Script(std::string s):text_(std::move(s)){}
    bool exists(const std::string&)const override{return true;}
    std::vector<std::uint8_t> readBytes(const std::string&)const override{return {text_.begin(),text_.end()};}
    std::vector<std::string> files()const override{return {"client/main.lua"};}
    const std::string& source()const override{return name_;}
};
#ifdef _WIN32
void junction(const std::filesystem::path& at,const std::filesystem::path& target){
    std::filesystem::create_directory(at);HANDLE h=CreateFileW(at.c_str(),GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,nullptr);check(h!=INVALID_HANDLE_VALUE,"junction fixture open");
    auto substitute=L"\\??\\"+target.wstring();auto print=target.wstring();std::vector<unsigned char> data(16384);auto* head=reinterpret_cast<DWORD*>(data.data());head[0]=IO_REPARSE_TAG_MOUNT_POINT;auto* fields=reinterpret_cast<WORD*>(data.data()+8);fields[0]=0;fields[1]=WORD(substitute.size()*2);fields[2]=WORD((substitute.size()+1)*2);fields[3]=WORD(print.size()*2);
    auto* buffer=reinterpret_cast<wchar_t*>(data.data()+16);std::copy(substitute.begin(),substitute.end(),buffer);std::copy(print.begin(),print.end(),buffer+substitute.size()+1);reinterpret_cast<WORD*>(data.data())[2]=WORD(8+(substitute.size()+1+print.size()+1)*2);DWORD result=0;bool ok=DeviceIoControl(h,FSCTL_SET_REPARSE_POINT,data.data(),DWORD(16+(substitute.size()+1+print.size()+1)*2),nullptr,0,&result,nullptr);CloseHandle(h);check(ok,"junction fixture create");
}
#endif
}
int main(){try{
    namespace fs=std::filesystem;auto root=fs::temp_directory_path()/("nc-terminal-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directory(root);auto a=root/"a",b=root/"b",outside=root/"outside";fs::create_directories(a);fs::create_directories(b);fs::create_directories(outside);put(outside/"secret.cpp","outside unchanged");
    nc::SessionFiles files;denied([&]{files.list("terminal","");},"no-session access");files.setSession(a);check(files.list("terminal","").empty()&&fs::is_directory(a/"terminal"),"real automatic root");
    files.mkdir("terminal","scripts");auto rev=files.write("terminal","scripts/one.cpp","int x;\n");check(files.read("terminal","scripts/one.cpp").text=="int x;\n","disk roundtrip");
    put(a/"terminal/scripts/one.cpp","external");denied([&]{files.write("terminal","scripts/one.cpp","lost",&rev);},"external conflict");check(files.read("terminal","scripts/one.cpp").text=="external","conflict destroyed external text");
    for(auto path:{"../outside/secret.cpp","scripts/../../outside/secret.cpp","/outside","C:/outside","scripts\\escape","x:stream","scripts//x","scripts/./x","scripts/../x","NUL.cpp","test. ","scripts/"})denied([&]{files.write("terminal",path,"no");},"unsafe path accepted");
    denied([&]{files.remove("terminal","");},"root delete");denied([&]{files.rename("terminal","","x");},"root rename");denied([&]{files.list("../outside","");},"owner traversal");
    denied([&]{files.write("terminal","big.cpp",std::string(128*1024+1,'x'));},"size limit");denied([&]{files.write("terminal","binary",std::string("a\0b",3));},"binary accepted");
    files.write("terminal",u8"scripts/пример.hpp",u8"// Проверка\n");check(files.read("terminal",u8"scripts/пример.hpp").text==u8"// Проверка\n","unicode filenames/text");
    std::string deep;for(int i=0;i<4;++i){if(!deep.empty())deep+='/';deep+=std::string(80,'a'+i);files.mkdir("terminal",deep);}files.write("terminal",deep+"/deep.cpp","// long path");check(files.read("terminal",deep+"/deep.cpp").text=="// long path","long filesystem path");files.remove("terminal",std::string(80,'a'));
    fs::create_hard_link(outside/"secret.cpp",a/"terminal/hard.cpp");denied([&]{files.read("terminal","hard.cpp");},"hardlink read");denied([&]{files.write("terminal","hard.cpp","bad");},"hardlink write");fs::remove(a/"terminal/hard.cpp");
#ifdef _WIN32
    junction(a/"terminal/link",outside);
#else
    fs::create_directory_symlink(outside,a/"terminal/link");
#endif
    denied([&]{files.list("terminal","link");},"directory link browse");denied([&]{files.read("terminal","link/secret.cpp");},"directory link read");denied([&]{files.write("terminal","link/secret.cpp","bad");},"directory link write");denied([&]{files.remove("terminal","link");},"directory link remove");denied([&]{files.rename("terminal","link","moved");},"directory link rename");
    check(files.list("terminal","").front().kind=="directory","actual entries sorted");fs::remove(a/"terminal/link");
    auto create=std::string();files.write("terminal","new.cpp","new",&create);denied([&]{files.write("terminal","new.cpp","replace",&create);},"create overwrote file");files.rename("terminal","new.cpp","scripts/moved.hpp");check(fs::exists(a/"terminal/scripts/moved.hpp"),"rename disk");denied([&]{files.rename("terminal","scripts/moved.hpp","scripts/one.cpp");},"rename overwrote destination");files.remove("terminal","scripts");check(!fs::exists(a/"terminal/scripts"),"recursive directory deletion");
    files.write("terminal","persistent.cpp","persistent");files.setSession(b);check(files.list("terminal","").empty(),"session isolation");files.setSession(a);check(files.read("terminal","persistent.cpp").text=="persistent","session reopen");
    files.write("other","private.cpp","other");check(files.list("terminal","").size()==1,"mod isolation");
    nc::PrefabRegistry prefabs;nc::World world(prefabs);nc::ClientBridge client(world);client.setSessionDirectory(b);
    check(client.loadMod("denied",Script("local x,e=nc.files.list('');assert(not x and e=='capability_required');return {}"),"main.lua").empty(),"Lua capability gate");
    auto mod=nc::ModFileSystem::fromDirectory(fs::path(NC_TEST_MODS)/"terminal");check(client.loadMod("terminal",*mod,"client/main.lua",{},{"ui_overlay","session_files"}).empty(),"actual Terminal loads");
    nc::verifyTerminalScenario(client,b);check(client.isEnabled("terminal"),"actual mod interactions");client.disableMod("terminal","test","test","unload");check(client.workspace().windows().empty()&&client.workspace().tools().empty(),"unload UI cleanup");
    nc::ClientBridge restarted(world);restarted.setSessionDirectory(b);check(restarted.loadMod("terminal",*mod,"client/main.lua",{},{"ui_overlay","session_files"}).empty(),"new runtime loads same session");check(files.read("terminal","persistent.cpp").text=="persistent"&&fs::exists(b/"terminal/scripts/scenario.cpp"),"runtime restart persistence");
    nc::TextBuffer editor;std::string s;editor.insert(s,u8"Жук");editor.key(s,263,0);editor.key(s,259,0);check(s==u8"Жк","UTF8 caret/backspace");editor.key(s,65,2);editor.insert(s,"line1\n    line2");check(s=="line1\n    line2","selection replacement");editor.key(s,90,2);check(s==u8"Жк","undo");editor.key(s,89,2);check(s=="line1\n    line2","redo");
    nc::SessionStore store(root/"userdata");nc::Session saved;saved.name="Saved Terminal";saved.mods={"terminal"};store.save(saved);files.setSession(store.directory(saved.id));files.write("terminal","saved.cpp","// saved session");auto copy=store.read(saved.id);check(copy.id==saved.id&&files.read("terminal","saved.cpp").text=="// saved session","SessionStore preserves files");store.erase(saved.id);check(!fs::exists(store.directory(saved.id)),"session removal handles mod files");
    restarted.shutdown();client.shutdown();check(client.memoryUsed()==0&&restarted.memoryUsed()==0,"Lua memory released");check(std::ifstream(outside/"secret.cpp").good(),"outside fixture survives");
    // This uniquely named directory was created by this process under temp.
    check(fs::equivalent(root.parent_path(),fs::temp_directory_path())&&root.filename().string().rfind("nc-terminal-",0)==0,"cleanup target");fs::remove_all(root);
    std::cout<<"[TERMINAL] "<<checks<<" filesystem/editor checks PASS\n";return 0;
}catch(const std::exception& e){std::cerr<<"[TERMINAL] FAIL "<<e.what()<<'\n';return 1;}}
