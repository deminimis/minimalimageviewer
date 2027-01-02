#include "exif_utils.h"
#include "viewer.h"
#include <propvarutil.h>
#include <propsys.h>
#include <propkey.h>

std::wstring GetPropertyString(IPropertyStore* pStore, REFPROPERTYKEY key) {
    if (!pStore) return L"N/A";

    wil::unique_prop_variant propValue;
    std::wstring val = L"N/A";

    if (SUCCEEDED(pStore->GetValue(key, &propValue)) && propValue.vt != VT_EMPTY && propValue.vt != VT_NULL) {
        wil::unique_cotaskmem_string pszDisplayValue;
        if (SUCCEEDED(PSFormatForDisplayAlloc(key, propValue, PDFF_DEFAULT, &pszDisplayValue))) {
            if (pszDisplayValue && wcslen(pszDisplayValue.get()) > 0) {
                val = pszDisplayValue.get();
            }
        }
    }
    return val;
}

std::wstring GetContainerFormatName(const GUID& guid, IWICImagingFactory* wicFactory) {
    if (!wicFactory) return L"Unknown";

    ComPtr<IWICComponentInfo> componentInfo;
    if (FAILED(wicFactory->CreateComponentInfo(guid, &componentInfo))) {
        return L"Unknown";
    }

    UINT cchActual = 0;
    // Get buffer length
    if (FAILED(componentInfo->GetFriendlyName(0, nullptr, &cchActual)) || cchActual == 0) {
        return L"Unknown";
    }

    // Fetch name
    std::wstring name(cchActual, L'\0');
    if (SUCCEEDED(componentInfo->GetFriendlyName(cchActual, name.data(), &cchActual))) {
        name.resize(cchActual > 0 ? cchActual - 1 : 0); 
        return name;
    }

    return L"Unknown";
}

UINT GetBitsPerPixel(IWICBitmapSource* source, IWICImagingFactory* wicFactory) {
    WICPixelFormatGUID pixelFormatGuid;
    if (FAILED(source->GetPixelFormat(&pixelFormatGuid))) {
        return 0;
    }

    ComPtr<IWICComponentInfo> componentInfo;
    if (FAILED(wicFactory->CreateComponentInfo(pixelFormatGuid, &componentInfo))) {
        return 0;
    }

    ComPtr<IWICPixelFormatInfo> pixelFormatInfo;
    if (FAILED(componentInfo->QueryInterface(IID_PPV_ARGS(&pixelFormatInfo)))) {
        return 0;
    }

    UINT bpp = 0;
    return SUCCEEDED(pixelFormatInfo->GetBitsPerPixel(&bpp)) ? bpp : 0;
}
