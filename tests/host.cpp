#include <windows.h>
#include <sapi.h>
#include <wrl/client.h>
#include <cstdio>
using Microsoft::WRL::ComPtr;

#define CHECK(call) do { HRESULT result=(call); if(FAILED(result)) { \
    printf("%s failed 0x%08lx\n",#call,result); return 1; } } while(false)

int run(int argc, wchar_t** argv) {
    ComPtr<ISpVoice> voice;
    ComPtr<ISpObjectToken> token;
    CHECK(CoCreateInstance(CLSID_SpVoice,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&voice)));
    CHECK(CoCreateInstance(CLSID_SpObjectToken,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&token)));
    CHECK(token->SetId(nullptr,argc>1 ? argv[1] :
        L"HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Speech\\Voices\\Tokens\\SapiBridge-test",FALSE));
    CHECK(voice->SetVoice(token.Get()));
    ComPtr<ISpStream> stream;
    if (argc>2) {
        CHECK(CoCreateInstance(CLSID_SpStream,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&stream)));
        WAVEFORMATEX fmt{1,1,24000,48000,2,16,0};
        CHECK(stream->BindToFile(argv[2],SPFM_CREATE_ALWAYS,&SPDFID_WaveFormatEx,&fmt,0));
        CHECK(voice->SetOutput(stream.Get(),FALSE));
    }
    if (argc>4) {
        CHECK(voice->Speak(argv[3],SPF_ASYNC|SPF_IS_NOT_XML,nullptr));
        Sleep(500);
        CHECK(voice->Speak(nullptr,SPF_PURGEBEFORESPEAK,nullptr));
        if (voice->WaitUntilDone(1500)!=S_OK) return 2;
    } else CHECK(voice->Speak(argc>3 ? argv[3] : L"Hello from SapiBridge.",SPF_IS_NOT_XML,nullptr));
    if (stream) CHECK(stream->Close());
    return 0;
}
int wmain(int argc, wchar_t** argv) {
    CHECK(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
    int result=run(argc,argv);
    CoUninitialize();
    return result;
}
