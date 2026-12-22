// Test the same registry operations as the standalone GUI.
#include "../src/cleanup.cpp"
int wmain(int argc,wchar_t** argv) {
    try {
        for (auto& v:scan()) {
            wprintf(L"%s %s %s  %s\n",v.scope().c_str(),v.bits().c_str(),v.token.c_str(),v.reason.c_str());
            if (argc==2 && v.root==HKEY_CURRENT_USER && v.token==argv[1] &&
                v.token.starts_with(L"DisposableCleanupTest-") && v.vendor==L"Disposable test vendor") {
                auto path=backupAndRemove(v);
                wprintf(L"Backup=%s\n",path.c_str());
                return 0;
            }
        }
        return argc==1?0:1;
    } catch (...) { return 1; }
}
