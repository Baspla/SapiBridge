#include "local.hpp"
#include <wincrypt.h>
#include <vector>

namespace bridge {
struct Worker {
    Handle job{CreateJobObjectW(nullptr,nullptr)};
    Handle input,output;
    std::string pending;

    std::string modelId;
    DWORD sampleRate=0;
    Worker(const fs::path& root,const std::string& id):modelId(id) {
        const auto runtime=root/L"runtime";
        const auto exe=runtime/L"speech.exe";
        require(Config::validModel(id));
        const auto model=root/L"models"/(wide(id)+L".gguf");
        require(fs::is_regular_file(model));
        std::wstring cmd=L"\""+exe.wstring()+L"\" worker \""+model.wstring()+L"\"";
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        win(SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof limits)!=0);
        SECURITY_ATTRIBUTES sa{sizeof sa,nullptr,TRUE};
        Handle in,out;
        win(CreatePipe(&in.value,&input.value,&sa,65536)!=0);
        win(CreatePipe(&output.value,&out.value,&sa,65536)!=0);
        win(SetHandleInformation(input,HANDLE_FLAG_INHERIT,0)!=0);
        win(SetHandleInformation(output,HANDLE_FLAG_INHERIT,0)!=0);
        Handle errors(CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,nullptr));
        STARTUPINFOW si{sizeof si};
        si.dwFlags=STARTF_USESTDHANDLES;
        si.hStdInput=in;
        si.hStdOutput=out;
        si.hStdError=errors;
        PROCESS_INFORMATION pi{};
        win(CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|CREATE_SUSPENDED,
            nullptr,runtime.c_str(),&si,&pi)!=0);
        Handle process(pi.hProcess), thread(pi.hThread);
        if (!AssignProcessToJobObject(job,process)) {
            TerminateProcess(process,1);
            throw HRESULT(E_FAIL);
        }
        win(ResumeThread(thread)!=DWORD(-1));
    }

    template<class Tick>
    Json next(Tick tick) {
        for (;;) {
            tick();
            auto end=pending.find('\n');
            if (end!=pending.npos) {
                auto message=Json::parse(pending.begin(),pending.begin()+end);
                pending.erase(0,end+1);
                return message;
            }
            require(pending.size()<2*maxChunk);
            DWORD available{};
            win(PeekNamedPipe(output,nullptr,0,nullptr,&available,nullptr)!=0);
            if (!available) { Sleep(8); continue; }
            char block[16384];
            DWORD count{};
            win(ReadFile(output,block,std::min<DWORD>(sizeof block,available),&count,nullptr)!=0);
            require(count>0);
            pending.append(block,count);
        }
    }

    template<class Tick>
    void render(Json request,HANDLE pipe,Tick tick) {
        require(request.is_object() && request.at("text").is_string());
        request.erase("model");
        request["type"]="synthesize";
        request["id"]="1";
        auto line=request.dump()+"\n";
        require(line.size()<=maxRequest+128);
        DWORD written{};
        win(WriteFile(input,line.data(),DWORD(line.size()),&written,nullptr)!=0);
        require(written==line.size());
        uint64_t samples=0;
        unsigned sequence=0;
        for (;;) {
            auto msg=next(tick);
            require(msg.at("id")=="1");
            auto type=msg.at("type");
            if (type=="progress") continue;
            if (type=="end") {
                require(samples && msg.at("samples")==samples && msg.at("stop")=="complete");
                DWORD end=0;
                transfer(pipe,&end,sizeof end,true,tick);
                BYTE ack{};
                transfer(pipe,&ack,1,false,tick);
                return;
            }
            require(type=="chunk" && msg.at("seq")==sequence++);
            const auto& pcm=msg.at("pcm").get_ref<const std::string&>();
            DWORD size=DWORD(pcm.size());
            std::vector<BYTE> bytes(size);
            win(CryptStringToBinaryA(pcm.data(),size,CRYPT_STRING_BASE64,bytes.data(),&size,nullptr,nullptr)!=0);
            require(size && size<=maxChunk && size%2==0);
            samples+=size/2;
            transfer(pipe,&size,sizeof size,true,tick);
            transfer(pipe,bytes.data(),size,true,tick);
        }
    }
};

int serve() {
    auto root=binaryDir();
    auto name=pipeName(root);
    // One instance wins concurrent startup. No worker exists until a request arrives.
    Handle pipe(CreateNamedPipeW(name.c_str(),PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE|PIPE_READMODE_BYTE|PIPE_NOWAIT|PIPE_REJECT_REMOTE_CLIENTS,
        1,65536,65536,0,nullptr));
    auto idle=300;
    if (fs::exists(root/L"runtime.json")) {
        std::ifstream input(root/L"runtime.json");
        idle=number(Json::parse(input),"idle_seconds",300,1,3600);
    }
    std::unique_ptr<Worker> worker;
    auto last=GetTickCount64();
    for (;;) {
        if (!ConnectNamedPipe(pipe,nullptr)) {
            DWORD error=GetLastError();
            if (error==ERROR_NO_DATA) { DisconnectNamedPipe(pipe); continue; }
            if (error==ERROR_PIPE_LISTENING) {
                if (GetTickCount64()-last>=DWORD(idle*1000)) return 0;
                Sleep(50);
                continue;
            }
            if (error!=ERROR_PIPE_CONNECTED) return 1;
        }
        try {
            auto deadline=GetTickCount64()+5000;
            auto tick=[&] {
                require(GetTickCount64()<deadline);
                win(PeekNamedPipe(pipe,nullptr,0,nullptr,nullptr,nullptr)!=0);
            };
            DWORD size{};
            transfer(pipe,&size,sizeof size,false,tick);
            require(size>0 && size<=maxRequest);
            std::string payload(size,0);
            transfer(pipe,payload.data(),size,false,tick);
            auto envelope=Json::parse(payload);
            auto id=envelope.at("model").get<std::string>();
            require(Config::validModel(id));
            deadline=GetTickCount64()+600000;
            if (worker && worker->modelId!=id) worker.reset();
            if (!worker) {
                worker=std::make_unique<Worker>(root,id);
                auto ready=worker->next(tick);
                require(ready.at("type")=="ready" && ready.at("protocol")==4 &&
                    ready.at("version")=="0.20.0" && ready.at("model").at("task")=="synthesis");
                worker->sampleRate=ready.at("model").at("sample_rate").get<DWORD>();
            }
            require(worker->sampleRate==envelope.at("rate"));
            worker->render(std::move(envelope.at("request")),pipe,tick);
        } catch (...) {
            // A disconnected or cancelled stream must never spill into the next request.
            worker.reset();
        }
        DisconnectNamedPipe(pipe);
        last=GetTickCount64();
    }
}
}
int wmain() {
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    try { return bridge::serve(); }
    catch (...) { return 1; }
}
