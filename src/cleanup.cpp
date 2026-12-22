#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include <memory>
#include <filesystem>
#include <stdexcept>
#include <algorithm>
#include <cstdio>

#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
namespace {
using Str=std::wstring;
namespace fs=std::filesystem;
constexpr wchar_t tokens[]=L"Software\\Microsoft\\Speech\\Voices\\Tokens\\";
struct Key {
    HKEY key=nullptr;
    Key(HKEY root,const Str& path,REGSAM access) {
        auto result=RegOpenKeyExW(root,path.c_str(),0,access,&key);
        if (result!=ERROR_SUCCESS && result!=ERROR_FILE_NOT_FOUND && result!=ERROR_PATH_NOT_FOUND)
            throw std::runtime_error("Registry access failed");
    }
    Key(const Key&)=delete;
    ~Key() { if (key) RegCloseKey(key); }
    Str value(const wchar_t* name) const {
        wchar_t data[32768];
        DWORD size=sizeof data;
        if (!key || RegGetValueW(key,nullptr,name,RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,
            nullptr,data,&size)!=ERROR_SUCCESS) return {};
        return data;
    }
};
struct Voice {
    HKEY root;
    REGSAM view;
    Str token,name,clsid,vendor,reason;
    Str scope() const { return root==HKEY_LOCAL_MACHINE ? L"HKLM" : L"HKCU"; }
    Str bits() const { return view==KEY_WOW64_32KEY ? L"32" : L"64"; }
    Str path() const { return tokens+token; }
};

bool missing(const Str& clsid,REGSAM view) {
    auto path=L"CLSID\\"+clsid;
    for (auto server:{L"\\InprocServer32",L"\\LocalServer32",L"\\TreatAs",L"\\InprocHandler32"}) {
        Key key(HKEY_CLASSES_ROOT,path+server,KEY_READ|view);
        if (key.key) return false;
    }
    Key key(HKEY_CLASSES_ROOT,path,KEY_READ|view);
    return key.value(L"AppID").empty();
}

Voice inspect(HKEY root,REGSAM view,const Str& name) {
    Voice v{root,view,name};
    Key key(root,v.path(),KEY_READ|view);
    Key attributes(root,v.path()+L"\\Attributes",KEY_READ|view);
    v.name=key.value(nullptr);
    v.vendor=attributes.value(L"Vendor");
    v.clsid=key.value(L"CLSID");
    GUID id{};
    auto lower=name+L" "+v.name+L" "+v.vendor;
    std::transform(lower.begin(),lower.end(),lower.begin(),[](wchar_t c){return wchar_t(towlower(c));});
    if (lower.find(L"microsoft")!=Str::npos || lower.find(L"windows")!=Str::npos ||
        lower.find(L"tts_ms_")!=Str::npos || lower.find(L"sapibridge")!=Str::npos ||
        v.vendor.empty() || !attributes.key || name.find_first_of(L"\"\\/\r\n")!=Str::npos ||
        name.empty() || name.back()==L' ' || name.back()==L'.') {
        v.reason=L"Protected";
    } else if (v.clsid.size()!=38 || v.clsid.front()!=L'{' ||
               FAILED(CLSIDFromString(v.clsid.c_str(),&id))) {
        v.reason=L"Invalid CLSID (review only)";
    } else if (!missing(v.clsid,view) ||
               (root==HKEY_CURRENT_USER && !missing(v.clsid,view==KEY_WOW64_32KEY?KEY_WOW64_64KEY:KEY_WOW64_32KEY))) {
        v.reason=L"Class present";
    } else {
        v.reason=L"Missing COM registration";
    }
    return v;
}

std::vector<Voice> scan() {
    std::vector<Voice> result;
    for (auto root:{HKEY_LOCAL_MACHINE,HKEY_CURRENT_USER}) {
        for (auto view:{KEY_WOW64_64KEY,KEY_WOW64_32KEY}) {
            if (root==HKEY_CURRENT_USER && view==KEY_WOW64_32KEY) continue; // Shared HKCU\Software
            Key parent(root,tokens,KEY_READ|view);
            if (!parent.key) continue;
            for (DWORD i=0;;++i) {
                wchar_t name[256];
                DWORD size=DWORD(std::size(name));
                auto hr=RegEnumKeyExW(parent.key,i,name,&size,nullptr,nullptr,nullptr,nullptr);
                if (hr==ERROR_NO_MORE_ITEMS) break;
                if (hr!=ERROR_SUCCESS) throw std::runtime_error("Scan failed");
                result.push_back(inspect(root,view,name));
            }
        }
    }
    return result;
}

void validate(const Voice& v) {
    auto current=inspect(v.root,v.view,v.token);
    if (v.reason!=L"Missing COM registration" || v.clsid!=current.clsid ||
        v.name!=current.name || v.vendor!=current.vendor || v.reason!=current.reason)
        throw std::runtime_error("Voice changed or protected");
}

fs::path backupAndRemove(const Voice& v) {
    validate(v);
    wchar_t appData[MAX_PATH],system[MAX_PATH];
    if (FAILED(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,0,appData)) ||
        !GetSystemDirectoryW(system,MAX_PATH)) throw std::runtime_error("Missing directories");
    auto dir=fs::path(appData)/L"SapiBridge"/L"Voice Backups";
    fs::create_directories(dir);
    GUID unique{};
    wchar_t guid[40];
    if (FAILED(CoCreateGuid(&unique)) || !StringFromGUID2(unique,guid,40))
        throw std::runtime_error("Cannot name backup");
    auto file=dir/(v.scope()+L"-"+v.bits()+L"-"+guid+L".reg");
    auto exe=fs::path(system)/L"reg.exe";
    auto cmd=L"\""+exe.wstring()+L"\" export \""+v.scope()+L"\\"+v.path()+L"\" \""+
        file.wstring()+L"\" /reg:"+v.bits();
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                        nullptr,system,&si,&pi)) throw std::runtime_error("Cannot export");
    CloseHandle(pi.hThread);
    DWORD code=1;
    if (WaitForSingleObject(pi.hProcess,10000)==WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess,&code);
    CloseHandle(pi.hProcess);
    if (code || fs::file_size(file)<64) throw std::runtime_error("Backup failed");
    validate(v);
    Key parent(v.root,tokens,KEY_READ|KEY_WRITE|DELETE|v.view);
    if (!parent.key || RegDeleteTreeW(parent.key,v.token.c_str())!=ERROR_SUCCESS)
        throw std::runtime_error("Cannot remove token");
    return file;
}

