#pragma once
#include "catalog.hpp"

namespace bridge {
constexpr wchar_t voiceClass[]=L"{B763DB86-45EA-47AC-9144-3791FA21AC60}";
constexpr wchar_t tokenRoot[]=L"Software\\Microsoft\\Speech\\Voices\\Tokens";
constexpr REGSAM views[]={KEY_WOW64_32KEY,KEY_WOW64_64KEY};
struct Reg {
    HKEY key=nullptr;
    ~Reg() { if (key) RegCloseKey(key); }
    void create(HKEY parent,const Str& name,REGSAM view) {
        DWORD disposition{};
        check(HRESULT_FROM_WIN32(RegCreateKeyExW(parent,name.c_str(),0,nullptr,0,KEY_WRITE|view,
            nullptr,&key,&disposition)));
        require(disposition==REG_CREATED_NEW_KEY);
    }
    void put(const wchar_t* name,const Str& value) {
        check(HRESULT_FROM_WIN32(RegSetValueExW(key,name,0,REG_SZ,
            reinterpret_cast<const BYTE*>(value.c_str()),DWORD((value.size()+1)*sizeof(wchar_t)))));
    }
};

inline bool managedId(const Str& id) {
    GUID guid{};
    return id.size()==42 && id.substr(0,4)==L"sbm-" && id[4]==L'{' &&
        id.back()==L'}' && SUCCEEDED(CLSIDFromString(id.c_str()+4,&guid));
}
struct Library {
    fs::path profiles=binaryDir()/L"profiles";
    HKEY hive=HKEY_LOCAL_MACHINE;
    fs::path path(const Str& id) const {
        require(managedId(id));
        return profiles/(id+L".json");
    }
    std::vector<Str> ids() const {
        std::vector<Str> result;
        if (fs::exists(profiles)) for (auto& f:fs::directory_iterator(profiles)) {
            auto id=f.path().stem().wstring();
            if (managedId(id) && f.path().extension()==L".json") result.push_back(id);
        }
        return result;
    }
    Json read(const Str& id) const {
        std::ifstream input(path(id));
        return Json::parse(input).at("voices").at(0);
    }
    void remove(const Str& id) const {
        const auto file=path(id);
        for (auto view:views) {
            Reg parent;
            auto opened=RegOpenKeyExW(hive,tokenRoot,0,KEY_READ|KEY_WRITE|DELETE|view,&parent.key);
            if (opened==ERROR_FILE_NOT_FOUND) continue;
            check(HRESULT_FROM_WIN32(opened));
            auto name=L"SapiBridge-"+id;
            wchar_t owner[64]{};
            DWORD size=sizeof owner;
            auto result=RegGetValueW(parent.key,name.c_str(),L"ManagerOwner",RRF_RT_REG_SZ,nullptr,owner,&size);
            if (result==ERROR_FILE_NOT_FOUND) continue;
            check(HRESULT_FROM_WIN32(result));
            require(Str(owner)==voiceClass);
            check(HRESULT_FROM_WIN32(RegDeleteTreeW(parent.key,name.c_str())));
        }
        fs::remove(file);
    }
    void add(const Variant& v,const Json& info,const Str& name,const Str& speaker,
             const Str& language,const Json& parameters) const {
        GUID guid{};
        wchar_t value[40]{};
        check(CoCreateGuid(&guid));
        require(StringFromGUID2(guid,value,40)>0);
        Str id=L"sbm-"+Str(value);
        auto voice=profile(v,info,name,speaker,language,id,parameters);
        auto locale=LocaleNameToLCID(language.c_str(),0);
        require(locale!=0);
        wchar_t hex[12];
        swprintf_s(hex,L"%X",unsigned(LANGIDFROMLCID(locale)));
        fs::create_directories(profiles);
        auto file=path(id);
        try {
            std::ofstream output(file);
            output << Json{{"version",1},{"voices",Json::array({voice})}}.dump(2);
            output.close();
            require(output.good());
            Config{}.load(file.wstring(),utf8(id));
            for (auto view:views) {
                if (hive==HKEY_CURRENT_USER && view==KEY_WOW64_32KEY) continue;
                Reg key,attributes;
                key.create(hive,Str(tokenRoot)+L"\\SapiBridge-"+id,view);
                key.put(L"ManagerOwner",voiceClass);
                key.put(nullptr,name);
                key.put(L"CLSID",voiceClass);
                key.put(L"VoiceId",id);
                key.put(L"ConfigPath",file.wstring());
                attributes.create(key.key,L"Attributes",view);
                attributes.put(L"Gender",wide(voice.at("gender").get<std::string>()));
                attributes.put(L"Name",name);
                attributes.put(L"Language",hex);
                attributes.put(L"Vendor",L"SapiBridge");
                attributes.put(L"Age",L"Adult");
            }
        } catch (...) {
            remove(id);
            throw;
        }
    }
};
}
