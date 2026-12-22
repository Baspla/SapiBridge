    static bool resumable(const Variant& v) { return saved(v)>0; }
    HWND preset{},field{},entry{},choice{},flag{},hint{},bio{},source{},bar{},advanced{};
    Json values=Json::object();
    std::vector<Json> fields;
    int active=-1;
    bool updating=false;
    ULONGLONG started=0;
    uint64_t initial=0;
    static uint64_t saved(const Variant& v) {
        auto path=v.cache;
        path+=L".part";
        std::error_code ec;
        auto n=fs::file_size(path,ec);
        return ec || n>=v.size?0:n;
    }
    void displayField() {
        updating=true;
        active=ComboBox_GetCurSel(field);
        for(auto h:{entry,choice,flag}) ShowWindow(h,SW_HIDE);
        set(hint,L"");
        if(active>=0) {
            auto& o=fields.at(active);
            auto key=o.at("name").get<std::string>();
            auto type=o.at("type").get<std::string>();
            Json v=values.contains(key)?values.at(key):o.value("default",Json(nullptr));
            Str help=o.value("required",false)?L"Required":L"Optional";
            for(auto& [k,label]:std::vector<std::pair<std::string,Str>>{
                {"minimum",L"   min "},{"maximum",L"   max "},{"exclusive_minimum",L"   > "},
                {"exclusive_maximum",L"   < "},{"default",L"   default "}})
                if(o.contains(k)) help+=label+wide(o[k].dump());
            set(hint,help);
            if(o.contains("choices") && o["choices"].is_array() && !o["choices"].empty()) {
                std::vector<Str> labels{L"Model default"};
                int index=0;
                for(auto& item:o["choices"]) {
                    labels.push_back(wide(item.is_string()?item.get<std::string>():item.dump()));
                    if(item==v) index=int(labels.size())-1;
                }
                fill(choice,labels);
                ComboBox_SetCurSel(choice,index);
                ShowWindow(choice,SW_SHOW);
            } else if(type=="bool" || type=="boolean") {
                Button_SetCheck(flag,v.is_boolean() && v.get<bool>()?BST_CHECKED:BST_UNCHECKED);
                ShowWindow(flag,SW_SHOW);
            } else {
                set(entry,v.is_null()?L"":wide(v.is_string()?v.get<std::string>():v.dump()));
                ShowWindow(entry,SW_SHOW);
            }
        }
        updating=false;
    }
    bool saveField() {
        if(active<0) return true;
        auto& o=fields.at(active);
        auto key=o.at("name").get<std::string>();
        Json v;
        if(GetWindowLongW(choice,GWL_STYLE)&WS_VISIBLE) {
            int i=ComboBox_GetCurSel(choice);
            if(i>0) v=o["choices"].at(i-1);
        } else if(GetWindowLongW(flag,GWL_STYLE)&WS_VISIBLE) v=Button_GetCheck(flag)==BST_CHECKED;
        else {
            auto s=utf8(text(entry));
            if(!s.empty()) {
                if(o.at("type")=="string") v=s;
                else v=Json::parse(s,nullptr,false);
            }
        }
        if((v.is_null() && o.value("required",false)) ||
           (!v.is_null() && !validOption(o,v))) {
            set(status,L"Check "+wide(key)+L". Use the displayed limits and a decimal point for numbers.");
            ComboBox_SetCurSel(field,active);
            return false;
        }
        if(v.is_null() || (o.contains("default") && o["default"]==v && !o.value("required",false))) values.erase(key);
        else values[key]=v;
        return true;
    }
    std::vector<double> presetTemperatures;
    void applyPreset(int n) {
        values=Json::object();
        if(n>0) values["temperature"]=presetTemperatures.at(n-1);
        ComboBox_SetCurSel(preset,n);
        displayField();
    }
    void configure() {
        fields.clear();
        presetTemperatures.clear();
        std::vector<Str> presets{L"Model defaults"};
        int initialPreset=0;
        std::vector<Str> labels;
        if(metadata.contains("options")) for(auto& o:metadata.at("options")){
            auto key=o.at("name").get<std::string>();
            if(key=="voice" || key=="language") continue;
            if(key=="temperature" && o.contains("default") && o["default"].is_number()){
                double base=o["default"].get<double>();
                auto addPreset=[&](const Str& label,double t){
                    if(!validOption(o,t)) return;
                    presets.push_back(label);
                    presetTemperatures.push_back(t);
                };
                if(base>0){
                    addPreset(L"More consistent",std::round(base*80)/100);
                    addPreset(L"More expressive",std::round(base*110)/100);
                }
                if(selected().name.starts_with(L"qwen3-tts-") && validOption(o,0.6)){
                    addPreset(L"Natural",0.6);
                    initialPreset=int(presetTemperatures.size());
                }
            }
            fields.push_back(o);
            std::replace(key.begin(),key.end(),'_',' ');
            labels.push_back(wide(key));
        }
        fill(field,labels);
        presets.push_back(L"Custom");
        fill(preset,presets);
        for(auto h:{field,preset,advanced}) EnableWindow(h,!fields.empty());
        applyPreset(initialPreset);
    }
    void openWindowsSettings() {
        wchar_t system[MAX_PATH]{};
        auto n=GetSystemDirectoryW(system,MAX_PATH);
        if(n && n<MAX_PATH) {
            auto control=fs::path(system)/L"control.exe";
            auto panel=L"\""+(fs::path(system)/L"Speech"/L"SpeechUX"/L"sapi.cpl").wstring()+L"\"";
            if(reinterpret_cast<INT_PTR>(ShellExecuteW(window,L"open",control.c_str(),panel.c_str(),
                system,SW_SHOWNORMAL))>32) return;
        }
        set(status,L"Could not open Speech Properties. Open Control Panel and search for Text to Speech.");
    }
    void openLink(const Str& url) {
        if(reinterpret_cast<INT_PTR>(ShellExecuteW(window,L"open",url.c_str(),nullptr,nullptr,SW_SHOW))<=32)
            set(status,L"Could not open the link. Check your default browser.");
    }
    static Str windowsHardware() {
        Str message=L"Windows hardware summary\n\n";
        wchar_t cpu[256]{};
        DWORD size=sizeof cpu;
        if(RegGetValueW(HKEY_LOCAL_MACHINE,L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
            L"ProcessorNameString",RRF_RT_REG_SZ,nullptr,cpu,&size)==ERROR_SUCCESS)
            message+=L"CPU   "+Str(cpu)+L"\n";
        MEMORYSTATUSEX mem{sizeof mem};
        if(GlobalMemoryStatusEx(&mem))
            message+=L"System memory   "+std::to_wstring(mem.ullAvailPhys/1048576)+L" of "+
                std::to_wstring(mem.ullTotalPhys/1048576)+L" MiB available\n";
        std::set<Str> adapters;
        DISPLAY_DEVICEW d{sizeof d};
        for(DWORD i=0;EnumDisplayDevicesW(nullptr,i,&d,0);++i)
            if((d.StateFlags&DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) && adapters.insert(d.DeviceString).second)
                message+=L"Display   "+Str(d.DeviceString)+L"\n";
        return message+L"\nThe runtime device query was unavailable. GPU memory could not be verified.";
    }
    static Str describe(const Json& list) {
        Str result;
        for(auto& d:list.at("devices")){
            auto kind=d.value("kind","");
            result+=(kind=="cpu"?Str(L"CPU"):kind=="igpu"?Str(L"Integrated GPU"):Str(L"GPU"))+
                L"   "+wide(d.value("description",d.value("name","Unknown")))+L"\n";
            if(d.contains("memory_total") && d["memory_total"].is_number_unsigned() && d["memory_total"]!=0){
                if(d.contains("memory_free") && d["memory_free"].is_number_unsigned())
                    result+=std::to_wstring(d["memory_free"].get<uint64_t>()/1048576)+L" MiB free of ";
                result+=std::to_wstring(d["memory_total"].get<uint64_t>()/1048576)+L" MiB total\n";
            }
            result+=L"\n";
        }
        require(!result.empty());
        return result+L"Integrated graphics may share system memory. File size alone does not determine compatibility.";
    }
    Str hardwareSummary() {
        try {return describe(Json::parse(catalog.run(L"devices --json")));}
        catch(...) {return windowsHardware();}
    }
    std::thread query;
    Str response;
    void startQuery(int id) {
        if(query.joinable()) return;
        EnableWindow(GetDlgItem(window,21),FALSE);
        EnableWindow(GetDlgItem(window,22),FALSE);
        set(status,id==21?L"Checking available devices…":L"Checking GitHub for updates…");
        query=std::thread([this,id]{
            if(id==21) response=hardwareSummary();
            else try {response=checkRelease();} catch(...) {response=L"Could not check GitHub. Check your connection or try later.";}
            PostMessageW(window,WM_APP+2,id,0);
        });
    }
    void showQuery(int id) {
        query.join();
        EnableWindow(GetDlgItem(window,21),TRUE);
        EnableWindow(GetDlgItem(window,22),TRUE);
        set(status,L"");
        if(id==21) MessageBoxW(window,response.c_str(),L"PC Specs",MB_OK);
        else {
            auto msg=L"Installed: SapiBridge "+Str(version)+L"\n\n"+response+L"\n\nOpen the GitHub releases page?";
            if(MessageBoxW(window,msg.c_str(),L"Check for updates",MB_YESNO)==IDYES)
                openLink(L"https://github.com/Baspla/SapiBridge/releases");
        }
    }
    bool change(const Json& a) {
        if(library.hive==HKEY_CURRENT_USER){performAction(catalog,library,a);return true;}
        if(runProtected(window,a)) return true;
        set(status,L"Permission request cancelled. Nothing changed.");
        return false;
    }
