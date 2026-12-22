#pragma once
#include "audio.hpp"
#include "managed.hpp"

namespace bridge {
struct Internet {
    HINTERNET h=nullptr;
    Internet()=default;
    Internet(const Internet&)=delete;
    ~Internet() { close(); }
    void close() {
        if (h) WinHttpCloseHandle(h);
        h=nullptr;
    }
    void set(HINTERNET value) {
        win(value!=nullptr);
        h=value;
    }
};

// Only the SAPI thread touches Output. Keep all buffers alive through HANDLE_CLOSING.
struct Request {
    Internet request;
    HANDLE ready=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    HANDLE closed=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    bool bound=false;
    DWORD error=0, bytes=0;
    BYTE buffer[8192];
    std::string payload;

    static void CALLBACK notify(HINTERNET,DWORD_PTR context,DWORD status,void* info,DWORD length) {
        auto self=reinterpret_cast<Request*>(context);
        if (!self) return;
        switch (status) {
        case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
            SetEvent(self->closed);
            return;
        case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
            self->error=static_cast<WINHTTP_ASYNC_RESULT*>(info)->dwError;
            break;
        case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
            self->bytes=length;
            break;
        case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
        case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
            break;
        default: return;
        }
        SetEvent(self->ready);
    }
    void bind() {
        win(ready && closed);
        win(WinHttpSetStatusCallback(request.h,notify,WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS |
            WINHTTP_CALLBACK_FLAG_HANDLES,0)!=WINHTTP_INVALID_STATUS_CALLBACK);
        auto context=reinterpret_cast<DWORD_PTR>(this);
        win(WinHttpSetOption(request.h,WINHTTP_OPTION_CONTEXT_VALUE,&context,sizeof context)!=0);
        bound=true;
    }
    ~Request() {
        if (bound) {
            request.close();
            WaitForSingleObject(closed,INFINITE);
        }
        if (ready) CloseHandle(ready);
        if (closed) CloseHandle(closed);
    }
    void wait(BOOL started,Output& out,ULONGLONG deadline) {
        win(started!=0);
        for (;;) {
            out.poll();
            if (GetTickCount64()>=deadline) throw HRESULT_FROM_WIN32(ERROR_WINHTTP_TIMEOUT);
            auto result=WaitForSingleObject(ready,20);
            if (result==WAIT_OBJECT_0) break;
            win(result==WAIT_TIMEOUT);
        }
        if (error) throw HRESULT_FROM_WIN32(error);
    }
};

struct Client {
    Handle callbacksDone;
    Internet session,connection;

    ~Client() {
        if (callbacksDone.value) {
            connection.close();
            session.close();
            // HANDLE_CLOSING releases request storage. Wait for callback code to
            // return before COM can unload the engine DLL.
            WaitForSingleObject(callbacksDone,INFINITE);
        }
    }

