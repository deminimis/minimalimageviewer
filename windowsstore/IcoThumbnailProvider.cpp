#include <windows.h>
#include <propsys.h>
#include <thumbcache.h>
#include <wrl/module.h>

using namespace Microsoft::WRL;

class __declspec(uuid("27B66035-ED9C-437C-A09B-CE061452411D")) IcoThumbnailProvider final
    : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IInitializeWithStream, IThumbnailProvider> {
public:
    IFACEMETHODIMP Initialize(IStream* stream, DWORD mode) override {
        if (m_provider) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);

        // Use Windows' built-in WIC thumbnail provider with Explorer's stream.
        const CLSID photoProvider = {0xc7657c4a, 0x9f68, 0x40fa, {0xa4, 0xdf, 0x96, 0xbc, 0x08, 0xeb, 0x35, 0x51}};
        ComPtr<IThumbnailProvider> provider;
        HRESULT hr = CoCreateInstance(photoProvider, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(provider.GetAddressOf()));
        if (FAILED(hr)) return hr;

        ComPtr<IInitializeWithStream> initializer;
        hr = provider.As(&initializer);
        if (FAILED(hr)) return hr;

        hr = initializer->Initialize(stream, mode);
        if (SUCCEEDED(hr)) m_provider = provider;
        return hr;
    }

    IFACEMETHODIMP GetThumbnail(UINT size, HBITMAP* bitmap, WTS_ALPHATYPE* alpha) override {
        *bitmap = nullptr;
        *alpha = WTSAT_UNKNOWN;
        if (!m_provider) return CO_E_NOTINITIALIZED;
        return m_provider->GetThumbnail(size, bitmap, alpha);
    }

private:
    ComPtr<IThumbnailProvider> m_provider;
};

CoCreatableClass(IcoThumbnailProvider);

STDAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void** object) {
    return Module<InProc>::GetModule().GetClassObject(clsid, iid, object);
}

STDAPI DllCanUnloadNow() {
    return Module<InProc>::GetModule().Terminate() ? S_OK : S_FALSE;
}
