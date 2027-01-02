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
                auto getNumber = [&](REFPROPERTYKEY key) -> std::optional<double> {
                    wil::unique_prop_variant value;
                    if (SUCCEEDED(pStore->GetValue(key, &value)) && value.vt == VT_R8 && std::isfinite(value.dblVal)) {
                        return value.dblVal;
                    }
                    return std::nullopt;
                };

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
                if (pProps.focalLength35mm == L"0") pProps.focalLength35mm = L"N/A";
                else if (pProps.focalLength35mm != L"N/A") pProps.focalLength35mm += L" mm";
                pProps.exposureBias = getProp(PKEY_Photo_ExposureBias);
                pProps.meteringMode = getProp(PKEY_Photo_MeteringMode);
                pProps.flash = getProp(PKEY_Photo_Flash);
                pProps.exposureProgram = getProp(PKEY_Photo_ExposureProgram);
                pProps.whiteBalance = getProp(PKEY_Photo_WhiteBalance);
                pProps.author = getProp(PKEY_Author);
                pProps.copyright = getProp(PKEY_Copyright);
                pProps.lensModel = getProp(PKEY_Photo_LensModel);
                pProps.lensMake = getProp(PKEY_Photo_LensManufacturer);
                pProps.digitalZoom = getProp(PKEY_Photo_DigitalZoom);
                if (pProps.digitalZoom == L"0") pProps.digitalZoom = L"None";
                else if (pProps.digitalZoom != L"N/A") pProps.digitalZoom += L"×";
                pProps.subjectDistance = getProp(PKEY_Photo_SubjectDistance);
                if (pProps.subjectDistance != L"N/A") {
                    // EXIF reserves these numerator values for unknown and infinity.
                    wil::unique_prop_variant numerator;
                    if (SUCCEEDED(pStore->GetValue(PKEY_Photo_SubjectDistanceNumerator, &numerator)) &&
                        numerator.vt == VT_UI4) {
                        if (numerator.ulVal == 0) pProps.subjectDistance = L"N/A";
                        else if (numerator.ulVal == MAXUINT32) pProps.subjectDistance = L"Infinity";
                    }
                }
                pProps.contrast = getProp(PKEY_Photo_Contrast);
                pProps.saturation = getProp(PKEY_Photo_Saturation);
                pProps.sharpness = getProp(PKEY_Photo_Sharpness);
                pProps.lightSource = getProp(PKEY_Photo_LightSource);
                if (const auto aperture = getNumber(PKEY_Photo_MaxAperture)) {
                    // EXIF stores maximum aperture in APEX units.
                    const double fNumber = std::exp2(*aperture / 2);
                    if (std::isfinite(fNumber)) pProps.maxAperture = std::format(L"f/{:.1f}", fNumber);
                }
                pProps.exifVersion = getProp(PKEY_Photo_EXIFVersion);
                if (pProps.exifVersion.size() == 4 && pProps.exifVersion.find_first_not_of(L"0123456789") == std::wstring::npos) {
                    pProps.exifVersion.insert(2, 1, L'.');
                    if (pProps.exifVersion.front() == L'0') pProps.exifVersion.erase(0, 1);
                }
                pProps.cameraSerial = getProp(PKEY_Photo_CameraSerialNumber);
                pProps.title = getProp(PKEY_Title);
                pProps.subject = getProp(PKEY_Subject);
                pProps.comment = getProp(PKEY_Comment);
                pProps.keywords = getProp(PKEY_Keywords);
                pProps.rating = getProp(PKEY_Rating);
                pProps.colorSpace = getProp(PKEY_Image_ColorSpace);
                pProps.compression = getProp(PKEY_Image_Compression);
                pProps.brightness = getProp(PKEY_Photo_Brightness);
                pProps.gainControl = getProp(PKEY_Photo_GainControl);
                if (pProps.gainControl == L"N/A") pProps.gainControl = getProp(PKEY_Photo_GainControlText);
                pProps.flashEnergy = getProp(PKEY_Photo_FlashEnergy);
                pProps.flashMake = getProp(PKEY_Photo_FlashManufacturer);
                pProps.flashModel = getProp(PKEY_Photo_FlashModel);

                const auto latitude = getNumber(PKEY_GPS_LatitudeDecimal);
                const auto longitude = getNumber(PKEY_GPS_LongitudeDecimal);
                if (latitude && longitude && std::abs(*latitude) <= 90 && std::abs(*longitude) <= 180) {
                    pProps.gpsCoordinates = std::format(L"{:.6f}, {:.6f}", *latitude, *longitude);
                }
                if (const auto altitude = getNumber(PKEY_GPS_Altitude)) {
                    wil::unique_prop_variant reference;
                    if (SUCCEEDED(pStore->GetValue(PKEY_GPS_AltitudeRef, &reference)) &&
                        reference.vt == VT_UI1 && reference.bVal <= 3) {
                        const bool belowReference = reference.bVal == 1 || reference.bVal == 3;
                        pProps.gpsAltitude = std::format(L"{:.1f} m", belowReference ? -std::abs(*altitude) : std::abs(*altitude));
                    }
                }
                wil::unique_prop_variant gpsDate;
                SYSTEMTIME gpsTime{};
                if (SUCCEEDED(pStore->GetValue(PKEY_GPS_Date, &gpsDate)) && gpsDate.vt == VT_FILETIME &&
                    FileTimeToSystemTime(&gpsDate.filetime, &gpsTime)) {
                    // The Shell projects an EXIF date-only stamp as noon UTC.
                    if (gpsTime.wHour == 12 && gpsTime.wMinute == 0 && gpsTime.wSecond == 0 && gpsTime.wMilliseconds == 0) {
                        pProps.gpsDate = std::format(L"{:04}-{:02}-{:02}", gpsTime.wYear, gpsTime.wMonth, gpsTime.wDay);
                    } else {
                        pProps.gpsDate = getProp(PKEY_GPS_Date);
                    }
                }
                pProps.gpsDirection = getProp(PKEY_GPS_ImgDirection);
                if (pProps.gpsDirection != L"N/A") {
                    const auto reference = getProp(PKEY_GPS_ImgDirectionRef);
                    pProps.gpsDirection += L"°";
                    if (reference == L"T") pProps.gpsDirection += L" true";
                    else if (reference == L"M") pProps.gpsDirection += L" magnetic";
                }
                pProps.gpsSpeed = getProp(PKEY_GPS_Speed);
                if (pProps.gpsSpeed != L"N/A") {
                    const auto unit = getProp(PKEY_GPS_SpeedRef);
                    if (unit == L"K") pProps.gpsSpeed += L" km/h";
                    else if (unit == L"M") pProps.gpsSpeed += L" mph";
                    else if (unit == L"N") pProps.gpsSpeed += L" kn";
                }
            }

            result.properties = std::move(properties);
            result.hr = S_OK;
            return result;
        })) m_ctx.metadataRequestedSequence = sequence;
    }

    return pProps;
}

