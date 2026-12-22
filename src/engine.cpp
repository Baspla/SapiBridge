#include "http.hpp"
#include <windows.h>
#include <sapi.h>
#include <sapiddk.h>
#include <wrl/client.h>
#include <atomic>
#include <cmath>
#include <new>

namespace {
constexpr CLSID clsid{0xb763db86,0x45ea,0x47ac,{0x91,0x44,0x37,0x91,0xfa,0x21,0xac,0x60}};
std::atomic<long> live{0};

struct Lifetime {
    std::atomic<ULONG> refs{1};
    Lifetime() { ++live; }
    ~Lifetime() { --live; }
};

struct Engine final : Lifetime, ISpTTSEngine, ISpObjectWithToken {
    bridge::Config cfg;
    Microsoft::WRL::ComPtr<ISpObjectToken> token;

    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        auto n = --refs;
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id == IID_IUnknown || id == __uuidof(ISpTTSEngine))
            *out = static_cast<ISpTTSEngine*>(this);
        else if (id == __uuidof(ISpObjectWithToken))
            *out = static_cast<ISpObjectWithToken*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetObjectToken(ISpObjectToken* value) override {
        if (!value) return E_POINTER;
        if (token) return E_UNEXPECTED;

        try {
            auto read=[&](const wchar_t* name) {
                wchar_t* p=nullptr;
                bridge::check(value->GetStringValue(name,&p));
                std::unique_ptr<wchar_t,decltype(&CoTaskMemFree)> guard(p,CoTaskMemFree);
                return std::wstring(p);
            };
            bridge::Config settings;
            settings.load(read(L"ConfigPath"),bridge::utf8(read(L"VoiceId")));
            cfg=std::move(settings);
        } catch (HRESULT hr) { return hr; }
          catch (...) { return E_INVALIDARG; }
        token = value;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetObjectToken(ISpObjectToken** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        return token ? token.CopyTo(out) : E_UNEXPECTED;
    }
    HRESULT STDMETHODCALLTYPE GetOutputFormat(const GUID*, const WAVEFORMATEX*, GUID* id,
                                                WAVEFORMATEX** out) override {
        if (!id || !out) return E_POINTER;
        *out = static_cast<WAVEFORMATEX*>(CoTaskMemAlloc(sizeof(WAVEFORMATEX)));
        if (!*out) return E_OUTOFMEMORY;
        *id = SPDFID_WaveFormatEx;
        **out = {WAVE_FORMAT_PCM,1,cfg.rate,cfg.rate*2,2,16,0};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Speak(DWORD, REFGUID id, const WAVEFORMATEX* fmt,
                                     const SPVTEXTFRAG* frag, ISpTTSEngineSite* site) override {
        if (!site || !fmt) return E_POINTER;

        if (!token || id != SPDFID_WaveFormatEx || fmt->nSamplesPerSec!=cfg.rate ||
            fmt->wFormatTag!=1 || fmt->nChannels!=1 || fmt->wBitsPerSample!=16 ||
            fmt->nBlockAlign!=2) return E_INVALIDARG;
        try {
            bridge::synthesize(cfg,frag,site);
            return S_OK;
        } catch (HRESULT hr) {
            if (FAILED(hr)) cfg.trace(L"Speak failed",hr);
            return hr;
        } catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
          catch (...) { return E_FAIL; }
    }
};

template<class T>
HRESULT create(REFIID id, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    T* obj;
    try { obj = new T; }
    catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
    catch (...) { return E_FAIL; }
    auto hr = obj->QueryInterface(id,out);
    obj->Release();
    return hr;
}

struct Factory final : Lifetime, IClassFactory {
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        auto n = --refs;
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id != IID_IUnknown && id != IID_IClassFactory) return E_NOINTERFACE;
        *out = static_cast<IClassFactory*>(this);
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        return outer ? CLASS_E_NOAGGREGATION : create<Engine>(id,out);
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        live += lock ? 1 : -1;
        return S_OK;
    }
};
}

STDAPI DllCanUnloadNow() { return live == 0 ? S_OK : S_FALSE; }
STDAPI DllGetClassObject(REFCLSID key, REFIID id, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    return key == clsid ? create<Factory>(id,out) : CLASS_E_CLASSNOTAVAILABLE;
}
