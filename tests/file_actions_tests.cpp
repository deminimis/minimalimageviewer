// Fault injection is confined to this translation unit.
#include "../src/viewer.h"
#include <wrl/implements.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

static int WINAPI Report(HWND, LPCWSTR, LPCWSTR, UINT);
static HRESULT WINAPI CreateInstance(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID*);
static HANDLE WINAPI SetData(UINT, HANDLE);
static HGLOBAL WINAPI Allocate(UINT, SIZE_T);
static HGLOBAL WINAPI Free(HGLOBAL);
static BOOL WINAPI Open(HWND);
static BOOL WINAPI Close();
static BOOL WINAPI Empty();
static HANDLE WINAPI GetData(UINT);

#define MessageBoxW Report
#define CoCreateInstance CreateInstance
#define SetClipboardData SetData
#define GlobalAlloc Allocate
#define GlobalFree Free
#define OpenClipboard Open
#define CloseClipboard Close
#define EmptyClipboard Empty
#define GetClipboardData GetData
#include "../src/ui_actions.cpp"
#include "../src/image_io.cpp"
#undef MessageBoxW
#undef CoCreateInstance
#undef SetClipboardData
#undef GlobalAlloc
#undef GlobalFree
#undef OpenClipboard
#undef CloseClipboard
#undef EmptyClipboard
#undef GetClipboardData

static void Check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}

static int reports = 0;
static int allocations = 0;
static int frees = 0;
static bool acceptClipboard = false;
static bool clipboardOpen = false;
static HGLOBAL clipboardData = nullptr;
static DWORD operationFlags = 0;
static HRESULT performResult = S_OK;
static HRESULT queryResult = S_OK;
static HRESULT itemResult = S_OK;
static bool aborted = false;
static bool canRecycle = true;
static bool recycledItem = true;

static int WINAPI Report(HWND, LPCWSTR, LPCWSTR, UINT) { ++reports; return IDYES; }
static HGLOBAL WINAPI Allocate(UINT flags, SIZE_T bytes) {
    HGLOBAL memory = GlobalAlloc(flags, bytes);
    if (memory) ++allocations;
    return memory;
}
static HGLOBAL WINAPI Free(HGLOBAL memory) { ++frees; return GlobalFree(memory); }
static BOOL WINAPI Open(HWND) { Check(!clipboardOpen, "clipboard already open"); clipboardOpen = true; return TRUE; }
static BOOL WINAPI Close() { Check(clipboardOpen, "clipboard not open"); clipboardOpen = false; return TRUE; }
static BOOL WINAPI Empty() { return TRUE; }
static HANDLE WINAPI GetData(UINT format) { return format == CF_HDROP ? clipboardData : nullptr; }
static HANDLE WINAPI SetData(UINT format, HANDLE memory) {
    Check(format == CF_HDROP && clipboardOpen, "copy uses open file clipboard");
    if (!acceptClipboard) return nullptr;
    clipboardData = memory;
    return memory;
}