static std::wstring FormatImageDetails(const ImageProperties& props) {
    std::wstring details;
    std::wstring missing;
    auto addField = [&](const wchar_t* label, const std::wstring& value) {
        const bool unavailable = value.empty() || value == L"N/A";
        auto& section = unavailable ? missing : details;
        section += label;
        section += L": ";
        section += unavailable ? L"Missing" : value.c_str();
        section += L"\r\n";
    };

    addField(L"File", props.filePath);
    addField(L"Format", props.imageFormat);
    addField(L"Dimensions", props.dimensions);
    addField(L"Aspect Ratio", props.aspectRatio);
    addField(L"Bit Depth", props.bitDepth);
    addField(L"DPI", props.dpi);
    addField(L"Orientation", props.orientation);
    addField(L"Color Space", props.colorSpace);
    addField(L"Compression", props.compression);
    addField(L"File Size", props.fileSize);
    addField(L"Attributes", props.attributes);
    addField(L"Created", props.createdDate);
    addField(L"Modified", props.modifiedDate);
    addField(L"Last Accessed", props.accessedDate);
    addField(L"Date Taken", props.dateTaken);
    addField(L"Camera Make", props.cameraMake);
    addField(L"Camera Model", props.cameraModel);
    addField(L"Camera Serial Number", props.cameraSerial);
    addField(L"Lens Make", props.lensMake);
    addField(L"Lens Model", props.lensModel);
    addField(L"Focal Length", props.focalLength);
    addField(L"35 mm Equivalent", props.focalLength35mm);
    addField(L"Aperture", props.fStop);
    addField(L"Maximum Aperture", props.maxAperture);
    addField(L"Exposure Time", props.exposureTime);
    addField(L"ISO", props.iso);
    addField(L"Exposure Program", props.exposureProgram);
    addField(L"Exposure Compensation", props.exposureBias);
    addField(L"Brightness", props.brightness);
    addField(L"Gain Control", props.gainControl);
    addField(L"Flash", props.flash);
    addField(L"Flash Energy", props.flashEnergy);
    addField(L"Flash Make", props.flashMake);
    addField(L"Flash Model", props.flashModel);
    addField(L"Metering", props.meteringMode);
    addField(L"White Balance", props.whiteBalance);
    addField(L"Light Source", props.lightSource);
    addField(L"Digital Zoom", props.digitalZoom);
    addField(L"Subject Distance", props.subjectDistance);
    addField(L"Contrast", props.contrast);
    addField(L"Saturation", props.saturation);
    addField(L"Sharpness", props.sharpness);
    addField(L"EXIF Version", props.exifVersion);
    addField(L"GPS Coordinates", props.gpsCoordinates);
    addField(L"GPS Altitude", props.gpsAltitude);
    addField(L"GPS Date / Time", props.gpsDate);
    addField(L"GPS Camera Direction", props.gpsDirection);
    addField(L"GPS Travel Speed", props.gpsSpeed);
    addField(L"Title", props.title);
    addField(L"Subject", props.subject);
    addField(L"Comments", props.comment);
    addField(L"Keywords", props.keywords);
    addField(L"Rating", props.rating);
    addField(L"Author", props.author);
    addField(L"Software", props.software);
    addField(L"Copyright", props.copyright);

    if (!missing.empty()) {
        if (!details.empty()) details += L"\r\n";
        details += missing;
    }
    if (!details.empty()) details.resize(details.size() - 2);
    return details;
}

