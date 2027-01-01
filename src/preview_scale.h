#pragma once
#include <algorithm>
#include <wincodec.h>
#include <wrl/client.h>

constexpr UINT PreviewDimension(UINT size, float ratio) {
    return (std::max)(1u, static_cast<UINT>(size * ratio));
}

inline bool ScalePreview(IWICImagingFactory* factory, Microsoft::WRL::ComPtr<IWICBitmapSource>& source,
    UINT width, UINT height) {
    Microsoft::WRL::ComPtr<IWICBitmapScaler> scaler;
    if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(source.Get(), width, height, WICBitmapInterpolationModeFant))) {
        return false;
    }
    source = scaler;
    return true;
}
