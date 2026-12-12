#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#include "CrashRecord.h"
#include "Report.h"
#include "Platform.h"
#include <array>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace nc::diagnostics {
namespace {
HANDLE parseHandle(const wchar_t* number){return reinterpret_cast<HANDLE>(std::stoull(number));}
std::string address(DWORD64 value){
    std::ostringstream out;out<<"0x"<<std::hex<<std::uppercase<<value;return out.str();
}
CrashRecord readRecord(const std::filesystem::path& session){
    CrashRecord record{};
    std::ifstream input(session/"native-record.bin",std::ios::binary);
    if(!input.read(reinterpret_cast<char*>(&record),sizeof(record))||record.signature!=0x4e434453)return {};
    return record;
}
Json stackFrames(HANDLE process,const CrashRecord& record){
    Json stack=Json::array();
#if defined(_M_X64) || defined(__x86_64__)
    EXCEPTION_POINTERS pointers{};
    CONTEXT context{};
    SIZE_T bytes=0;
    if(!record.exceptionPointers||
       !ReadProcessMemory(process,reinterpret_cast<void*>(record.exceptionPointers),&pointers,sizeof(pointers),&bytes)||
       !ReadProcessMemory(process,pointers.ContextRecord,&context,sizeof(context),&bytes))return stack;
    const HANDLE thread=OpenThread(THREAD_GET_CONTEXT|THREAD_QUERY_INFORMATION,FALSE,record.thread);
    if(!thread)return stack;
    SymSetOptions(SYMOPT_DEFERRED_LOADS|SYMOPT_UNDNAME|SYMOPT_FAIL_CRITICAL_ERRORS|SYMOPT_NO_PROMPTS|SYMOPT_LOAD_LINES|SYMOPT_IGNORE_NT_SYMPATH);
    std::wstring image(32768,L'\0');
    DWORD size=DWORD(image.size());
    if(QueryFullProcessImageNameW(process,0,image.data(),&size))image.resize(size);else image.clear();
    auto directory=image.empty()?std::wstring{}:std::filesystem::path(image).parent_path().wstring();
    const bool symbols=SymInitializeW(process,directory.empty()?L".":directory.c_str(),TRUE)!=FALSE;
    STACKFRAME64 frame{};
    frame.AddrPC={context.Rip,0,AddrModeFlat};
    frame.AddrFrame={context.Rbp,0,AddrModeFlat};
    frame.AddrStack={context.Rsp,0,AddrModeFlat};
    DWORD64 previous=0,previousStack=0;
    for(unsigned index=0;index<36&&frame.AddrPC.Offset;++index){
        const auto pc=frame.AddrPC.Offset,sp=frame.AddrStack.Offset;
        if(pc==previous&&sp==previousStack)break;
        previous=pc;previousStack=sp;
        Json entry{{"address",address(pc)}};
        if(symbols){
            IMAGEHLP_MODULEW64 module{};module.SizeOfStruct=sizeof(module);
            if(SymGetModuleInfoW64(process,pc,&module)){
                entry["module"]=std::filesystem::path(module.ModuleName).u8string();
                entry["module_offset"]=address(pc-module.BaseOfImage);
            }
            alignas(SYMBOL_INFO) std::array<char,sizeof(SYMBOL_INFO)+MAX_SYM_NAME> storage{};
            auto* symbol=reinterpret_cast<SYMBOL_INFO*>(storage.data());
            symbol->SizeOfStruct=sizeof(SYMBOL_INFO);symbol->MaxNameLen=MAX_SYM_NAME;
            DWORD64 displacement=0;
            if(SymFromAddr(process,pc,&displacement,symbol)){
                if(!displacement||(symbol->Size&&displacement<symbol->Size))
                    entry["function"]=scrub(symbol->Name);
                else if(displacement<4096){
                    entry["nearest_symbol"]=scrub(symbol->Name);
                    entry["symbol_displacement"]=address(displacement);
                }
            }
            IMAGEHLP_LINE64 line{};line.SizeOfStruct=sizeof(line);
            DWORD offset=0;
            if(SymGetLineFromAddr64(process,pc,&offset,&line)&&line.FileName){
                entry["file"]=scrub(line.FileName);entry["line"]=line.LineNumber;
            }
        }
        stack.push_back(std::move(entry));
        if(!symbols||!StackWalk64(IMAGE_FILE_MACHINE_AMD64,process,thread,&frame,&context,nullptr,
                            SymFunctionTableAccess64,SymGetModuleBase64,nullptr))break;
    }
    if(symbols)SymCleanup(process);
    CloseHandle(thread);
#endif
    return stack;
}
bool miniDump(HANDLE process,const std::filesystem::path& path,const CrashRecord& record){
    const auto file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    MINIDUMP_EXCEPTION_INFORMATION exception{record.thread,reinterpret_cast<EXCEPTION_POINTERS*>(record.exceptionPointers),TRUE};
    const bool written=MiniDumpWriteDump(process,GetProcessId(process),file,
        static_cast<MINIDUMP_TYPE>(MiniDumpNormal|MiniDumpFilterMemory|MiniDumpWithoutOptionalData),
        record.exceptionPointers?&exception:nullptr,nullptr,nullptr)!=FALSE;
    CloseHandle(file);
    if(!written)DeleteFileW(path.c_str());
    return written;
}
void show(const std::filesystem::path& report){
    std::ifstream input(report,std::ios::binary);
    if(!input)return;
    // Hold an independent console even if the game and its launcher have exited.
    if(!GetConsoleWindow())AllocConsole();
    std::string line;
    while(std::getline(input,line)){
        const auto level=line.find(" FATAL ")!=std::string::npos?Level::fatal:
            line.find(" ERROR ")!=std::string::npos?Level::error:
            line.find(" WARN ")!=std::string::npos?Level::warn:Level::info;
        consoleLine(level,line);
    }
    consoleLine(Level::info,"Reports are saved as TXT and JSON. Press Enter to close.");
    const auto in=CreateFileW(L"CONIN$",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                              nullptr,OPEN_EXISTING,0,nullptr);
    if(in!=INVALID_HANDLE_VALUE){
        INPUT_RECORD record{};
        DWORD read=0;
        while(ReadConsoleInputW(in,&record,1,&read)){
            if(read&&record.EventType==KEY_EVENT&&record.Event.KeyEvent.bKeyDown&&
               record.Event.KeyEvent.wVirtualKeyCode==VK_RETURN)break;
        }
        CloseHandle(in);
    }
}
int watch(HANDLE process,HANDLE crash,HANDLE released,const std::filesystem::path& session,bool quiet,bool dump){
    HANDLE handles[]{crash,process};
    const DWORD waited=WaitForMultipleObjects(2,handles,FALSE,INFINITE);
    CrashRecord record{};
    Json frames=Json::array();
    bool wroteDump=false;
    if(waited==WAIT_OBJECT_0){
        record=readRecord(session);
        try{
            if(dump&&record.code)wroteDump=miniDump(process,session/"native.dmp",record);
            frames=stackFrames(process,record);
        }catch(...){}
        SetEvent(released);
    }else if(waited!=WAIT_OBJECT_0+1)return 2;
    // The debug record may survive a fail-fast exit even when no stack can be unwound.
    if(!record.code)record=readRecord(session);
    WaitForSingleObject(process,6000);
    DWORD code=0;
    if(!GetExitCodeProcess(process,&code))return 2;
    if(!record.code&&std::filesystem::exists(session/"complete"))return 0;
    if(!record.code&&(code==0||code==STILL_ACTIVE))return 0;
    const auto context=loadJson(session/"context.json");
    auto env=context.value("environment",Json::object());
    const auto now=nowMs();
    env["session_elapsed_ms"]=now-context.value("started_ms",now);
    const auto failure=record.code?record.code:code;
    const auto id=context.value("session_id",session.filename().u8string());
    const bool initialized=env.value("ready",false);
    const bool native=record.code||failure>=0x80000000u;
    const bool outOfMemory=failure==0xc0000017u||failure==0x8007000eu;
    const char* status=initialized?"ENGINE_CRASHED":"ENGINE_INITIALIZATION_FAILED";
    const char* category=outOfMemory?"NC-MEM-002":native?"NC-CORE-002":initialized?"NC-CORE-004":"NC-CORE-001";
    const bool hasSymbol=std::any_of(frames.begin(),frames.end(),[](const Json& row){return row.contains("function");});
    auto history=loadTimeline(session,160);
    history.push_back({{"utc",utc(now)},{"elapsed_ms",env["session_elapsed_ms"]},{"level","FATAL"},{"subsystem","CORE"},
        {"operation","process_ended"},{"message","Windows status "+address(failure)}});
    Json report{{"schema",1},{"session_id",id},{"report_id",id+"-native"},{"utc",utc(now)},
        {"environment",env},{"mods",Json::array()},{"timeline",history},
        {"location",{{"windows_status",address(failure)},{"native_address",record.address?address(record.address):"Unavailable"},
            {"native_stack",frames},{"symbols",hasSymbol?"Some symbols resolved":"Debug symbols unavailable"},
            {"source_excerpt","Unavailable"},{"dump",wroteDump?"native.dmp (local only)":"Unavailable or disabled"}}},
        {"classification",{{"code",category},{"title","NoContent process ended unexpectedly"},{"severity","FATAL"},
            {"status",status},{"cause",outOfMemory?"Windows reported an allocation failure":"Root cause not established"},
            {"action","Check the timeline and native stack, then restart the game."},{"docs",std::string("diagnostics/")+category}}},
        {"result",{{"status",status},{"game_continues",false},{"mod_disabled",false},{"restart_required",true}}}};
    writeReport(session/"report-native",report);
    std::ofstream(session/"complete")<<"watchdog report\n";
    if(!quiet){
        std::wstring self(32768,L'\0');
        const auto size=GetModuleFileNameW(nullptr,self.data(),static_cast<DWORD>(self.size()));
        if(size&&size<self.size()){
            self.resize(size);
            Options options;options.helper=self;
            openReport(options,session/"report-native.txt");
        }
    }
    return 0;
}
}
}

int wmain(int argc,wchar_t* argv[]){
    using namespace nc::diagnostics;
    try{
        if(argc==8&&std::wstring_view(argv[1])==L"--watch")
            return watch(parseHandle(argv[2]),parseHandle(argv[3]),parseHandle(argv[4]),argv[5],
                         std::wstring_view(argv[6])==L"1",std::wstring_view(argv[7])==L"1");
        if(argc==3&&std::wstring_view(argv[1])==L"--show"){show(argv[2]);return 0;}
        if(argc==3&&std::wstring_view(argv[1])==L"--export"){
            auto source=std::filesystem::path(argv[2]);
            auto report=loadJson(source);
            if(report.value("schema",0)!=1||!report.contains("result"))return 2;
            auto stem=source.parent_path()/(source.stem().wstring()+L"-public");
            writeReport(stem,publicReport(report));
            return 0;
        }
        return 2;
    }catch(...){return 2;}
}
