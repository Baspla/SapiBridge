#pragma once
#include <windows.h>
#include <winhttp.h>
#include <json.hpp>
#include <filesystem>
#include <fstream>
#include <set>
#include <memory>

namespace bridge {
using Json = nlohmann::json;

inline void require(bool valid) {
    if (!valid) throw HRESULT(E_INVALIDARG);
}
inline void check(HRESULT hr) {
    if (FAILED(hr)) throw hr;
}
inline void win(bool success) {
    if (!success) throw HRESULT_FROM_WIN32(GetLastError());
}
inline std::string utf8(const std::wstring& text) {
    if (text.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),int(text.size()),nullptr,0,nullptr,nullptr);
    win(n>0);
    std::string result(n,0);
    win(WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),int(text.size()),result.data(),n,nullptr,nullptr)>0);
    return result;
}
inline std::wstring wide(const std::string& text) {
    require(!text.empty() && text.find('\0')==text.npos);
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),nullptr,0);
    win(n>0);
    std::wstring result(n,0);
    win(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),result.data(),n)>0);
    return result;
}
inline int number(const Json& obj,const char* key,int fallback,int low,int high) {
    if (!obj.contains(key)) return fallback;
    const auto& v=obj.at(key);
    require(v.is_number_integer() && v>=low && v<=high);
    return v.get<int>();
}

struct Config {
    bool managed=false;
    bool tone=true, wav=false, mapRate=false, log=false, timing=false, tls=false;
    DWORD rate=24000;
    int timeout=60000, connect=3000;
    INTERNET_PORT port{};
    std::wstring server,path,secret;
    Json body;

    void load(const std::wstring& file,const std::string& id) {
        if (file.empty() && id=="test") return;
        std::ifstream input(std::filesystem::path(file),std::ios::binary);
        require(input.good());
        auto root=Json::parse(input);
        require(root.at("version")==1 && root.at("voices").is_array());
        auto defaults=root.value("defaults",Json::object());
        require(defaults.is_object());
        std::set<std::string> ids;
        for (const auto& v:root.at("voices")) {
            auto key=v.at("id").get<std::string>();
            require(ids.insert(key).second);
            if (key!=id) continue;
            tone=false;
            auto audio=v.value("audio",Json::object());
            auto format=audio.value("format","pcm");
            require(format=="pcm" || format=="wav");
            wav=format=="wav";
            rate=number(audio,"sample_rate",24000,8000,192000);
            number(audio,"channels",1,1,1);
            number(audio,"bits_per_sample",16,16,16);
            // Local inference on a cold CPU or shared GPU can exceed one minute.
            const int limit=v.value("backend","http")=="managed"?600000:60000;
            timeout=number(v,"timeout_ms",number(defaults,"timeout_ms",limit,1,600000),1,600000);
            connect=number(v,"connect_timeout_ms",number(defaults,"connect_timeout_ms",3000,1,600000),1,600000);
            auto level=v.value("log_level",defaults.value("log_level","off"));
            require(level=="off" || level=="error" || level=="debug");
            log=level!="off";
            timing=level=="debug";
            body=v.value("parameters",Json::object());
            require(body.is_object());
            for (auto k:{"model","voice","input","response_format"}) require(!body.contains(k));
            auto backend=v.value("backend","http");
            require(backend=="managed" || backend=="http");
            managed=backend=="managed";
            for (auto k:{"model","voice"}) {
                if (managed && !v.contains(k) && std::string_view(k)=="voice") continue;
                require(v.at(k).is_string() && !v.at(k).get_ref<const std::string&>().empty());
                body[k]=v.at(k);
            }
            body["response_format"]=format;
            mapRate=v.value("map_rate",false);
            require(!mapRate || !body.contains("speed"));
            if (managed) {
                require(!v.contains("endpoint") && !v.contains("api_key_env") && !mapRate && !wav);
                require(validModel(body.at("model").get<std::string>()));
                for (auto k:{"text","type","id"}) require(!body.contains(k));
                continue;
            }
            if (v.contains("api_key_env")) secret=wide(v.at("api_key_env").get<std::string>());
            auto url=wide(v.at("endpoint").get<std::string>());
            require(url.find_first_of(L"\r\n#")==url.npos);
            URL_COMPONENTS parts{};
            parts.dwStructSize=sizeof parts;
            parts.dwHostNameLength=parts.dwUrlPathLength=parts.dwExtraInfoLength=
                parts.dwUserNameLength=parts.dwPasswordLength=DWORD(-1);
            win(WinHttpCrackUrl(url.c_str(),0,0,&parts)!=0);
            tls=parts.nScheme==INTERNET_SCHEME_HTTPS;
            require((tls || parts.nScheme==INTERNET_SCHEME_HTTP) && parts.dwHostNameLength &&
                    !parts.dwUserNameLength && !parts.dwPasswordLength);
            server.assign(parts.lpszHostName,parts.dwHostNameLength);
            port=parts.nPort;
            path=L"/";
            if (parts.dwUrlPathLength) path.assign(parts.lpszUrlPath,parts.dwUrlPathLength);
            if (parts.dwExtraInfoLength) path.append(parts.lpszExtraInfo,parts.dwExtraInfoLength);
        }
        require(!tone);
    }
    static bool validModel(const std::string& id) {
        return !id.empty() && id.size()<=128 && id.front()!='.' && id.back()!='.' &&
            id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.")==id.npos;
    }
    void trace(const wchar_t* label,DWORD value) const {
        if (!log) return;
        wchar_t line[128];
        swprintf_s(line,L"SapiBridge %s %lu (0x%08lx)\n",label,value,value);
        OutputDebugStringW(line);
    }
};
}
