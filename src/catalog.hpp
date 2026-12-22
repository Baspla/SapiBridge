#pragma once
#include "local.hpp"
#include <vector>
#include <algorithm>
#include <atomic>

namespace bridge {
using Str=std::wstring;

struct Variant {
    Str name,type,key;
    uint64_t size;
    fs::path cache;
    Str recommended,source;
    bool defaultType=false,voiceFiles=false;
    std::vector<Str> languages;
};
struct Catalog {
    HANDLE stopEvent=nullptr;
    std::atomic<bool> cancel{false};
    mutable std::atomic<int> progress{0};
    fs::path root=binaryDir();
    fs::path models=root/L"models";
    std::vector<Variant> entries;

    // No shell and no PATH lookup. The private runtime pins downloads by SHA-256.
    std::string run(const Str& args,bool download=false,const std::atomic<bool>* stop=nullptr) const {
        auto exe=root/L"runtime"/L"speech.exe";
        auto cmd=L"\""+exe.wstring()+L"\" "+args;
        SECURITY_ATTRIBUTES sa{sizeof sa,nullptr,TRUE};
        Handle reader,writer;
        win(CreatePipe(&reader.value,&writer.value,&sa,0)!=0);
        win(SetHandleInformation(reader,HANDLE_FLAG_INHERIT,0)!=0);
        Handle nullFile(CreateFileW(L"NUL",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
            &sa,OPEN_EXISTING,0,nullptr));
        STARTUPINFOW si{sizeof si};
        si.dwFlags=STARTF_USESTDHANDLES;
        si.hStdInput=nullFile;
        si.hStdOutput=writer;
        si.hStdError=download?writer.value:nullFile.value;
        PROCESS_INFORMATION pi{};
        win(CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,
            exe.parent_path().c_str(),&si,&pi)!=0);
        Handle process(pi.hProcess),thread(pi.hThread);
        CloseHandle(writer.value);
        writer.value=nullptr;
        std::string output;
        char buf[16384];
        const auto start=GetTickCount64();
        for (;;) {
            DWORD available=0,n=0;
            if (!PeekNamedPipe(reader,nullptr,0,nullptr,&available,nullptr)) break;
            if ((stop && *stop) || (download && (cancel || (stopEvent && WaitForSingleObject(stopEvent,0)==WAIT_OBJECT_0))) || GetTickCount64()-start>(download?14400000ULL:stop?240000ULL:args==L"devices --json"?45000ULL:15000ULL) ||
                output.size()>8*1024*1024) {
                TerminateProcess(process,1);
                throw HRESULT_FROM_WIN32(ERROR_TIMEOUT);
            }
            if (!available) { Sleep(15); continue; }
            win(ReadFile(reader,buf,std::min<DWORD>(sizeof buf,available),&n,nullptr)!=0);
            output.append(buf,n);
            if (download) {
                auto end=output.rfind('%');
                if (end!=output.npos) {
                    auto pos=output.find_last_not_of("0123456789",end-1)+1;
                    if (end>pos && end-pos<=3)
                        progress=std::min(100,std::stoi(output.substr(pos,end-pos)));
                }
            }
        }
        DWORD code{};
        require(WaitForSingleObject(process,5000)==WAIT_OBJECT_0 && GetExitCodeProcess(process,&code) && !code);
        return output;
    }

    Catalog() {
        auto cache=models/L"downloads";
        win(SetEnvironmentVariableW(L"SPEECH_MODEL_DIR",cache.c_str())!=0);
        auto catalog=Json::parse(run(L"models --json"));
        require(catalog.at("version")=="0.20.0");
        for (auto& m:catalog.at("models")) {
            if (m.at("task")!="synthesis") continue;
            for (auto& f:m.at("files")) {
                Variant v{};
                v.name=wide(m.at("name").get<std::string>());
                v.type=wide(f.at("type").get<std::string>());
                v.defaultType=m.at("type")==f.at("type");
                v.voiceFiles=m.value("voice_files",false);
                v.source=wide(m.value("repository",""));
                for(auto& lang:m.at("start")) v.recommended+=wide(lang.get<std::string>())+L" ";
                v.key=v.name+L"-"+v.type;
                require(Config::validModel(utf8(v.key)));
                v.size=f.at("size").get<uint64_t>();
                v.cache=wide(f.at("path").get<std::string>());
                require(v.cache.parent_path().parent_path().parent_path()==cache);
                for (auto& l:m.at("languages")) v.languages.push_back(wide(l.get<std::string>()));
                entries.push_back(v);
            }
        }
        require(!entries.empty());
    }
    fs::path file(const Variant& v) const { return models/(v.key+L".gguf"); }
    bool installed(const Variant& v) const {
        return fs::is_regular_file(file(v)) && fs::file_size(file(v))==v.size;
    }
    void pull(const Variant& v) const {
        fs::create_directories(models);
        run(L"pull "+v.name+L":"+v.type,true);
        require(fs::file_size(v.cache)==v.size);
        std::ofstream marker(file(v).wstring()+L".managed");
        marker << "SapiBridge";
        marker.close();
        require(marker.good());
        fs::rename(v.cache,file(v));
    }
    Json info(const Variant& v) const {
        require(installed(v));
        auto data=Json::parse(run(L"info \""+file(v).wstring()+L"\" --json"));
        require(data.at("task")=="synthesis");
        return data;
    }
};

inline std::vector<Str> choices(const Json& info,const std::string& field) {
    std::vector<Str> values;
    for (auto& opt:info.at("options")) {
        if (opt.at("name")!=field) continue;
        if (opt.contains("choices") && opt.at("choices").is_array())
            for (auto& choice:opt.at("choices")) values.push_back(wide(choice.get<std::string>()));
    }
    return values;
}

inline Json profile(const Variant& v,const Json& info,const Str& name,const Str& speaker,
                    const Str& lang,const Str& id,const Json& parameters) {
    require(!name.empty() && name.size()<=100 && parameters.is_object());
    Json voice={{"backend","managed"},{"model",utf8(v.key)},{"id",utf8(id)},
        {"name",utf8(name)},{"language",utf8(lang)},{"gender","Neutral"},
        {"audio",{{"format","pcm"},{"sample_rate",info.at("sample_rate")}}},{"parameters",parameters}};
    if (!speaker.empty()) {
        auto speakers=choices(info,"voice");
        bool known=std::find(speakers.begin(),speakers.end(),speaker)!=speakers.end();
        if (info.contains("voices")) for (auto& s:info.at("voices"))
            if (s.at("name")==utf8(speaker)) known=true;
        require(known);
        voice["voice"]=utf8(speaker);
        if (info.contains("voices")) for (auto& s:info.at("voices")) {
            if (s.at("name")!=voice.at("voice")) continue;
            if (s.value("gender","")=="male") voice["gender"]="Male";
            if (s.value("gender","")=="female") voice["gender"]="Female";
        }
    }
    bool language=false;
    for (auto& opt:info.at("options")) {
        auto k=opt.at("name").get<std::string>();
        if (k=="language") language=true;
        if (opt.value("required",false) && !parameters.contains(k))
            require((k=="voice" && !speaker.empty()) || k=="language");
    }
    for (auto& param:parameters.items()) {
        bool supported=false;
        for (auto& opt:info.at("options")) if (opt.at("name")==param.key()) supported=true;
        require(supported && param.key()!="voice" && param.key()!="language");
    }
    if (language) voice["parameters"]["language"]=utf8(lang);
    return voice;
}
}
