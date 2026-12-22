#include "config.hpp"
#include <sapi.h>
#include <sapiddk.h>
#include <wrl/client.h>
#include <cstdio>

int wmain(int argc,wchar_t** argv) {
    try {
        if (argc==2) {
            std::ifstream input(std::filesystem::path(argv[1]),std::ios::binary);
            auto root=bridge::Json::parse(input);
            bridge::require(!root.at("voices").empty());
            for (const auto& v:root.at("voices"))
                bridge::Config{}.load(argv[1],v.at("id").get<std::string>());
            return 0;
        }
        auto dll=LoadLibraryW(L"SapiBridge.dll");
        bridge::win(dll!=nullptr);
#pragma warning(suppress:4191)
        auto unload=reinterpret_cast<decltype(&DllCanUnloadNow)>(GetProcAddress(dll,"DllCanUnloadNow"));
#pragma warning(suppress:4191)
        auto get=reinterpret_cast<decltype(&DllGetClassObject)>(GetProcAddress(dll,"DllGetClassObject"));
        bridge::require(unload && get && unload()==S_OK);
        CLSID id{};
        bridge::check(CLSIDFromString(L"{B763DB86-45EA-47AC-9144-3791FA21AC60}",&id));
        Microsoft::WRL::ComPtr<IClassFactory> factory;
        bridge::check(get(id,IID_PPV_ARGS(&factory)));
        bridge::require(unload()==S_FALSE);
        Microsoft::WRL::ComPtr<ISpTTSEngine> engine;
        bridge::check(factory->CreateInstance(nullptr,IID_PPV_ARGS(&engine)));
        factory.Reset();
        bridge::require(unload()==S_FALSE);
        engine.Reset();
        bridge::require(unload()==S_OK);
        FreeLibrary(dll);
        return 0;
    } catch (...) {
        puts(argc==2?"Invalid voice configuration":"COM lifetime test failed");
        return 1;
    }
}