class FileOperation final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IFileOperation> {
    ComPtr<IFileOperationProgressSink> sink;
    ComPtr<IShellItem> item;
public:
    STDMETHOD(SetOwnerWindow)(HWND) override { return S_OK; }
    STDMETHOD(SetOperationFlags)(DWORD flags) override { operationFlags = flags; return S_OK; }
    STDMETHOD(DeleteItem)(IShellItem* value, IFileOperationProgressSink* progress) override {
        item = value; sink = progress; return S_OK;
    }
    STDMETHOD(PerformOperations)() override {
        if (FAILED(performResult)) return performResult;
        const DWORD flags = canRecycle ? TSF_DELETE_RECYCLE_IF_POSSIBLE : TSF_NORMAL;
        HRESULT hr = sink->PreDeleteItem(flags, item.Get());
        if (FAILED(hr)) return hr;
        sink->PostDeleteItem(flags, item.Get(), itemResult, recycledItem ? item.Get() : nullptr);
        return S_OK;
    }
    STDMETHOD(GetAnyOperationsAborted)(BOOL* value) override { *value = aborted; return queryResult; }
    STDMETHOD(Advise)(IFileOperationProgressSink*, DWORD*) override { return E_NOTIMPL; }
    STDMETHOD(Unadvise)(DWORD) override { return E_NOTIMPL; }
    STDMETHOD(SetProgressMessage)(LPCWSTR) override { return E_NOTIMPL; }
    STDMETHOD(SetProgressDialog)(IOperationsProgressDialog*) override { return E_NOTIMPL; }
    STDMETHOD(SetProperties)(IPropertyChangeArray*) override { return E_NOTIMPL; }
    STDMETHOD(ApplyPropertiesToItem)(IShellItem*) override { return E_NOTIMPL; }
    STDMETHOD(ApplyPropertiesToItems)(IUnknown*) override { return E_NOTIMPL; }
    STDMETHOD(RenameItem)(IShellItem*, LPCWSTR, IFileOperationProgressSink*) override { return E_NOTIMPL; }
    STDMETHOD(RenameItems)(IUnknown*, LPCWSTR) override { return E_NOTIMPL; }
    STDMETHOD(MoveItem)(IShellItem*, IShellItem*, LPCWSTR, IFileOperationProgressSink*) override { return E_NOTIMPL; }
    STDMETHOD(MoveItems)(IUnknown*, IShellItem*) override { return E_NOTIMPL; }
    STDMETHOD(CopyItem)(IShellItem*, IShellItem*, LPCWSTR, IFileOperationProgressSink*) override { return E_NOTIMPL; }
    STDMETHOD(CopyItems)(IUnknown*, IShellItem*) override { return E_NOTIMPL; }
    STDMETHOD(DeleteItems)(IUnknown*) override { return E_NOTIMPL; }
    STDMETHOD(NewItem)(IShellItem*, DWORD, LPCWSTR, LPCWSTR, IFileOperationProgressSink*) override { return E_NOTIMPL; }
};

static HRESULT WINAPI CreateInstance(REFCLSID clsid, LPUNKNOWN outer, DWORD context, REFIID iid, LPVOID* object) {
    if (clsid == CLSID_FileOperation) return Microsoft::WRL::Make<FileOperation>().CopyTo(iid, object);
    return CoCreateInstance(clsid, outer, context, iid, object);
}

static HDROP MakeDrop(const std::wstring& path) {
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT,
        sizeof(DROPFILES) + (path.size() + 2) * sizeof(wchar_t));
    Check(memory != nullptr, "drop allocation");
    auto* data = static_cast<DROPFILES*>(GlobalLock(memory));
    Check(data != nullptr, "drop lock");
    data->pFiles = sizeof(DROPFILES);
    data->fWide = TRUE;
    std::copy(path.begin(), path.end(), reinterpret_cast<wchar_t*>(data + 1));
    GlobalUnlock(memory);
    return static_cast<HDROP>(memory);
}

