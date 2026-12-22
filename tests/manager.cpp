// Exercise the actual Manager controls and catalog without requiring elevation.
#include "../src/manager.cpp"
#include <cstdio>

int wmain(int argc,wchar_t** argv) {
    using namespace bridge;
    try {
        auto temp=fs::temp_directory_path();
        wchar_t path[MAX_PATH]{};
        require(GetTempFileNameW(temp.c_str(),L"sbr",0,path)!=0);
        Variant sample{};
        sample.cache=path;
        sample.size=10;
        auto partial=sample.cache;
        partial+=L".part";
        fs::rename(sample.cache,partial);
        require(!Manager::resumable(sample));
        fs::resize_file(partial,5);
        require(Manager::resumable(sample));
        fs::resize_file(partial,10);
        require(!Manager::resumable(sample));
        fs::remove(partial);
        require(!Manager::resumable(sample));
        require(releaseVersion("v0.10.0")>releaseVersion("0.3.9"));
        require(releaseVersion("v0.3.0")==releaseVersion("0.3.0"));
        Json example={{"name","Grüße aus Köln"},{"params",{{"seed",123}}}};
        require(decodeAction(encodeAction(example))==example);
        constexpr uint64_t GiB=1024ULL*1024*1024;
        require(!Manager::performanceHint(8*GiB,6*GiB,8).empty());
        require(!Manager::performanceHint(16*GiB,2*GiB,8).empty());
        require(!Manager::performanceHint(16*GiB,8*GiB,4).empty());
        require(Manager::performanceHint(16*GiB,3*GiB,8).empty());
        require(Manager::performanceHint(0,0,0).empty());
        Manager m;
        m.library.hive=HKEY_CURRENT_USER;
        require(m.library.ids().empty());
        require(!m.hardwareSummary().empty());
        require(!Manager::windowsHardware().empty());
        require(Manager::describe(Json::parse(R"({"devices":[{"kind":"igpu","name":"Demo"}]})")).find(L"Demo")!=Str::npos);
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
        require((GetDlgItem(w,105)!=nullptr)==!m.warning.empty());
        require(GetDlgItem(w,27)!=nullptr);
        printf("Performance banner: %s\n",m.warning.empty()?"hidden":"visible");
        require(m.text(GetDlgItem(w,20))==L"Windows Settings");
        require(m.text(GetDlgItem(w,21))==L"PC Specs");
        require(GetDlgItem(w,26)!=nullptr && fs::is_regular_file(Manager::cleanupPath()));
        m.suggestName();
        require(m.text(m.name).starts_with(L"SapiBridge - ") && m.text(m.name).size()<=100);
        require(ComboBox_GetCount(m.models)==int(models.size()));
        for (int i=0;i<int(models.size());++i) {
            ComboBox_SetCurSel(m.models,i);
            m.chooseModel();
            require(!m.selection.empty());
        }
        ComboBox_SetCurSel(m.models,0);
        m.chooseModel();
        if(argc==1 && IsWindowEnabled(m.preview)){
            m.set(m.sample,L"Hello.");
            require(m.previewCommand().find(L"--temperature=\"0.6\"")!=Str::npos);
            auto bytes=m.renderSample(m.previewCommand());
            require(bytes.size()>1000 && m.library.ids().empty());
            printf("Preview: %zu WAV bytes, no registration\n",bytes.size());
        }
        m.metadata=Json::parse(R"({"options":[{"name":"temperature","type":"float","default":0.9,"exclusive_minimum":0},{"name":"seed","type":"int","minimum":0},{"name":"sample","type":"bool","default":true},{"name":"style","type":"string","choices":["one","two"]}]})");
        m.configure();
        if(m.selected().name.starts_with(L"qwen3-tts-")){
            require(m.text(m.preset)==L"Natural" && m.values.at("temperature")==0.6);
            require(m.saveField() && m.values.at("temperature")==0.6);
        }
        m.applyPreset(1);
        require(m.values.at("temperature")==0.72);
        m.set(m.entry,L"0");
        require(!m.saveField());
        m.applyPreset(2);
        require(m.values.at("temperature")==0.99);
        ComboBox_SetCurSel(m.field,1);
        m.displayField();
        m.set(m.entry,L"2.5"); require(!m.saveField());
        m.set(m.entry,L"12"); require(m.saveField() && m.values["seed"]==12);
        ComboBox_SetCurSel(m.field,2); m.displayField();
        Button_SetCheck(m.flag,BST_UNCHECKED); require(m.saveField() && m.values["sample"]==false);
        ComboBox_SetCurSel(m.field,3); m.displayField();
        ComboBox_SetCurSel(m.choice,2); require(m.saveField() && m.values["style"]=="two");
        m.applyPreset(0); require(m.values.empty());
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
