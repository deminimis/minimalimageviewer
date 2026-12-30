#include "viewer.h"
#include "exif_utils.h"
#include <propkey.h>
#include <string>
#include <stdio.h>
#include <memory>
#include <commctrl.h>
#include <format>



static std::wstring FormatFileTime(const FILETIME& ft) {
    wchar_t szDateTime[256];
    DWORD flags = FDTF_DEFAULT;

    if (SHFormatDateTimeW(&ft, &flags, szDateTime, ARRAYSIZE(szDateTime)) > 0) {
        return szDateTime;
    }
    return L"N/A";
}

static std::wstring FormatFileSize(const LARGE_INTEGER& fileSize) {
    wchar_t szSize[64];
    StrFormatByteSizeW(fileSize.QuadPart, szSize, ARRAYSIZE(szSize));

    if (fileSize.QuadPart >= 1024) {
        return std::format(L"{} ({} Bytes)", szSize, fileSize.QuadPart);
    }
    return szSize;
}

ImageProperties ViewerApp::GetCurrentOsdProperties() {
    ImageProperties pProps = m_ctx.imageProperties;
    if (m_ctx.loadingFilePath.empty() || m_ctx.loadingFilePath == L"Clipboard Image") {
        return {};
    }

    pProps.filePath = m_ctx.loadingFilePath;
    UINT w = 0, h = 0;
    if (GetCurrentImageSize(&w, &h)) {
        double ratio = static_cast<double>(w) / h;
        std::wstring aspectStr;
        if (std::abs(ratio - 16.0 / 9.0) < 0.01) aspectStr = L"16:9";
        else if (std::abs(ratio - 9.0 / 16.0) < 0.01) aspectStr = L"9:16";
        else if (std::abs(ratio - 4.0 / 3.0) < 0.01) aspectStr = L"4:3";
        else if (std::abs(ratio - 3.0 / 4.0) < 0.01) aspectStr = L"3:4";
        else if (std::abs(ratio - 3.0 / 2.0) < 0.01) aspectStr = L"3:2";
        else if (std::abs(ratio - 2.0 / 3.0) < 0.01) aspectStr = L"2:3";
        else if (std::abs(ratio - 1.0) < 0.01) aspectStr = L"1:1";
        else if (std::abs(ratio - 21.0 / 9.0) < 0.05) aspectStr = L"21:9";
        else if (std::abs(ratio - 16.0 / 10.0) < 0.01) aspectStr = L"16:10";
        else if (std::abs(ratio - 10.0 / 16.0) < 0.01) aspectStr = L"10:16";
        else if (std::abs(ratio - 5.0 / 4.0) < 0.01) aspectStr = L"5:4";
        else if (std::abs(ratio - 4.0 / 5.0) < 0.01) aspectStr = L"4:5";
        else aspectStr = std::format(L"{:.2f}:1", ratio);

        pProps.aspectRatio = aspectStr;
        pProps.dimensions = std::format(L"{} x {} pixels", w, h);
    }

    const auto& fad = m_ctx.imageAttributes;
    if (fad.dwFileAttributes) {
        LARGE_INTEGER fs; fs.HighPart = fad.nFileSizeHigh; fs.LowPart = fad.nFileSizeLow;
        pProps.fileSize = FormatFileSize(fs);
        pProps.createdDate = FormatFileTime(fad.ftCreationTime);
        pProps.modifiedDate = FormatFileTime(fad.ftLastWriteTime);
        pProps.accessedDate = FormatFileTime(fad.ftLastAccessTime);
        if (fad.dwFileAttributes & FILE_ATTRIBUTE_READONLY) pProps.attributes += L"Read-only; ";
        if (fad.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) pProps.attributes += L"Hidden; ";
        if (fad.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM) pProps.attributes += L"System; ";
        if (pProps.attributes.empty()) pProps.attributes = L"Normal";
    }
    else {
        pProps.attributes = L"N/A";
    }

    const int sequence = m_ctx.loadSequenceId;
    if (!m_ctx.isLoading && m_ctx.metadataRequestedSequence != sequence && !m_ctx.ioBusy[0]) {
        const auto path = pProps.filePath;
        if (m_ctx.RunIoTask(0, [path, sequence, properties = m_ctx.imageProperties]() mutable {
            ImageIoResult result;
            result.sequence = sequence;
            result.path = path;
            properties.filePath = path;
            auto& pProps = properties;
            ComPtr<IPropertyStore> pStore;
            if (SUCCEEDED(SHGetPropertyStoreFromParsingName(pProps.filePath.c_str(), nullptr, GPS_DEFAULT, IID_PPV_ARGS(&pStore)))) {
                auto getProp = [&](REFPROPERTYKEY key) { return GetPropertyString(pStore.Get(), key); };

                pProps.dateTaken = getProp(PKEY_Photo_DateTaken);
                pProps.orientation = getProp(PKEY_Photo_Orientation);
                pProps.cameraMake = getProp(PKEY_Photo_CameraManufacturer);
                pProps.cameraModel = getProp(PKEY_Photo_CameraModel);
                pProps.fStop = getProp(PKEY_Photo_FNumber);
                pProps.exposureTime = getProp(PKEY_Photo_ExposureTime);
                pProps.iso = getProp(PKEY_Photo_ISOSpeed);
                pProps.software = getProp(PKEY_SoftwareUsed);
                pProps.focalLength = getProp(PKEY_Photo_FocalLength);
                pProps.focalLength35mm = getProp(PKEY_Photo_FocalLengthInFilm);
                pProps.exposureBias = getProp(PKEY_Photo_ExposureBias);
                pProps.meteringMode = getProp(PKEY_Photo_MeteringMode);
                pProps.flash = getProp(PKEY_Photo_Flash);
                pProps.exposureProgram = getProp(PKEY_Photo_ExposureProgram);
                pProps.whiteBalance = getProp(PKEY_Photo_WhiteBalance);
                pProps.author = getProp(PKEY_Author);
                pProps.copyright = getProp(PKEY_Copyright);
                pProps.lensModel = getProp(PKEY_Photo_LensModel);
            }

            result.properties = std::move(properties);
            result.hr = S_OK;
            return result;
        })) m_ctx.metadataRequestedSequence = sequence;
    }

    return pProps;
}

void ViewerApp::ShowImageProperties() {
    if (m_ctx.currentImageIndex < 0 || m_ctx.currentImageIndex >= static_cast<int>(m_ctx.imageFiles.size())) {
        return;
    }

    std::wstring filePath = m_ctx.imageFiles[m_ctx.currentImageIndex];

    // Windows property sheet
    SHObjectProperties(m_ctx.hWnd, SHOP_FILEPATH, filePath.c_str(), L"Details");
}