int wmain() {
    Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)), "COM");
    wil::unique_couninitialize_call cleanup;
    ViewerApp app;
    auto& ctx = app.GetContext();
    ctx.hWnd = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0,
        HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
    Check(ctx.hWnd != nullptr, "message window");
    ctx.loadingFilePath = L"C:\\existing.bmp";
    ctx.currentDirectory = L"C:\\";
    ctx.imageFiles = { ctx.loadingFilePath };
    ctx.currentImageIndex = 0;
    ctx.isLoading = true;
    ctx.isCropMode = true;
    const int sequence = ctx.loadSequenceId;
    auto unchanged = [&]() {
        Check(ctx.loadSequenceId == sequence && ctx.isLoading && ctx.isCropMode &&
            ctx.loadingFilePath == L"C:\\existing.bmp" && ctx.currentDirectory == L"C:\\" &&
            ctx.imageFiles.size() == 1 && ctx.currentImageIndex == 0 &&
            !ctx.pendingImageLoad && ctx.activeBackgroundThreads == 0,
            "invalid input preserves displayed image and active load");
    };
    for (const auto& path : { std::wstring(), std::wstring(MAX_PATH, L'x'),
        std::wstring(32767, L'x'), std::wstring(L"C:\\a.bmp\0extra", 14) }) {
        const int before = reports;
        app.LoadImageFromFile(path);
        Check(reports == before + 1, "loader reports invalid path");
        unchanged();
    }
    int before = reports;
    app.HandleDropFiles(MakeDrop(std::wstring(MAX_PATH, L'x')));
    Check(reports == before + 1, "drop reports long path");
    unchanged();
    clipboardData = MakeDrop(std::wstring(MAX_PATH, L'x'));
    ctx.pasteRetryUntil = GetTickCount64() + 5000;
    before = reports;
    app.HandlePaste();
    Check(!clipboardOpen && reports == before + 1, "paste closes clipboard and reports long path");
    unchanged();
    GlobalFree(clipboardData);
    clipboardData = nullptr;

    app.HandleCopy();
    Check(allocations == 1 && frees == 1 && !clipboardOpen, "failed clipboard transfer frees allocation");
    acceptClipboard = true;
    app.HandleCopy();
    Check(allocations == 2 && frees == 1 && clipboardData && !clipboardOpen,
        "successful clipboard transfer retains ownership for Windows");
    wchar_t copied[MAX_PATH]{};
    Check(DragQueryFileW(static_cast<HDROP>(clipboardData), 0, copied, ARRAYSIZE(copied)) &&
        ctx.loadingFilePath == copied, "copied path round trips");
    GlobalFree(clipboardData);
    clipboardData = nullptr;

    const auto fixture = std::filesystem::temp_directory_path() /
        (L"miv-file-actions-" + std::to_wstring(GetCurrentProcessId()) + L".bmp");
    { wil::unique_hfile file(CreateFileW(fixture.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr)); Check(static_cast<bool>(file), "delete fixture"); }
    ctx.askToDelete = false;
    ctx.loadingFilePath = fixture.wstring();
    ctx.imageFiles = { ctx.loadingFilePath };
    ctx.isSvg = true;
    ctx.svgData.allocate(1);
    ctx.isLoading = true;
    ctx.pendingImageLoad.emplace(AppContext::ImageLoadRequest{ ctx.loadSequenceId, ctx.loadingFilePath });
    auto failedDelete = [&]() {
        const int previous = reports;
        app.DeleteCurrentImage();
        Check(reports == previous + 1 && ctx.imageFiles.size() == 1 && ctx.currentImageIndex == 0 &&
            ctx.loadingFilePath == fixture.wstring() && ctx.isSvg && ctx.isLoading,
            "failed recycling reports error and preserves image");
    };
    canRecycle = false; failedDelete(); canRecycle = true;
    performResult = E_ACCESSDENIED; failedDelete(); performResult = S_OK;
    itemResult = E_ACCESSDENIED; failedDelete(); itemResult = S_OK;
    queryResult = E_FAIL; failedDelete(); queryResult = S_OK;
    aborted = true; failedDelete(); aborted = false;
    recycledItem = false; failedDelete(); recycledItem = true;
    Check((operationFlags & (FOFX_RECYCLEONDELETE | FOFX_ADDUNDORECORD | FOF_NOERRORUI | FOFX_EARLYFAILURE)) ==
        (FOFX_RECYCLEONDELETE | FOFX_ADDUNDORECORD | FOF_NOERRORUI | FOFX_EARLYFAILURE),
        "explicit recycling and undo with early error handling");
    const int loading = ctx.loadSequenceId;
    app.DeleteCurrentImage();
    Check(!ctx.isSvg && ctx.svgData.empty() && !ctx.isLoading && !ctx.pendingImageLoad && ctx.loadSequenceId != loading,
        "last deletion clears SVG and cancels pending load");

    ctx.loadingFilePath = fixture.wstring();
    ctx.imageFiles = { ctx.loadingFilePath };
    ctx.currentImageIndex = 0;
    ctx.isAnimated = true;
    ctx.isFading = true;
    ctx.animationFrameDelays = { 100, 100 };
    app.StartAnimationTimer();
    const int scanId = ctx.directoryScanId;
    ctx.directoryScanPending = true;
    ctx.stagedDirectoryScanId = scanId;
    ctx.stagedImageFiles = ctx.imageFiles;
    before = reports;
    itemResult = COPYENGINE_S_DONT_PROCESS_CHILDREN;
    app.DeleteCurrentImage();
    app.OnDirReady(scanId);
    Check(ctx.imageFiles.empty() && !ctx.directoryScanPending, "late folder scan cannot restore deleted image");
    Check(!ctx.isAnimated && !ctx.isFading && ctx.animationFrameDelays.empty() &&
        ctx.animationDeadline == std::chrono::steady_clock::time_point{}, "last deletion stops animation");
    Check(reports == before && ctx.imageFiles.empty() && ctx.currentImageIndex == -1 && ctx.loadingFilePath.empty(),
        "successful recycling with a Shell success code removes image");
    Check(std::filesystem::exists(fixture), "mock operations never delete real files");
    std::filesystem::remove(fixture);
    DestroyWindow(ctx.hWnd);
    std::puts("File action checks passed");
}
