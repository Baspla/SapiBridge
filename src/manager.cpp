#include "actions.hpp"
#include <mmsystem.h>
#pragma comment(lib,"winmm.lib")
#include <commctrl.h>
#include <shellapi.h>
#include <thread>
#include <windowsx.h>
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace bridge {
namespace {
constexpr UINT finished=WM_APP+1;
struct Manager {
    // A startup hint, not a model compatibility check. Zero means unknown.
    static Str performanceHint(uint64_t total,uint64_t free,DWORD processors) {
        constexpr uint64_t GiB=1024ULL*1024*1024;
        if(total && (total<=8*GiB || free<3*GiB))
            return L"Limited memory may slow speech. Close unused apps or preview a smaller model first.";
        if(processors && processors<=4)
            return L"Speech may lag on this processor. Try Preview with a smaller model before adding a voice.";
        return {};
    }
    static Str systemHint() {
        MEMORYSTATUSEX memory{sizeof memory};
        SYSTEM_INFO cpu{};
        GetNativeSystemInfo(&cpu);
        if(!GlobalMemoryStatusEx(&memory)) return performanceHint(0,0,cpu.dwNumberOfProcessors);
        return performanceHint(memory.ullTotalPhys,memory.ullAvailPhys,cpu.dwNumberOfProcessors);
    }
    Str warning=systemHint();
    static constexpr int bannerHeight=36;
    int bannerOffset() const { return warning.empty()?0:bannerHeight; }
    static constexpr COLORREF amber=RGB(255,241,203);
    Catalog catalog;
    Library library;
    HWND window{},models{},variants{},speaker{},language{},name{},status{},details{},
         download{},add{},voices{},remove{},discard{};
    HFONT font{},heading{};
    std::vector<size_t> selection;
    std::vector<Str> ids;
    Json metadata;
    bool busy=false;
    std::thread task;
    ~Manager() {
        stopPreview=true;
        if(query.joinable()) query.join();
        if (task.joinable()) task.join();
        DeleteObject(font);
        DeleteObject(heading);
    }
    const Variant& selected() const {
        return catalog.entries.at(selection.at(ComboBox_GetCurSel(variants)));
    }
    static Str text(HWND h) {
        Str s(GetWindowTextLengthW(h)+1,0);
        s.resize(GetWindowTextW(h,s.data(),int(s.size())));
        return s;
    }
    static void set(HWND h,const Str& s) { SetWindowTextW(h,s.c_str()); }
    static void fill(HWND h,const std::vector<Str>& options) {
        ComboBox_ResetContent(h);
        for (auto& s:options) ComboBox_AddString(h,s.c_str());
        ComboBox_SetCurSel(h,0);
    }
    void listVoices() {
        ListBox_ResetContent(voices);
        ids=library.ids();
        for (auto& id:ids) {
            Str label=L"Unreadable profile  "+id;
            try {
                auto p=library.read(id);
                label=wide(p.at("name").get<std::string>())+L"    /    "+
                    wide(p.at("language").get<std::string>())+L"    /    "+wide(p.at("model").get<std::string>());
            } catch (...) {}
            ListBox_AddString(voices,label.c_str());
        }
        EnableWindow(remove,FALSE);
    }
    void suggestName() {
        auto phrase=sampleText(text(language));
        SendMessageW(sample,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(phrase.c_str()));
        auto s=text(speaker);
        auto suggested=L"SapiBridge - "+selected().name+(s.empty()?L"":L" - "+s)+L" ("+text(language)+L")";
        if(suggested.size()>100){
            suggested.resize(100);
            if(IS_HIGH_SURROGATE(suggested.back())) suggested.pop_back();
        }
        set(name,suggested);
    }
#include "controls.inc"
#include "preview.inc"
    void chooseSpeaker() {
        if (metadata.contains("voices")) for (auto& s:metadata.at("voices")) {
            if (s.at("name")!=utf8(text(speaker))) continue;
            set(bio,wide(s.value("description",""))+L"   "+wide(s.value("gender",""))+L"   "+wide(s.value("language","")));
            auto code=s.value("language","");
            if (!code.empty()) {
                int index=ComboBox_FindStringExact(language,-1,wide(code).c_str());
                if (index>=0) ComboBox_SetCurSel(language,index);
            }
        }
        suggestName();
    }
    void chooseFile() {
        auto& v=selected();
        bool ready=catalog.installed(v);
        set(download,resumable(v)?L"Resume":L"Download");
        EnableWindow(download,!ready);
        EnableWindow(source,!v.source.empty());
        EnableWindow(speaker,FALSE);
        set(bio,L"");
        metadata=Json::object();
        configure();
        EnableWindow(discard,ready);
        EnableWindow(add,FALSE);
        EnableWindow(preview,FALSE);
        fill(speaker,{});
        fill(language,v.languages);
        set(name,L"");

        Str label=L"Languages   ";
        for (auto& l:v.languages) label+=l+L"  ";
        if(!v.recommended.empty()) label+=L"    Recommended for "+v.recommended;
        if(v.voiceFiles) label+=L"    Supports voice files";
        set(details,label);
        set(status,resumable(v)?std::to_wstring(saved(v)/1048576)+L" MiB saved. Select Resume to continue.":L"Download a model to choose a speaker. Speech runs locally after download.");
        if (!ready) return;
        metadata=catalog.info(v);
        configure();
        auto options=choices(metadata,"voice");
        if (options.empty() && metadata.contains("voices"))
            for (auto& s:metadata.at("voices")) options.push_back(wide(s.at("name").get<std::string>()));
        bool required=false;
        for (auto& opt:metadata.at("options")) {
            if (opt.at("name")=="voice") required=opt.value("required",false);
        }
        fill(speaker,options);
        EnableWindow(speaker,!options.empty());
        auto langs=choices(metadata,"language");
        langs.erase(std::remove(langs.begin(),langs.end(),L"auto"),langs.end());
        if (!langs.empty()) fill(language,langs);
        chooseSpeaker();
        auto rate=metadata.at("sample_rate").get<int>();
        auto license=metadata.value("license","");
        set(details,L"Installed     "+std::to_wstring(rate)+L" Hz     "+(license.empty()?L"Unknown license":wide(license)));
        bool supported=(!required || !options.empty()) && !text(language).empty();
        EnableWindow(add,supported);
        EnableWindow(preview,supported);
        set(status,supported?L"Choose a speaker and language, then add a voice to Windows.":
            L"This model requires additional voice data or language support. Choose another model.");
    }
    void chooseModel() {
        selection.clear();
        std::vector<Str> files;
        for (size_t i=0;i<catalog.entries.size();++i) {
            auto& v=catalog.entries[i];
            if (v.name!=text(models)) continue;
            selection.push_back(i);
            files.push_back(v.type+(v.defaultType?L" • Default":L"")+L"  "+std::to_wstring(v.size/1048576)+L" MiB"+
                (catalog.installed(v)?L"  ✓":L""));
        }
        fill(variants,files);
        for(size_t i=0;i<selection.size();++i) if(catalog.entries[selection[i]].defaultType) ComboBox_SetCurSel(variants,int(i));
        for (size_t i=0;i<selection.size();++i) if (catalog.installed(catalog.entries[selection[i]])) {
            ComboBox_SetCurSel(variants,int(i));
            break;
        }
        chooseFile();
    }
    void refresh() {
        auto index=ComboBox_GetCurSel(variants);
        chooseModel();
        ComboBox_SetCurSel(variants,index);
        chooseFile();
        listVoices();
    }
    void startDownload() {
        auto v=selected();
        auto question=(resumable(v)?L"Resume downloading ":L"Download ")+v.name+L" ("+v.type+L") from Hugging Face?\n\n"+
            std::to_wstring(v.size/1048576)+L" MiB will be stored on this computer for all users.";
        if (MessageBoxW(window,question.c_str(),L"Download model",MB_OKCANCEL)!=IDOK) return;
        for (HWND h:{models,variants,discard,add,remove,voices}) EnableWindow(h,FALSE);
        set(download,L"Cancel");
        catalog.cancel=false;
        initial=saved(v);
        started=GetTickCount64();
        ShowWindow(bar,SW_SHOW);
        SendMessageW(bar,PBM_SETPOS,0,0);
        catalog.progress=0;
        SetTimer(window,1,500,nullptr);
        set(status,L"Downloading and verifying the model. This may take several minutes.");
        task=std::thread([this,v]{
            bool success=true;
            CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
            try { success=runProtected(window,{{"op","pull"},{"key",utf8(v.key)}},&catalog.cancel); } catch (...) { success=false; }
            CoUninitialize();
            PostMessageW(window,finished,success,0);
        });
        busy=true;
    }
    void command(int id,int event) {
        if(playing) {
            if(id==24 && event==BN_CLICKED){
                stopPreview=true;
                PlaySoundW(nullptr,nullptr,0);
                set(status,L"Stopping preview…");
            }
            return;
        }
        if(id==24 && event==BN_CLICKED && !busy){startPreview();return;}
        if (busy) {
            if (id==5 && event==BN_CLICKED) catalog.cancel=true;
            return;
        }
        if (id==1 && event==CBN_SELCHANGE) chooseModel();
        if (id==2 && event==CBN_SELCHANGE) chooseFile();
        if (id==3 && event==CBN_SELCHANGE) chooseSpeaker();
        if (id==4 && event==CBN_SELCHANGE) suggestName();
        if (id==5 && event==BN_CLICKED) startDownload();
        if (id==6 && event==BN_CLICKED) {
            if(!saveField()) return;
            for(auto& o:fields) if(o.value("required",false) && !values.contains(o.at("name").get<std::string>())){
                set(status,L"Set the required option: "+wide(o.at("name").get<std::string>()));return;
            }
            if(text(name).empty()){set(status,L"Enter a display name.");return;}
            if(!change({{"op","add"},{"key",utf8(selected().key)},{"name",utf8(text(name))},
                {"speaker",utf8(text(speaker))},{"language",utf8(text(language))},{"params",values}})) return;
            listVoices();
            set(status,L"Voice added. Reopen any running reader to refresh its SAPI5 voice list.");
        }
        if (id==7 && event==LBN_SELCHANGE) EnableWindow(remove,ListBox_GetCurSel(voices)>=0);
        if (id==8 && event==BN_CLICKED) {
            if (MessageBoxW(window,L"Remove the selected Windows voice for all users? The model will stay installed.",
                            L"Remove voice",MB_YESNO|MB_DEFBUTTON2)==IDYES) {
                if(!change({{"op","remove"},{"key",utf8(ids.at(ListBox_GetCurSel(voices)))}})) return;
                listVoices();
                set(status,L"Voice removed.");
            }
        }
        if (id==9 && event==BN_CLICKED) {
            for (auto& key:ids) if (library.read(key).at("model")==utf8(selected().key)) {
                set(status,L"Remove voices using this model file first.");
                return;
            }
            if (MessageBoxW(window,L"Delete this downloaded model file for all users?",
                            L"Delete model",MB_YESNO|MB_DEFBUTTON2)==IDYES) {
                if(change({{"op","delete"},{"key",utf8(selected().key)}})) refresh();
            }
        }
        if(id==10 && event==BN_CLICKED) applyPreset(0);
        if(id==11 && event==CBN_SELCHANGE) {
            int n=ComboBox_GetCurSel(preset);
            if(n!=ComboBox_GetCount(preset)-1) applyPreset(n);
        }
        if(id==12 && event==CBN_SELCHANGE && saveField()) displayField();
        if(!updating && ((id==13 && event==EN_CHANGE) || (id==14 && event==CBN_SELCHANGE) || (id==15 && event==BN_CLICKED)))
            ComboBox_SetCurSel(preset,ComboBox_GetCount(preset)-1);
        if(id==20 && event==BN_CLICKED) openWindowsSettings();
        if((id==21 || id==22) && event==BN_CLICKED) startQuery(id);
        if(id==23 && event==BN_CLICKED) {
            auto repo=selected().source;
            if(repo.find(L"https://huggingface.co/")!=0) repo=L"https://huggingface.co/"+repo;
            openLink(repo);
        }
    }
    static fs::path cleanupPath() { return binaryDir()/L"SapiBridge Cleanup.exe"; }
    void openCleanup() {
        auto exe=cleanupPath();
        if(reinterpret_cast<INT_PTR>(ShellExecuteW(window,L"open",exe.c_str(),nullptr,
            exe.parent_path().c_str(),SW_SHOWNORMAL))<=32)
            set(status,L"Could not open SapiBridge Cleanup. Repair the installation and try again.");
    }
    void create(HWND w) {
        INITCOMMONCONTROLSEX links{sizeof links,ICC_LINK_CLASS};
        win(InitCommonControlsEx(&links)!=FALSE);
        window=w;
        auto makeFont=[](int height,int weight) {
            return CreateFontW(height,0,0,0,weight,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        };
        font=makeFont(-16,400);
        heading=makeFont(-21,600);
        auto control=[&](const wchar_t* type,const wchar_t* label,int x,int y,int width,int h,
                         DWORD style=0,INT_PTR id=0,bool title=false) {
            if(y>=68) y+=bannerOffset();
            auto item=CreateWindowExW(0,type,label,WS_CHILD|WS_VISIBLE|style,x,y,width,h,w,
                reinterpret_cast<HMENU>(id),nullptr,nullptr);
            SendMessageW(item,WM_SETFONT,reinterpret_cast<WPARAM>(title?heading:font),TRUE);
            return item;
        };
        auto combo=[&](int x,int y,int width,int id) {
            return control(L"COMBOBOX",L"",x,y,width,300,WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,id);
        };
        auto badge=control(L"STATIC",L"",22,14,32,32,SS_ICON,100);
        SendMessageW(badge,STM_SETICON,reinterpret_cast<WPARAM>(LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(101))),0);
        control(L"STATIC",L"SapiBridge   /   Voice studio",68,15,345,34,0,100,true);
        control(L"BUTTON",L"PC Specs",438,14,102,32,WS_TABSTOP,21);
        control(L"BUTTON",L"Windows Settings",548,14,162,32,WS_TABSTOP,20);
        control(L"BUTTON",L"Check for updates",718,14,152,32,WS_TABSTOP,22);
        if(!warning.empty())
            control(L"STATIC",warning.c_str(),24,60,845,bannerHeight,SS_CENTERIMAGE|SS_NOPREFIX,105);
        control(L"STATIC",L"01    Model library",26,77,380,30,0,101,true);
        models=combo(26,113,236,1);
        variants=combo(272,113,249,2);
        download=control(L"BUTTON",L"Download",531,110,110,32,WS_TABSTOP,5);
        discard=control(L"BUTTON",L"Delete file",649,110,104,32,WS_TABSTOP,9);
        source=control(L"BUTTON",L"Source",761,110,104,32,WS_TABSTOP,23);
        details=control(L"STATIC",L"",26,150,834,30,SS_NOPREFIX);
        control(L"STATIC",L"02    Create a voice",26,202,600,30,0,102,true);
        control(L"STATIC",L"Speaker",26,238,215,22);
        speaker=combo(26,263,224,3);
        control(L"STATIC",L"Language",264,238,135,22);
        language=combo(264,263,142,4);
        control(L"STATIC",L"Display name",420,238,362,22);
        name=control(L"EDIT",L"",420,263,445,26,ES_AUTOHSCROLL|WS_BORDER|WS_TABSTOP);
        SendMessageW(name,EM_SETLIMITTEXT,100,0);
        bio=control(L"STATIC",L"",26,297,836,24,SS_NOPREFIX|SS_ENDELLIPSIS);
        control(L"STATIC",L"Preview text",26,390,110,24);
        sample=control(L"EDIT",L"",137,387,552,27,WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL,25);
        SendMessageW(sample,EM_SETLIMITTEXT,140,0);
        preview=control(L"BUTTON",L"Preview",699,385,166,32,WS_TABSTOP,24);
        control(L"STATIC",L"Preset",26,326,168,22);
        preset=combo(26,350,170,11);
        control(L"STATIC",L"Model option",206,326,234,22);
        field=combo(206,350,242,12);
        control(L"STATIC",L"Value",458,326,145,22);
        entry=control(L"EDIT",L"",458,350,143,26,WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL,13);
        choice=combo(458,350,143,14);
        flag=control(L"BUTTON",L"Enabled",458,350,143,26,BS_AUTOCHECKBOX|WS_TABSTOP,15);
        advanced=control(L"BUTTON",L"Reset",611,347,78,32,WS_TABSTOP,10);
        add=control(L"BUTTON",L"Add to Windows",699,347,166,32,WS_TABSTOP|BS_DEFPUSHBUTTON,6);
        hint=control(L"STATIC",L"",26,419,834,22,SS_NOPREFIX);
        control(L"STATIC",L"03    Windows voices",26,462,520,30,0,103,true);
        auto cleanup=control(WC_LINK,L"<a>Open Cleanup</a>",699,463,166,25,WS_TABSTOP|LWS_TRANSPARENT,26);
        require(cleanup!=nullptr);
        require(control(WC_LINK,L"<a>Baspla on GitHub</a>",699,535,166,24,WS_TABSTOP|LWS_TRANSPARENT,27)!=nullptr);
        voices=control(L"LISTBOX",L"",26,495,660,61,LBS_NOTIFY|WS_BORDER|WS_VSCROLL|WS_TABSTOP|LBS_NOINTEGRALHEIGHT,7);
        remove=control(L"BUTTON",L"Remove voice",699,495,166,34,WS_TABSTOP,8);
        for(auto h:{remove,add,download,discard}) SendMessageW(h,BCM_SETSHIELD,0,TRUE);
        bar=control(PROGRESS_CLASSW,L"",26,576,836,6,PBS_SMOOTH);
        ShowWindow(bar,SW_HIDE);
        status=control(L"STATIC",L"",26,591,838,42,SS_NOPREFIX,104);
        std::vector<Str> labels;
        for (auto& v:catalog.entries) if (labels.empty() || labels.back()!=v.name) labels.push_back(v.name);
        fill(models,labels);
        for (auto& v:catalog.entries) if (catalog.installed(v)) {
            ComboBox_SetCurSel(models,ComboBox_FindStringExact(models,-1,v.name.c_str()));
            break;
        }
        chooseModel();
        listVoices();
    }
};
LRESULT CALLBACK proc(HWND window,UINT msg,WPARAM wp,LPARAM lp) {
    auto m=reinterpret_cast<Manager*>(GetWindowLongPtrW(window,GWLP_USERDATA));
    try {
        if (msg==WM_CREATE) {
            m=static_cast<Manager*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(m));
            m->create(window);
            return 0;
        }
        if(m && m->playing && msg==WM_CLOSE){m->command(24,BN_CLICKED);return 0;}
        if(m && m->playing && msg==WM_APP+4) m->set(m->status,L"Playing preview…");
        if(m && m->playing && msg==WM_APP+3) m->finishPreview(wp!=0);
        if (msg==WM_DESTROY) { PostQuitMessage(0); return 0; }
        if (!m) return DefWindowProcW(window,msg,wp,lp);
        if(msg==WM_CTLCOLORSTATIC || msg==WM_ERASEBKGND) {
            HIGHCONTRASTW hc{sizeof hc};
            SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof hc,&hc,0);
            if(!(hc.dwFlags&HCF_HIGHCONTRASTON)){
                auto dc=reinterpret_cast<HDC>(wp);
                auto brush=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
                if(msg==WM_ERASEBKGND){
                    RECT area;
                    GetClientRect(window,&area);
                    SetDCBrushColor(dc,RGB(236,243,247));
                    FillRect(dc,&area,brush);
                    if(m->bannerOffset()){
                        RECT strip{0,60,area.right,60+m->bannerOffset()};
                        SetDCBrushColor(dc,Manager::amber);
                        FillRect(dc,&strip,brush);
                    }
                    for(RECT r: {RECT{0,0,900,60},RECT{12,68,880,181},RECT{12,193,880,442},RECT{12,451,880,569}}){
                        if(r.top) OffsetRect(&r,0,m->bannerOffset());
                        SetDCBrushColor(dc,r.top?RGB(255,255,255):RGB(14,47,73));
                        FillRect(dc,&r,brush);
                    }
                    return 1;
                }
                int id=GetDlgCtrlID(reinterpret_cast<HWND>(lp));
                int bg=id==105?Manager::amber:id==100?RGB(14,47,73):id==104?RGB(236,243,247):RGB(255,255,255);
                SetBkColor(dc,bg);
                SetDCBrushColor(dc,bg);
                SetTextColor(dc,id==105?RGB(105,60,0):id==100?RGB(255,255,255):id>=101?RGB(0,100,110):RGB(34,56,78));
                return reinterpret_cast<LRESULT>(brush);
            }
        }
        if (msg==WM_TIMER && m->busy) {
            auto& v=m->selected();
            auto n=Manager::saved(v);
            if(n && v.size) {
                auto pct=n*100/v.size;
                auto rate=(n-std::min(n,m->initial))*10000/std::max<ULONGLONG>(1,GetTickCount64()-m->started)/1048576;
                SendMessageW(m->bar,PBM_SETPOS,pct,0);
                m->set(m->status,std::to_wstring(pct)+L"% downloaded    •    "+
                    std::to_wstring((v.size-n)/1048576)+L" MiB remaining    •    "+
                    std::to_wstring(rate/10)+L"."+std::to_wstring(rate%10)+L" MiB/s average");
            }
        }
        if(msg==WM_APP+2 && m->query.joinable()) m->showQuery(int(wp));
        if(msg==WM_NOTIFY && (wp==26 || wp==27)){
            auto code=reinterpret_cast<NMHDR*>(lp)->code;
            if(code==NM_CLICK || code==NM_RETURN){
                if(wp==26) m->openCleanup();
                else m->openLink(L"https://github.com/Baspla");
            }
            return 0;
        }
        if (msg==WM_COMMAND) m->command(LOWORD(wp),HIWORD(wp));
        if (msg==WM_CLOSE && m->busy) {
            m->set(m->status,L"Please wait for the current model download to finish.");
            return 0;
        }
        if (msg==finished) {
            KillTimer(window,1);
            m->task.join();
            m->busy=false;
            ShowWindow(m->bar,SW_HIDE);
            for (auto h:{m->models,m->variants,m->voices}) EnableWindow(h,TRUE);
            m->refresh();
            if (!wp) m->set(m->status,m->catalog.cancel?L"Download cancelled. Resume when ready.":
                L"Download failed. Check network and disk space, then retry to resume.");
        }
    } catch (...) {
        if (msg==WM_CREATE) return -1;
        MessageBoxW(window,L"Could not complete the operation. Check model support, parameters, disk access and administrator permissions.",
            L"SapiBridge Manager",MB_ICONERROR);
    }
    return DefWindowProcW(window,msg,wp,lp);
}
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show) {
    using namespace bridge;
    int argc{};
    auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    try {
        if (argc==2 && Str(argv[1])==L"--uninstall") {
            Library library;
            for (auto& id:library.ids()) library.remove(id);
            fs::remove(library.profiles);
            auto dir=binaryDir()/L"models";
            if (fs::exists(dir)) {
                for (auto& f:fs::directory_iterator(dir)) {
                    if (f.path().extension()!=L".managed" || f.path().stem().extension()!=L".gguf") continue;
                    std::ifstream marker(f.path());
                    std::string owner;
                    marker >> owner;
                    marker.close();
                    if (owner!="SapiBridge") continue;
                    fs::remove(dir/f.path().stem());
                    fs::remove(f.path());
                }
                fs::remove_all(dir/L"downloads");
                if (fs::is_empty(dir)) fs::remove(dir);
            }
            return 0;
        }
        if((argc==3 || argc==4) && Str(argv[1])==L"--apply"){
            Catalog catalog;
            Library library;
            Handle stop;
            auto action=decodeAction(argv[2]);
            if(argc==4){
                require(action.at("op")=="pull");
                stop.value=OpenEventW(SYNCHRONIZE,FALSE,cancelName(std::stoul(argv[3])).c_str());
                win(stop.value!=nullptr);
                catalog.stopEvent=stop.value;
            }
            performAction(catalog,library,action);
            return 0;
        }
        Manager m;
        if (argc==6 && Str(argv[1])==L"--add") {
            for (auto& v:m.catalog.entries) if (v.key==argv[2]) {
                m.library.add(v,m.catalog.info(v),argv[5],argv[3],argv[4],Json::object());
                return 0;
            }
            return 1;
        }
        if (argc!=1) return 1;
        InitCommonControls();
        WNDCLASSW cls{};
        cls.hInstance=instance;
        cls.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101));
        cls.lpszClassName=L"SapiBridgeManager";
        cls.lpfnWndProc=proc;
        cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        cls.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_BTNFACE+1);
        RegisterClassW(&cls);
        auto window=CreateWindowW(cls.lpszClassName,L"SapiBridge Manager",
            WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,
            910,679+m.bannerOffset(),nullptr,nullptr,instance,&m);
        require(window!=nullptr);
        ShowWindow(window,show);
        MSG msg{};
        while (GetMessageW(&msg,nullptr,0,0)>0) {
            if (!IsDialogMessageW(window,&msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        }
        return 0;
    } catch (...) {
        if (argc==1) MessageBoxW(nullptr,L"The local speech.cpp catalog could not be opened. Repair the SapiBridge installation.",
            L"SapiBridge Manager",MB_ICONERROR);
        return 1;
    }
}
