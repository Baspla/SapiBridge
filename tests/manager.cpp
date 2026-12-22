// Exercise the actual Manager controls and catalog without requiring elevation.
#include "../src/manager.cpp"
#include <cstdio>

int wmain(int argc,wchar_t** argv) {
    using namespace bridge;
    try {
        Manager m;
        m.library.hive=HKEY_CURRENT_USER;
        require(m.library.ids().empty());
        auto& files=m.catalog.entries;
        std::set<Str> models;
        for (auto& f:files) models.insert(f.name);
        printf("%zu models, %zu variants\n",models.size(),files.size());
        require(!Config::validModel("../invalid"));
        auto fixture=Json::parse(R"({"options":[],"sample_rate":22050})");
        auto p=profile(files.front(),fixture,L"Example",L"",L"de",L"example",Json::object());
        require(p["audio"]["sample_rate"]==22050 && !p.contains("voice") && p["parameters"].empty());
        if (argc>1) {
            auto& v=files.front();
            require(!m.catalog.installed(v) && fs::file_size(argv[1])==v.size);
            fs::create_directories(v.cache.parent_path());
            fs::copy_file(argv[1],v.cache);
            m.catalog.pull(v);
            require(m.catalog.installed(v));
        }
        auto w=CreateWindowW(L"STATIC",L"",WS_OVERLAPPED,0,0,840,640,nullptr,nullptr,nullptr,nullptr);
        require(w!=nullptr);
        m.create(w);
        require(ComboBox_GetCount(m.models)==int(models.size()));
        for (int i=0;i<int(models.size());++i) {
            ComboBox_SetCurSel(m.models,i);
            m.chooseModel();
            require(!m.selection.empty());
        }
        if (argc>1) {
            ComboBox_SetCurSel(m.models,0);
            m.chooseModel();
            require(IsWindowEnabled(m.add) && !m.text(m.speaker).empty());
            m.command(6,BN_CLICKED);
            auto ids=m.library.ids();
            require(ids.size()==1);
            auto voice=m.library.read(ids[0]);
            m.library.remove(ids[0]);
            printf("%s\n",voice.dump().c_str());
        }
        DestroyWindow(w);
        return 0;
    } catch (HRESULT h) { printf("Failed %08lx\n",h); }
      catch (const std::exception& e) { puts(e.what()); }
    return 1;
}