    void speak(const Config& cfg,const std::wstring& text,Output& out) {
        auto start=GetTickCount64();
        auto deadline=start+cfg.timeout;
        if (!session.h) {
            session.set(WinHttpOpen(L"SapiBridge/1",WINHTTP_ACCESS_TYPE_NO_PROXY,
                nullptr,nullptr,WINHTTP_FLAG_ASYNC));
            Handle done(CreateEventW(nullptr,TRUE,FALSE,nullptr));
            win(WinHttpSetOption(session.h,WINHTTP_OPTION_UNLOAD_NOTIFY_EVENT,
                &done.value,sizeof done.value)!=0);
            std::swap(callbacksDone.value,done.value);
            win(WinHttpSetTimeouts(session.h,cfg.connect,cfg.connect,cfg.timeout,cfg.timeout)!=0);
            connection.set(WinHttpConnect(session.h,cfg.server.c_str(),cfg.port,0));
        }
        auto body=cfg.body;
        body["input"]=utf8(text);
        if (cfg.mapRate) body["speed"]=std::pow(2.0,out.rate/10.0);
        std::wstring headers=L"Content-Type: application/json\r\n";
        if (!cfg.secret.empty()) {
            wchar_t key[8192];
            auto n=GetEnvironmentVariableW(cfg.secret.c_str(),key,DWORD(std::size(key)));
            require(n && n<std::size(key));
            for (DWORD i=0;i<n;++i) require(key[i]>=33 && key[i]<=126);
            headers+=L"Authorization: Bearer ";
            headers+=key;
            headers+=L"\r\n";
        }
        Request r;
        r.payload=body.dump();
        require(r.payload.size()<MAXDWORD);
        r.request.set(WinHttpOpenRequest(connection.h,L"POST",cfg.path.c_str(),nullptr,nullptr,
            nullptr,cfg.tls?WINHTTP_FLAG_SECURE:0));
        auto h=r.request.h;
        DWORD disable=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;
        win(WinHttpSetOption(h,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof disable)!=0);
        r.bind();
        auto length=DWORD(r.payload.size());
        r.wait(WinHttpSendRequest(h,headers.c_str(),DWORD(-1),r.payload.data(),length,length,
            reinterpret_cast<DWORD_PTR>(&r)),out,deadline);
        r.wait(WinHttpReceiveResponse(h,nullptr),out,deadline);
        DWORD status=0,size=sizeof status;
        win(WinHttpQueryHeaders(h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
            nullptr,&status,&size,nullptr)!=0);
        if (status!=200) {
            cfg.trace(L"HTTP status",status);
            throw HRESULT(0x80190000u|status);
        }
        wchar_t type[256];
        size=sizeof type;
        if (WinHttpQueryHeaders(h,WINHTTP_QUERY_CONTENT_TYPE,nullptr,type,&size,nullptr)) {
            if (auto end=wcschr(type,L';')) *end=0;
            require(!_wcsicmp(type,L"application/octet-stream") || !_wcsicmp(type,L"audio/pcm") ||
                !_wcsicmp(type,L"audio/raw") || (cfg.wav && (!_wcsicmp(type,L"audio/wav") ||
                !_wcsicmp(type,L"audio/x-wav") || !_wcsicmp(type,L"audio/wave"))));
        }
        Decoder decoder(cfg,out);
        bool first=true;
        for (;;) {
            r.wait(WinHttpReadData(h,r.buffer,sizeof r.buffer,nullptr),out,deadline);
            if (!r.bytes) break;
            if (first && cfg.timing) cfg.trace(L"first body bytes (ms)",DWORD(GetTickCount64()-start));
            first=false;
            decoder.feed(r.buffer,r.bytes);
        }
        decoder.finish();
    }
};

inline void synthesize(const Config& cfg,const SPVTEXTFRAG* frag,ISpTTSEngineSite* site) {
    Output out{site};
    check(site->GetVolume(&out.volume));
    check(site->GetRate(&out.rate));
    Client client;
    std::wstring text;
    auto flush=[&] {
        while (text.find_first_not_of(L" \t\r\n")!=text.npos) {
            out.beforeAudio=true;
            try {
                out.poll();
                if (cfg.tone) {
                    short tone[9600];
                    for (int i=0;i<9600;++i) tone[i]=short(5000*sin(6.283185307*440*i/24000));
                    out.write(tone,sizeof tone);
                } else if (cfg.managed) managedSpeak(cfg,text,out);
                else client.speak(cfg,text,out);
                break;
            } catch (SkipSentences skip) {
                // Once audio starts, no backend timing is available for seeking.
                long skipped=0;
                while (skipped<skip.count && !text.empty()) {
                    auto end=text.find_first_of(L".!?\n。！？");
                    if (end==text.npos) break;
                    text.erase(0,text.find_first_not_of(L".!?\n。！？ \r\t",end));
                    ++skipped;
                }
                check(site->CompleteSkip(skipped));
            }
        }
        out.beforeAudio=false;
        text.clear();
    };
    for (;frag;frag=frag->pNext) {
        if (site->GetActions() & SPVES_ABORT) return;
        auto action=frag->State.eAction;
        if (action==SPVA_Silence) {
            flush();
            short zeros[1024]{};
            auto samples=uint64_t(frag->State.SilenceMSecs)*cfg.rate/1000;
            while (samples) {
                auto n=std::min<uint64_t>(samples,1024);
                out.write(zeros,size_t(n)*2);
                samples-=n;
            }
        } else if (action==SPVA_Speak || action==SPVA_Pronounce || action==SPVA_SpellOut) {
            for (ULONG i=0;i<frag->ulTextLen;++i) {
                wchar_t c=frag->pTextStart[i];
                text+=c;
                if ((text.size()>=512 && wcschr(L".!?\n。！？",c)) ||
                    (text.size()>=1800 && iswspace(c)) ||
                    (text.size()>=2048 && !IS_HIGH_SURROGATE(c))) flush();
            }
        }
    }
    flush();
}
}
