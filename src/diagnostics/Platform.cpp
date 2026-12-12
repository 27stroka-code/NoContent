#include "Platform.h"
#include "CrashRecord.h"
#include <cstdio>
#include <sstream>
#include <thread>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dxgi1_2.h>
#include <psapi.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif
#include <vector>
#include <cstring>
#else
#include <sys/utsname.h>
#include <unistd.h>
#endif

namespace nc::diagnostics {
#ifdef _WIN32
namespace {
HANDLE emergencyFile=INVALID_HANDLE_VALUE, crashSignal=nullptr, dumpDone=nullptr;
volatile LONG crashing=0;
LONG WINAPI fatalException(EXCEPTION_POINTERS* p){
    if(InterlockedCompareExchange(&crashing,1,0)!=0)return EXCEPTION_CONTINUE_SEARCH;
    CrashRecord record;
    record.code=p->ExceptionRecord->ExceptionCode;
    record.thread=GetCurrentThreadId();
    record.address=reinterpret_cast<std::uintptr_t>(p->ExceptionRecord->ExceptionAddress);
    record.exceptionPointers=reinterpret_cast<std::uintptr_t>(p);
    DWORD bytes=0;
    WriteFile(emergencyFile,&record,sizeof(record),&bytes,nullptr);
    if(bytes==sizeof(record)&&SetEvent(crashSignal))WaitForSingleObject(dumpDone,4500);
    return EXCEPTION_EXECUTE_HANDLER;
}
std::wstring quoted(const std::filesystem::path& path){return L"\""+path.wstring()+L"\"";}
std::wstring arg(HANDLE h){return std::to_wstring(reinterpret_cast<std::uintptr_t>(h));}
bool spawn(const std::filesystem::path& helper,std::wstring args,const std::vector<HANDLE>& inherited={},bool newConsole=false){
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb=sizeof(STARTUPINFOW);
    std::vector<unsigned char> storage;
    if(!inherited.empty()){
        SIZE_T size=0;
        InitializeProcThreadAttributeList(nullptr,1,0,&size);
        if(!size)return false;
        storage.resize(size);
        startup.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if(!InitializeProcThreadAttributeList(startup.lpAttributeList,1,0,&size))return false;
        if(!UpdateProcThreadAttribute(startup.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                      const_cast<HANDLE*>(inherited.data()),inherited.size()*sizeof(HANDLE),nullptr,nullptr)){
            DeleteProcThreadAttributeList(startup.lpAttributeList);
            return false;
        }
        startup.StartupInfo.cb=sizeof(startup);
    }
    auto command=quoted(helper)+L" "+args;
    PROCESS_INFORMATION process{};
    const DWORD creation=(newConsole?CREATE_NEW_CONSOLE:CREATE_NO_WINDOW)|
        (inherited.empty()?0:EXTENDED_STARTUPINFO_PRESENT);
    const auto ok=CreateProcessW(helper.c_str(),command.data(),nullptr,nullptr,!inherited.empty(),
        creation,nullptr,nullptr,&startup.StartupInfo,&process);
    if(startup.lpAttributeList)DeleteProcThreadAttributeList(startup.lpAttributeList);
    if(ok){CloseHandle(process.hThread);CloseHandle(process.hProcess);}
    return ok!=FALSE;
}
std::string utf8(const wchar_t* text){
    const int n=static_cast<int>(std::wcslen(text));
    const int bytes=WideCharToMultiByte(CP_UTF8,0,text,n,nullptr,0,nullptr,nullptr);
    std::string result(bytes,' ');
    if(bytes)WideCharToMultiByte(CP_UTF8,0,text,n,result.data(),bytes,nullptr,nullptr);
    return result;
}
}
unsigned processId() noexcept{return GetCurrentProcessId();}
std::uint64_t workingSet() noexcept{
    PROCESS_MEMORY_COUNTERS counters{};
    return K32GetProcessMemoryInfo(GetCurrentProcess(),&counters,sizeof(counters))?counters.WorkingSetSize:0;
}
void armWatcher(const Options& options,const std::filesystem::path& path) noexcept{
    try{
        if(options.helper.empty()||!std::filesystem::is_regular_file(options.helper)){
            log(Level::warn,"CORE","watcher_unavailable","NoContentDiagnostics.exe is missing");
            return;
        }
        SECURITY_ATTRIBUTES security{sizeof(security),nullptr,TRUE};
        emergencyFile=CreateFileW((path/"native-record.bin").c_str(),GENERIC_WRITE,FILE_SHARE_READ,
                                  nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        crashSignal=CreateEventW(&security,TRUE,FALSE,nullptr);
        dumpDone=CreateEventW(&security,TRUE,FALSE,nullptr);
        HANDLE target=nullptr;
        const auto self=GetCurrentProcess();
        const bool duplicated=DuplicateHandle(self,self,self,&target,0,TRUE,DUPLICATE_SAME_ACCESS)!=FALSE;
        const bool launched=emergencyFile!=INVALID_HANDLE_VALUE&&crashSignal&&dumpDone&&duplicated&&
            spawn(options.helper,L"--watch "+arg(target)+L" "+arg(crashSignal)+L" "+arg(dumpDone)+
                  L" "+quoted(path)+L" "+(options.quiet?L"1":L"0")+L" "+(options.dump?L"1":L"0"),
                  {target,crashSignal,dumpDone});
        if(target)CloseHandle(target);
        if(!launched){
            if(emergencyFile!=INVALID_HANDLE_VALUE)CloseHandle(emergencyFile);
            if(crashSignal)CloseHandle(crashSignal);
            if(dumpDone)CloseHandle(dumpDone);
            log(Level::warn,"CORE","watcher_unavailable","Could not start diagnostic helper");
            return;
        }
        SetHandleInformation(crashSignal,HANDLE_FLAG_INHERIT,0);
        SetHandleInformation(dumpDone,HANDLE_FLAG_INHERIT,0);
        SetUnhandledExceptionFilter(fatalException);
    }catch(...){}
}
void openReport(const Options& options,const std::filesystem::path& report) noexcept{
    try{
        if(!options.quiet&&!options.helper.empty())spawn(options.helper,L"--show "+quoted(report),{},true);
    }catch(...){}
}
void consoleLine(Level level,std::string_view line) noexcept{
    try{
        static const auto out=[]{
            if(!GetConsoleWindow()&&!AttachConsole(ATTACH_PARENT_PROCESS))AllocConsole();
            SetConsoleTitleW(L"NoContent Diagnostics");
            return CreateFileW(L"CONOUT$",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                               nullptr,OPEN_EXISTING,0,nullptr);
        }();
        if(out==INVALID_HANDLE_VALUE)return;
        CONSOLE_SCREEN_BUFFER_INFO info{};
        const bool color=GetConsoleScreenBufferInfo(out,&info)!=FALSE;
        constexpr WORD colors[]{8,11,7,14,12,79};
        if(color)SetConsoleTextAttribute(out,colors[unsigned(level)]);
        const int n=static_cast<int>(line.size());
        const int count=MultiByteToWideChar(CP_UTF8,0,line.data(),n,nullptr,0);
        std::wstring wide(count,L' ');
        if(count)MultiByteToWideChar(CP_UTF8,0,line.data(),n,wide.data(),count);
        wide+=L"\r\n";
        DWORD written=0;
        WriteConsoleW(out,wide.data(),static_cast<DWORD>(wide.size()),&written,nullptr);
        if(color)SetConsoleTextAttribute(out,info.wAttributes);
    }catch(...){}
}
void recordHost() noexcept{
    try{
        using Version=LONG(WINAPI*)(OSVERSIONINFOW*);
        auto getVersion=reinterpret_cast<Version>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"RtlGetVersion"));
        OSVERSIONINFOW ver{};ver.dwOSVersionInfoSize=sizeof(ver);
        environment("os","Windows");
        if(getVersion&&getVersion(&ver)==0)
            environment("os_build",std::to_string(ver.dwMajorVersion)+"."+std::to_string(ver.dwMinorVersion)+"."+std::to_string(ver.dwBuildNumber));
        environment("logical_threads",std::to_string(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)));
        DWORD size=0;
        GetLogicalProcessorInformationEx(RelationProcessorCore,nullptr,&size);
        std::vector<unsigned char> cores(size);
        if(size&&GetLogicalProcessorInformationEx(RelationProcessorCore,
                reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(cores.data()),&size)){
            unsigned count=0;
            for(std::size_t offset=0;offset<size;){
                auto* item=reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(cores.data()+offset);
                if(!item->Size)break;
                ++count;offset+=item->Size;
            }
            environment("physical_cores",std::to_string(count));
        }
#if defined(_MSC_VER) && (defined(_M_X64)||defined(_M_IX86))
        int data[4]{};__cpuid(data,0x80000000);
        if(static_cast<unsigned>(data[0])>=0x80000004){
            char brand[49]{};
            for(int i=0;i<3;++i){__cpuid(data,0x80000002+i);std::memcpy(brand+i*16,data,16);}
            environment("cpu",brand);
        }
#endif
        MEMORYSTATUSEX memory{};memory.dwLength=sizeof(memory);
        if(GlobalMemoryStatusEx(&memory))environment("ram_bytes",std::to_string(memory.ullTotalPhys));
        RECT display{};GetWindowRect(GetDesktopWindow(),&display);
        environment("display_pixels",std::to_string(display.right-display.left)+"x"+std::to_string(display.bottom-display.top));
        HDC dc=GetDC(nullptr);
        if(dc){
            const int dpi=GetDeviceCaps(dc,LOGPIXELSX);
            if(dpi>0){environment("system_dpi",std::to_string(dpi));environment("dpi_percent",std::to_string(dpi*100/96));}
            ReleaseDC(nullptr,dc);
        }
        IDXGIFactory1* factory=nullptr;
        if(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))){
            for(UINT i=0;i<8;++i){
                IDXGIAdapter1* adapter=nullptr;
                if(factory->EnumAdapters1(i,&adapter)!=S_OK)break;
                DXGI_ADAPTER_DESC1 description{};
                adapter->GetDesc1(&description);
                if(!(description.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)){
                    environment("gpu_inventory_"+std::to_string(i),utf8(description.Description)+" | dedicated bytes "+std::to_string(description.DedicatedVideoMemory));
                }
                adapter->Release();
            }
            factory->Release();
        }
    }catch(...){}
}
#else
unsigned processId() noexcept{return static_cast<unsigned>(::getpid());}
std::uint64_t workingSet() noexcept{return 0;}
void armWatcher(const Options&,const std::filesystem::path&) noexcept{}
void openReport(const Options&,const std::filesystem::path&) noexcept{}
void consoleLine(Level,std::string_view line) noexcept{
    std::fprintf(stderr,"%.*s\n",static_cast<int>(line.size()),line.data());
}
void recordHost() noexcept{
    try{
        utsname system{};
        if(uname(&system)==0){environment("os",system.sysname);environment("os_build",system.release);}
        environment("logical_threads",std::to_string(std::thread::hardware_concurrency()));
        const auto pages=sysconf(_SC_PHYS_PAGES),size=sysconf(_SC_PAGESIZE);
        if(pages>0&&size>0)environment("ram_bytes",std::to_string(std::uint64_t(pages)*size));
    }catch(...){}
}
#endif
}