struct ImageDetailsDialog {
    ViewerApp& app;
    int sequence;
    ImageProperties properties;
    bool waiting = false;
};

bool ViewerApp::CanShowImageDetails() const {
    return !m_ctx.isLoading && !m_ctx.loadingFilePath.empty() && m_ctx.loadingFilePath != L"Clipboard Image";
}

void ViewerApp::ShowImageDetails() {
    if (m_ctx.hDetailsDialog || !CanShowImageDetails()) return;

    ImageDetailsDialog details{*this, m_ctx.loadSequenceId, GetCurrentOsdProperties(), m_ctx.ioBusy[0]};
    DialogBoxParamW(m_ctx.hInst, MAKEINTRESOURCEW(IDD_IMAGE_DETAILS), m_ctx.hWnd,
        ImageDetailsDialogProc, reinterpret_cast<LPARAM>(&details));
}

INT_PTR CALLBACK ViewerApp::ImageDetailsDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* details = reinterpret_cast<ImageDetailsDialog*>(GetWindowLongPtrW(hDlg, DWLP_USER));
    switch (message) {
    case WM_INITDIALOG:
        details = reinterpret_cast<ImageDetailsDialog*>(lParam);
        SetWindowLongPtrW(hDlg, DWLP_USER, lParam);
        details->app.m_ctx.hDetailsDialog = hDlg;
        SetWindowTextW(hDlg, Tr(StrId::ImageDetails));
        SetDlgItemTextW(hDlg, IDCANCEL, Tr(StrId::Close));
        if (details->waiting && !details->app.m_ctx.ioBusy[0]) {
            PostMessageW(hDlg, WM_APP_IO_READY, 0, 0);
        }
        SetDlgItemTextW(hDlg, IDC_DETAILS_TEXT, details->waiting ? L"Loading metadata…"
            : FormatImageDetails(details->properties).c_str());
        EnableWindow(GetDlgItem(hDlg, IDC_DETAILS_COPY_ALL), !details->waiting);
        return TRUE;
    case WM_APP_IO_READY:
        if (details && details->waiting) {
            auto& app = details->app;
            if (app.m_ctx.loadSequenceId == details->sequence) {
                details->properties = app.GetCurrentOsdProperties();
                if (app.m_ctx.ioBusy[0]) return TRUE;
            }
            details->waiting = false;
            SetDlgItemTextW(hDlg, IDC_DETAILS_TEXT, FormatImageDetails(details->properties).c_str());
            EnableWindow(GetDlgItem(hDlg, IDC_DETAILS_COPY_ALL), TRUE);
        }
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDC_DETAILS_COPY_ALL && details && !details->waiting) {
            const HWND edit = GetDlgItem(hDlg, IDC_DETAILS_TEXT);
            DWORD start = 0, end = 0;
            SendMessageW(edit, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
            const LRESULT firstLine = SendMessageW(edit, EM_GETFIRSTVISIBLELINE, 0, 0);
            SendMessageW(edit, EM_SETSEL, 0, -1);
            SendMessageW(edit, WM_COPY, 0, 0);
            SendMessageW(edit, EM_SETSEL, start, end);
            const LRESULT currentLine = SendMessageW(edit, EM_GETFIRSTVISIBLELINE, 0, 0);
            SendMessageW(edit, EM_LINESCROLL, 0, firstLine - currentLine);
            return TRUE;
        }
        if (LOWORD(wParam) == IDCANCEL) {
            EndDialog(hDlg, IDCANCEL);
            return TRUE;
        }
        break;
    case WM_DESTROY:
        if (details) details->app.m_ctx.hDetailsDialog = nullptr;
        break;
    }
    return FALSE;
}

void ViewerApp::ShowImageProperties() {
    if (!CanUseCurrentFile()) return;

    std::wstring filePath = m_ctx.ImagePath(m_ctx.currentImageIndex);

    // Windows property sheet
    SHObjectProperties(m_ctx.hWnd, SHOP_FILEPATH, filePath.c_str(), L"Details");
}