HWND list,removeButton,details;
std::vector<Voice> items;
int selected() { return ListView_GetNextItem(list,-1,LVNI_SELECTED); }

void refresh() {
    ListView_DeleteAllItems(list);
    items=scan();
    int i=0;
    for (auto& v:items) {
        LVITEMW row{};
        row.mask=LVIF_TEXT;
        row.iItem=i;
        row.pszText=v.name.empty()?v.token.data():v.name.data();
        ListView_InsertItem(list,&row);
        int column=1;
        for (auto s:{v.vendor,v.scope(),v.root==HKEY_CURRENT_USER?Str(L"Shared"):v.bits(),v.reason}) {
            ListView_SetItemText(list,i,column,s.data());
            ++column;
        }
        ++i;
    }
    EnableWindow(removeButton,FALSE);
    SetWindowTextW(details,L"Select a voice to inspect its token. No synthesis requests are sent.");
}

LRESULT CALLBACK windowProc(HWND window,UINT msg,WPARAM wp,LPARAM lp) {
    try {
        if (msg==WM_DESTROY) { PostQuitMessage(0); return 0; }
        if (msg==WM_CREATE) {
            auto control=[&](const wchar_t* cls,const wchar_t* label,DWORD style,int x,int y,int w,int h,INT_PTR id) {
                auto child=CreateWindowExW(0,cls,label,WS_CHILD|WS_VISIBLE|style,x,y,w,h,window,
                    reinterpret_cast<HMENU>(id),nullptr,nullptr);
                SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),0);
                return child;
            };
            control(L"STATIC",L"Only third-party tokens with missing COM registrations can be removed. Each removal creates a registry backup.",0,16,14,850,24,0);
            list=control(WC_LISTVIEWW,L"",LVS_REPORT|LVS_SINGLESEL|LVS_SHOWSELALWAYS|WS_BORDER|WS_TABSTOP,16,42,842,264,1);
            ListView_SetExtendedListViewStyle(list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER);
            int i=0;
            int widths[]={300,150,76,74,222};
            for (Str title:{L"Voice",L"Vendor",L"Scope",L"Bits",L"Registration"}) {
                LVCOLUMNW col{};
                col.mask=LVCF_WIDTH|LVCF_TEXT;
                col.cx=widths[i];
                col.pszText=title.data();
                ListView_InsertColumn(list,i,&col);
                ++i;
            }
            details=control(L"EDIT",L"",ES_READONLY|ES_MULTILINE|WS_TABSTOP|WS_BORDER,16,318,842,56,2);
            control(L"BUTTON",L"Rescan",WS_TABSTOP,16,388,110,34,3);
            control(L"BUTTON",L"Open backups",WS_TABSTOP,138,388,134,34,4);
            if (!IsUserAnAdmin()) {
                auto elevate=control(L"BUTTON",L"Restart as administrator",WS_TABSTOP,376,388,218,34,5);
                SendMessageW(elevate,BCM_SETSHIELD,0,TRUE);
            }
            removeButton=control(L"BUTTON",L"Back up and remove selected voice",WS_TABSTOP,606,388,252,34,6);
            refresh();
            return 0;
        }
        if (msg==WM_NOTIFY && reinterpret_cast<NMHDR*>(lp)->code==LVN_ITEMCHANGED) {
            int index=selected();
            EnableWindow(removeButton,FALSE);
            if (index>=0) {
                auto& v=items.at(index);
                bool admin=v.root==HKEY_CURRENT_USER || IsUserAnAdmin();
                auto label=v.scope()+L"\\"+v.path()+L"\r\nEngine  "+v.clsid;
                if (!admin) label+=L"    Administrator rights required for removal";
                SetWindowTextW(details,label.c_str());
                EnableWindow(removeButton,admin && v.reason==L"Missing COM registration");
            }
        }
        if (msg==WM_COMMAND) {
            switch (LOWORD(wp)) {
            case 3: refresh(); break;
            case 4: {
                wchar_t path[MAX_PATH];
                if (FAILED(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,0,path))) break;
                auto dir=fs::path(path)/L"SapiBridge"/L"Voice Backups";
                fs::create_directories(dir);
                ShellExecuteW(window,L"open",dir.c_str(),nullptr,nullptr,SW_SHOW);
                break;
            }
            case 5: {
                wchar_t exe[32768];
                if (GetModuleFileNameW(nullptr,exe,DWORD(std::size(exe))) &&
                    INT_PTR(ShellExecuteW(window,L"runas",exe,nullptr,nullptr,SW_SHOW))>32) DestroyWindow(window);
                break;
            }
            case 6: {
                auto v=items.at(selected());
                auto question=L"Remove this voice registration after exporting a backup?\n\n"+v.name+
                    L"\n"+v.scope()+L"\\"+v.path()+L"\nRegistry view "+v.bits()+
                    L"\n\nThis affects applications using this token. The engine and other voices will stay installed.";
                if (MessageBoxW(window,question.c_str(),L"Confirm removal",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)==IDYES) {
                    auto file=backupAndRemove(v);
                    MessageBoxW(window,file.c_str(),L"Voice removed. Backup saved",MB_OK);
                    refresh();
                }
                break;
            }
            }
        }
    } catch (...) {
        MessageBoxW(window,L"Operation failed. Check permissions, rescan and inspect the backup folder.",L"SapiBridge",MB_ICONERROR);
    }
    return DefWindowProcW(window,msg,wp,lp);
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show) {
    SetProcessDPIAware();
    INITCOMMONCONTROLSEX init{sizeof init,ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&init);
    WNDCLASSW cls{};
    cls.hInstance=instance;
    cls.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101));
    cls.lpszClassName=L"SapiBridgeCleanup";
    cls.lpfnWndProc=windowProc;
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    cls.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_BTNFACE+1);
    RegisterClassW(&cls);
    auto window=CreateWindowW(cls.lpszClassName,L"SapiBridge Cleanup",
        WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,
        896,486,nullptr,nullptr,instance,nullptr);
    if (!window) return 1;
    ShowWindow(window,show);
    MSG message{};
    while (GetMessageW(&message,nullptr,0,0)>0) {
        if (IsDialogMessageW(window,&message)) continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}
