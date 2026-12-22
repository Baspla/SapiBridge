#pragma once
#include "local.hpp"
#include "audio.hpp"

namespace bridge {
inline void managedSpeak(const Config& cfg,const std::wstring& text,Output& out) {
    const auto root=binaryDir().parent_path();
    const auto host=root/L"SapiBridge.Host.exe";
    const auto name=pipeName(root);
    const auto start=GetTickCount64();
    auto tick=[&] {
        out.poll();
        if (GetTickCount64()-start>=DWORD(cfg.timeout)) throw HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    };
    Handle pipe,process;
    for (;;) {
        tick();
        pipe.value=CreateFileW(name.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,
            SECURITY_SQOS_PRESENT|SECURITY_IDENTIFICATION,nullptr);
        if (pipe.value!=INVALID_HANDLE_VALUE) break;
        DWORD error=GetLastError();
        if (error==ERROR_FILE_NOT_FOUND && !process.value) {
            STARTUPINFOW si{sizeof si};
            PROCESS_INFORMATION pi{};
            win(CreateProcessW(host.c_str(),nullptr,nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                nullptr,root.c_str(),&si,&pi)!=0);
            CloseHandle(pi.hThread);
            process.value=pi.hProcess;
        } else if (error!=ERROR_PIPE_BUSY && error!=ERROR_FILE_NOT_FOUND)
            throw HRESULT_FROM_WIN32(error);
        else if (error==ERROR_FILE_NOT_FOUND && WaitForSingleObject(process,0)==WAIT_OBJECT_0)
            throw HRESULT(E_FAIL);
        Sleep(20);
    }
    ULONG pid{};
    win(GetNamedPipeServerProcessId(pipe,&pid)!=0);
    Handle server(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid));
    std::wstring actual(32768,0);
    DWORD length=DWORD(actual.size());
    win(QueryFullProcessImageNameW(server,0,actual.data(),&length)!=0);
    actual.resize(length);
    require(fs::equivalent(host,actual));
    DWORD mode=PIPE_NOWAIT;
    win(SetNamedPipeHandleState(pipe,&mode,nullptr,nullptr)!=0);

    auto body=cfg.body;
    body.erase("response_format");
    body["text"]=utf8(text);
    auto payload=Json{{"model",body.at("model")},{"rate",cfg.rate},{"request",body}}.dump();
    require(payload.size()<=maxRequest);
    DWORD n=DWORD(payload.size());
    transfer(pipe,&n,sizeof n,true,tick);
    transfer(pipe,payload.data(),n,true,tick);
    bool first=true;
    for (;;) {
        transfer(pipe,&n,sizeof n,false,tick);
        if (!n) break;
        require(n<=maxChunk && n%2==0);
        if (first && cfg.timing) cfg.trace(L"managed first audio (ms)",DWORD(GetTickCount64()-start));
        first=false;
        BYTE samples[8192];
        while (n) {
            DWORD bytes=std::min<DWORD>(sizeof samples,n);
            transfer(pipe,samples,bytes,false,tick);
            out.write(samples,bytes);
            n-=bytes;
        }
    }
    require(!first);
    BYTE ack=1;
    transfer(pipe,&ack,1,true,tick);
}
}
