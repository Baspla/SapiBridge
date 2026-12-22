#include "registration.hpp"
#include <commctrl.h>
#include <shellapi.h>
#include <thread>
#include <windowsx.h>
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace bridge {
namespace {
constexpr UINT finished=WM_APP+1;
struct Manager {
    Catalog catalog;
    Library library;
    HWND window{},models{},variants{},speaker{},language{},name{},params{},status{},details{},
         download{},add{},voices{},remove{},discard{};
    HFONT font{},heading{};
    std::vector<size_t> selection;
    std::vector<Str> ids;
    Json metadata;
    bool busy=false;
    std::thread task;
    ~Manager() {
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
        auto s=text(speaker);
        set(name,selected().name+(s.empty()?L"":L" - "+s)+L" ("+text(language)+L")");
    }
    void chooseSpeaker() {
        if (metadata.contains("voices")) for (auto& s:metadata.at("voices")) {
            if (s.at("name")!=utf8(text(speaker))) continue;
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
        EnableWindow(download,!ready);
        EnableWindow(discard,ready);
        EnableWindow(add,FALSE);
        fill(speaker,{});
        fill(language,v.languages);
        set(name,L"");
        set(params,L"{}");
        Str label=L"Languages   ";
        for (auto& l:v.languages) label+=l+L"  ";
        set(details,label);
        set(status,L"Download this model once to see its available voices. Speech runs locally.");
        if (!ready) return;
        metadata=catalog.info(v);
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
            files.push_back(v.type+L"    "+std::to_wstring(v.size/1048576)+L" MiB"+
                (catalog.installed(v)?L"    Installed":L""));
        }
        fill(variants,files);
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
        auto question=L"Download "+v.name+L" ("+v.type+L") from Hugging Face?\n\n"+
            std::to_wstring(v.size/1048576)+L" MiB will be stored on this computer for all users.";
        if (MessageBoxW(window,question.c_str(),L"Download model",MB_OKCANCEL)!=IDOK) return;
        for (HWND h:{models,variants,discard,add,remove,voices}) EnableWindow(h,FALSE);
        set(download,L"Cancel");
        catalog.cancel=false;
        catalog.progress=0;
        SetTimer(window,1,500,nullptr);
        set(status,L"Downloading and verifying the model. This may take several minutes.");
        task=std::thread([this,v]{
            bool success=true;
            try { catalog.pull(v); } catch (...) { success=false; }
            PostMessageW(window,finished,success,0);
        });
        busy=true;
    }
    void command(int id,int event) {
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
            library.add(selected(),metadata,text(name),text(speaker),text(language),Json::parse(utf8(text(params))));
            listVoices();
            set(status,L"Voice added. Reopen any running reader to refresh its SAPI5 voice list.");
        }
        if (id==7 && event==LBN_SELCHANGE) EnableWindow(remove,ListBox_GetCurSel(voices)>=0);
        if (id==8 && event==BN_CLICKED) {
            if (MessageBoxW(window,L"Remove the selected Windows voice for all users? The model will stay installed.",
                            L"Remove voice",MB_YESNO|MB_DEFBUTTON2)==IDYES) {
                library.remove(ids.at(ListBox_GetCurSel(voices)));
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
                fs::remove(catalog.file(selected()));
                fs::remove(catalog.file(selected()).wstring()+L".managed");
                refresh();
            }
        }
        if (id==10 && event==BN_CLICKED) {
            if (!catalog.installed(selected())) return;
            Str options=L"Optional parameters for this model\n\n";
            for (auto& opt:metadata.at("options")) {
                auto key=opt.at("name").get<std::string>();
                if (key=="language" || key=="voice") continue;
                options+=wide(key)+L"   ("+wide(opt.at("type").get<std::string>())+L")\n";
            }
            MessageBoxW(window,options.c_str(),L"Model options",MB_OK);
        }
    }
    void create(HWND w) {
        window=w;
        auto makeFont=[](int height,int weight) {
            return CreateFontW(height,0,0,0,weight,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        };
        font=makeFont(-16,400);
        heading=makeFont(-21,600);
        auto control=[&](const wchar_t* type,const wchar_t* label,int x,int y,int width,int h,
                         DWORD style=0,INT_PTR id=0,bool title=false) {
            auto item=CreateWindowExW(0,type,label,WS_CHILD|WS_VISIBLE|style,x,y,width,h,w,
                reinterpret_cast<HMENU>(id),nullptr,nullptr);
            SendMessageW(item,WM_SETFONT,reinterpret_cast<WPARAM>(title?heading:font),TRUE);
            return item;
        };
        auto combo=[&](int x,int y,int width,int id) {
            return control(L"COMBOBOX",L"",x,y,width,300,WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,id);
        };
        control(L"STATIC",L"1   Choose a speech.cpp model",22,16,650,32,0,0,true);
        models=combo(22,58,286,1);
        variants=combo(320,58,230,2);
        download=control(L"BUTTON",L"Download",562,56,112,32,WS_TABSTOP,5);
        discard=control(L"BUTTON",L"Delete file",684,56,110,32,WS_TABSTOP,9);
        details=control(L"STATIC",L"",22,99,770,44);
        control(L"STATIC",L"2   Create a Windows voice",22,145,700,34,0,0,true);
        control(L"STATIC",L"Speaker",22,188,190,24);
        control(L"STATIC",L"Language",255,188,130,24);
        control(L"STATIC",L"Display name",410,188,360,24);
        speaker=combo(22,214,220,3);
        language=combo(255,214,142,4);
        name=control(L"EDIT",L"",410,214,384,28,ES_AUTOHSCROLL|WS_BORDER|WS_TABSTOP);
        control(L"STATIC",L"Optional parameters (JSON)",22,260,310,24);
        params=control(L"EDIT",L"{}",22,286,470,30,WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL);
        control(L"BUTTON",L"Show options",502,285,130,32,WS_TABSTOP,10);
        add=control(L"BUTTON",L"Add to Windows",644,285,150,32,WS_TABSTOP,6);
        control(L"STATIC",L"Windows voices",22,345,500,32,0,0,true);
        voices=control(L"LISTBOX",L"",22,384,610,140,LBS_NOTIFY|WS_BORDER|WS_VSCROLL|WS_TABSTOP,7);
        remove=control(L"BUTTON",L"Remove voice",644,384,150,34,WS_TABSTOP,8);
        status=control(L"STATIC",L"",22,543,772,55);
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
        if (msg==WM_DESTROY) { PostQuitMessage(0); return 0; }
        if (!m) return DefWindowProcW(window,msg,wp,lp);
        if (msg==WM_TIMER && m->busy) {
            int pct=m->catalog.progress;
            if (pct>0) m->set(m->status,L"Downloading and verifying "+m->selected().name+L"   "+std::to_wstring(pct)+L"%");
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
            m->set(m->download,L"Download");
            for (auto h:{m->models,m->variants,m->voices}) EnableWindow(h,TRUE);
            m->refresh();
            if (!wp) m->set(m->status,m->catalog.cancel?L"Download cancelled. Select Download to resume.":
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
        Manager m;
        if (argc==6 && Str(argv[1])==L"--add") {
            for (auto& v:m.catalog.entries) if (v.key==argv[2]) {
                m.library.add(v,m.catalog.info(v),argv[5],argv[3],argv[4],Json::object());
                return 0;
            }
            return 1;
        }
        if (argc!=1) return 1;
        SetProcessDPIAware();
        WNDCLASSW cls{};
        cls.hInstance=instance;
        cls.lpszClassName=L"SapiBridgeManager";
        cls.lpfnWndProc=proc;
        cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        cls.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_BTNFACE+1);
        RegisterClassW(&cls);
        auto window=CreateWindowW(cls.lpszClassName,L"SapiBridge Manager",
            WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,
            836,645,nullptr,nullptr,instance,&m);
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
