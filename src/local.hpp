#pragma once
#include "config.hpp"

namespace bridge {
namespace fs = std::filesystem;
struct Handle {
    HANDLE value=nullptr;
    Handle()=default;
    explicit Handle(HANDLE h):value(h) { win(h && h!=INVALID_HANDLE_VALUE); }
    Handle(const Handle&)=delete;
    ~Handle() { if (value && value!=INVALID_HANDLE_VALUE) CloseHandle(value); }
    operator HANDLE() const { return value; }
};

inline fs::path binaryDir() {
    HMODULE module=nullptr;
    win(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&binaryDir),&module)!=0);
    std::wstring name(32768,0);
    DWORD size=GetModuleFileNameW(module,name.data(),DWORD(name.size()));
    require(size && size<name.size());
    name.resize(size);
    return fs::path(name).parent_path();
}

inline std::wstring pipeName(const fs::path& root) {
    Handle token;
    win(OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token.value)!=0);
    TOKEN_STATISTICS info{};
    DWORD n{};
    win(GetTokenInformation(token,TokenStatistics,&info,sizeof info,&n)!=0);
    // Stable across 32/64-bit clients. This suffix only distinguishes installations.
    uint64_t hash=14695981039346656037ULL;
    for (auto c:root.native()) hash=(hash^towlower(c))*1099511628211ULL;
    return L"\\\\.\\pipe\\SapiBridge-v1-"+std::to_wstring(info.AuthenticationId.HighPart)+
        L"-"+std::to_wstring(info.AuthenticationId.LowPart)+L"-"+std::to_wstring(hash);
}

constexpr DWORD maxRequest=32768;
constexpr DWORD maxChunk=4*1024*1024;

// Both ends of the local byte pipe use PIPE_NOWAIT. The caller supplies its
// own deadline and, in the DLL, polls SAPI actions while backpressured.
template<class Tick>
void transfer(HANDLE pipe,void* data,DWORD size,bool send,Tick tick) {
    auto p=static_cast<BYTE*>(data);
    while (size) {
        tick();
        DWORD done{};
        // PIPE_NOWAIT can report zero forever when asked to write more than
        // the pipe's capacity. Keep audio writes smaller than its 64 KiB buffer.
        DWORD block=size>8192 ? 8192 : size;
        BOOL ok=send ? WriteFile(pipe,p,block,&done,nullptr) : ReadFile(pipe,p,size,&done,nullptr);
        if (!ok && (send || GetLastError()!=ERROR_NO_DATA)) win(false);
        if (!done) {
            win(PeekNamedPipe(pipe,nullptr,0,nullptr,nullptr,nullptr)!=0);
            Sleep(8);
        }
        size-=done;
        p+=done;
    }
}
}
