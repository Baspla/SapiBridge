#include "local.hpp"
#include <thread>
#include <vector>
#include <cstdio>

int main() {
    using namespace bridge;
    auto name=L"\\\\.\\pipe\\SapiBridge-test-"+std::to_wstring(GetCurrentProcessId());
    Handle server(CreateNamedPipeW(name.c_str(),PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE|PIPE_READMODE_BYTE|PIPE_NOWAIT|PIPE_REJECT_REMOTE_CLIENTS,1,65536,65536,0,nullptr));
    Handle client(CreateFileW(name.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr));
    DWORD mode=PIPE_NOWAIT;
    win(SetNamedPipeHandleState(client,&mode,nullptr,nullptr)!=0);
    std::vector<BYTE> expected(230400),actual(expected.size());
    for (size_t i=0;i<expected.size();++i) expected[i]=BYTE(i%251);
    auto deadline=GetTickCount64()+3000;
    auto tick=[&] { require(GetTickCount64()<deadline); };
    bool sent=false;
    std::thread sender([&] {
        try {
            transfer(server,expected.data(),DWORD(expected.size()),true,tick);
            sent=true;
        } catch (...) {}
    });
    size_t read=0;
    try {
        while (read<actual.size()) {
            auto n=std::min<size_t>(8192,actual.size()-read);
            transfer(client,actual.data()+read,DWORD(n),false,tick);
            read+=n;
            Sleep(2);
        }
    } catch (...) {}
    sender.join();
    printf("Received %zu of %zu bytes\n",read,expected.size());
    return sent && actual==expected ? 0 : 1;
}
