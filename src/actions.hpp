#pragma once
#include "registration.hpp"
#include <shellapi.h>
#include <array>
#include <charconv>
#include <cmath>

namespace bridge {
inline constexpr wchar_t version[]=L"0.3.0";
inline std::array<int,3> releaseVersion(std::string tag) {
    if (!tag.empty() && tag.front()=='v') tag.erase(0,1);
    std::array<int,3> n{};
    auto end=tag.data()+tag.size();
    const char* p=tag.data();
    for (int i=0;i<3;i++) {
        if(i) require(p!=end && *p++=='.');
        auto result=std::from_chars(p,end,n[i]);
        require(result.ec==std::errc{} && n[i]>=0);
        p=result.ptr;
    }
    require(p==end);
    return n;
}
struct WebHandle {
    HINTERNET h;
    explicit WebHandle(HINTERNET value):h(value){win(h!=nullptr);}
    ~WebHandle(){WinHttpCloseHandle(h);}
};
inline Str checkRelease() {
    WebHandle session(WinHttpOpen(L"SapiBridge/0.3.0",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0));
    WinHttpSetTimeouts(session.h,5000,5000,5000,8000);
    WebHandle server(WinHttpConnect(session.h,L"api.github.com",INTERNET_DEFAULT_HTTPS_PORT,0));
    WebHandle request(WinHttpOpenRequest(server.h,L"GET",L"/repos/Baspla/SapiBridge/releases/latest",
        nullptr,nullptr,nullptr,WINHTTP_FLAG_SECURE));
    win(WinHttpSendRequest(request.h,nullptr,0,nullptr,0,0,0)!=0);
    win(WinHttpReceiveResponse(request.h,nullptr)!=0);
    DWORD code=0,size=sizeof code;
    win(WinHttpQueryHeaders(request.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
        nullptr,&code,&size,nullptr)!=0);
    if(code==404 || code==401) return L"Private repository or no published release. Sign in to GitHub in your browser to check.";
    if(code==403 || code==429) return L"GitHub limited access. Try again later or check in your browser.";
    require(code==200);
    std::string body;
    DWORD count=0;
    char data[8192];
    do {
        win(WinHttpReadData(request.h,data,sizeof data,&count)!=0);
        body.append(data,count);
        require(body.size()<1024*1024);
    } while(count);
    auto tag=Json::parse(body).at("tag_name").get<std::string>();
    return (releaseVersion(tag)>releaseVersion(utf8(version))?L"Update available: ":L"Up to date. Latest release: ")+wide(tag);
}
inline bool validOption(const Json& o,const Json& value) {
    auto type=o.at("type").get<std::string>();
    if(o.contains("choices") && o["choices"].is_array() &&
        std::find(o["choices"].begin(),o["choices"].end(),value)==o["choices"].end()) return false;
    if(type=="bool" || type=="boolean") return value.is_boolean();
    if(type=="string") return value.is_string();
    if(type=="int" && !value.is_number_integer()) return false;
    if(!value.is_number()) return false;
    double x=value.get<double>();
    return std::isfinite(x) && (!o.contains("minimum") || x>=o["minimum"].get<double>()) &&
        (!o.contains("maximum") || x<=o["maximum"].get<double>()) &&
        (!o.contains("exclusive_minimum") || x>o["exclusive_minimum"].get<double>()) &&
        (!o.contains("exclusive_maximum") || x<o["exclusive_maximum"].get<double>());
}
inline Str encodeAction(const Json& action) {
    Str out;
    for(unsigned char c:action.dump()){
        constexpr wchar_t hex[]=L"0123456789abcdef";
        out+=hex[c>>4]; out+=hex[c&15];
    }
    require(out.size()<30000);
    return out;
}
inline Json decodeAction(const Str& s) {
    require(s.size()%2==0);
    std::string out;
    for(size_t i=0;i<s.size();i+=2) {
        unsigned int b{};
        auto pair=utf8(s.substr(i,2));
        auto r=std::from_chars(pair.data(),pair.data()+pair.size(),b,16);
        require(r.ec==std::errc{} && r.ptr==pair.data()+pair.size() && b<=255);
        out+=char(b);
    }
    return Json::parse(out);
}
// Resolve IDs against the installed catalog. Never take a path or command from the caller.
inline void performAction(Catalog& catalog,Library& library,const Json& action) {
    auto op=action.at("op").get<std::string>();
    auto key=wide(action.at("key").get<std::string>());
    if(op=="remove"){require(managedId(key)); library.remove(key); return;}
    for(auto& v:catalog.entries) if(v.key==key){
        if(op=="delete"){
            for(auto& id:library.ids()) require(library.read(id).at("model")!=utf8(key));
            fs::remove(catalog.file(v));
            fs::remove(catalog.file(v).wstring()+L".managed");
        } else if(op=="pull"){
            require(!catalog.installed(v));
            catalog.pull(v);
        } else {
            require(op=="add");
            auto info=catalog.info(v);
            auto params=action.at("params");
            require(params.is_object());
            for(auto& o:info.at("options")){
                auto k=o.at("name").get<std::string>();
                if(params.contains(k)) require(validOption(o,params.at(k)));
            }
            library.add(v,info,wide(action.at("name")),wide(action.at("speaker")),wide(action.at("language")),params);
        }
        return;
    }
    require(false);
}
inline Str cancelName(DWORD pid){return L"Local\\SapiBridge.Stop."+std::to_wstring(pid);}
inline bool runProtected(HWND w,const Json& action,const std::atomic<bool>* stop=nullptr) {
    auto file=binaryDir()/L"SapiBridge Manager.exe";
    auto args=L"--apply "+encodeAction(action);
    Handle signal;
    if(stop){
        signal.value=CreateEventW(nullptr,TRUE,FALSE,cancelName(GetCurrentProcessId()).c_str());
        win(signal.value!=nullptr);
        ResetEvent(signal);
        args+=L" "+std::to_wstring(GetCurrentProcessId());
    }
    SHELLEXECUTEINFOW se{sizeof se};
    se.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC;
    se.hwnd=w; se.lpVerb=L"runas"; se.lpFile=file.c_str(); se.lpParameters=args.c_str(); se.nShow=SW_HIDE;
    if(!ShellExecuteExW(&se)){
        if(GetLastError()==ERROR_CANCELLED) return false;
        win(false);
    }
    Handle child(se.hProcess);
    while(WaitForSingleObject(child,100)==WAIT_TIMEOUT)
        if(stop && *stop) SetEvent(signal);
    DWORD result{};
    win(GetExitCodeProcess(child,&result)!=0);
    require(!result);
    return true;
}
}
