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

static std::wstring launchedEditor, launchedCommand;
static BOOL WINAPI CaptureLaunch(LPCWSTR exe, LPWSTR command, LPSECURITY_ATTRIBUTES,
    LPSECURITY_ATTRIBUTES, BOOL, DWORD, LPVOID, LPCWSTR, LPSTARTUPINFOW, LPPROCESS_INFORMATION) {
    launchedEditor = exe;
    launchedCommand = command;
    return FALSE;
}

#define CreateProcessW CaptureLaunch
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
#undef CreateProcessW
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
static UINT expectedFormat = CF_HDROP;
static bool acceptClipboard = false;
static bool clipboardOpen = false;
static HGLOBAL clipboardData = nullptr;
static wil::unique_hbitmap clipboardBitmap;
static DWORD operationFlags = 0;
static HRESULT performResult = S_OK;
static HRESULT queryResult = S_OK;
static HRESULT itemResult = S_OK;
static bool aborted = false;
static bool canRecycle = true;
static bool recycledItem = true;

static AppContext* navigateDuringPrompt = nullptr;
static int WINAPI Report(HWND, LPCWSTR, LPCWSTR, UINT) {
    ++reports;
    if (navigateDuringPrompt) navigateDuringPrompt->currentImageIndex = 1;
    return IDYES;
}
static HGLOBAL WINAPI Allocate(UINT flags, SIZE_T bytes) {
    HGLOBAL memory = GlobalAlloc(flags, bytes);
    if (memory) ++allocations;
    return memory;
}
static HGLOBAL WINAPI Free(HGLOBAL memory) { ++frees; return GlobalFree(memory); }
static BOOL WINAPI Open(HWND) { Check(!clipboardOpen, "clipboard already open"); clipboardOpen = true; return TRUE; }
static BOOL WINAPI Close() { Check(clipboardOpen, "clipboard not open"); clipboardOpen = false; return TRUE; }
static BOOL WINAPI Empty() { return TRUE; }
static HANDLE WINAPI GetData(UINT format) {
    if (format == CF_BITMAP) return clipboardBitmap.get();
    return format == CF_HDROP ? clipboardData : nullptr;
}
static HANDLE WINAPI SetData(UINT format, HANDLE memory) {
    Check(format == expectedFormat && clipboardOpen, "copy uses expected clipboard format");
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
    const auto ini = std::filesystem::temp_directory_path() /
        (L"miv-editor-" + std::to_wstring(GetCurrentProcessId()) + L".ini");
    ctx.settingsPath = ini.wstring();
    auto setEditor = [&](LPCWSTR value) {
        Check(WritePrivateProfileStringW(L"ExternalApps", L"Editor", value, ini.c_str()), "editor setting");
    };
    for (auto invalid : { L"paint.exe", L"C:paint.exe", L"C:\\edit.cmd", L"C:\\edit.exe -x" }) {
        setEditor(invalid);
        app.OpenExternalEditor();
        Check(launchedEditor.empty(), "reject invalid editor");
    }
    const auto editor = L"C:\\Program Files\\paint.exe";
    setEditor(editor);
    ctx.isLoading = true;
    app.OpenExternalEditor();
    Check(launchedEditor.empty(), "skip loading file");
    ctx.isLoading = false;
    ctx.loadingFilePath = L"C:\\a & %b% \u732b.png";
    int priorReports = reports;
    app.OpenExternalEditor();
    Check(launchedEditor == editor && reports == priorReports + 1, "explicit editor and launch failure");
    int argc = 0;
    auto argv = CommandLineToArgvW(launchedCommand.c_str(), &argc);
    Check(argv && argc == 2 && launchedEditor == argv[0] && ctx.loadingFilePath == argv[1], "single filename argument");
    LocalFree(argv);
    std::filesystem::remove(ini);
    ctx.settingsPath.clear();
    ctx.loadingFilePath = ctx.imageFiles[0];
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

    expectedFormat = CF_UNICODETEXT;
    auto checkText = [&](WORD command, const wchar_t* expected) {
        app.WndProc(ctx.hWnd, WM_COMMAND, command, 0);
        Check(clipboardData && !clipboardOpen, "text transferred and clipboard closed");
        const auto* text = static_cast<const wchar_t*>(GlobalLock(clipboardData));
        Check(text && wcscmp(text, expected) == 0, "exact unquoted Unicode clipboard text");
        GlobalUnlock(clipboardData);
        GlobalFree(clipboardData);
        clipboardData = nullptr;
    };
    checkText(IDM_COPY_FOLDER, L"C:\\");
    ctx.loadingFilePath = L"C:\\My Photos\\猫 01.final.JPG";
    checkText(IDM_COPY_PATH, ctx.loadingFilePath.c_str());
    checkText(IDM_COPY_FILENAME, L"猫 01.final.JPG");
    checkText(IDM_COPY_FOLDER, L"C:\\My Photos");
    acceptClipboard = false;
    const int previousFrees = frees;
    app.HandleCopy(IDM_COPY_PATH);
    Check(frees == previousFrees + 1 && !clipboardOpen, "failed text transfer frees allocation");
    ctx.loadingFilePath = L"Clipboard Image";
    const int previousAllocations = allocations;
    app.HandleCopy(IDM_COPY_FILENAME);
    Check(allocations == previousAllocations && !clipboardOpen, "clipboard image has no filename");
    ctx.loadingFilePath = L"C:\\existing.bmp";

    const auto fixture = std::filesystem::temp_directory_path() /
        (L"miv-file-actions-" + std::to_wstring(GetCurrentProcessId()) + L".bmp");
    { wil::unique_hfile file(CreateFileW(fixture.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr)); Check(static_cast<bool>(file), "delete fixture"); }
    {
        const auto list = fixture.wstring() + L".txt";
        {
            wil::unique_file output(_wfsopen(list.c_str(), L"wt, ccs=UTF-8", _SH_DENYWR));
            Check(bool(output), "create playlist");
            const auto filename = fixture.filename().wstring();
            fwprintf(output.get(), L"#%ls%ls\n%ls\n%ls\n", std::wstring(MAX_PATH + 2, L'x').c_str(),
                filename.c_str(), filename.c_str(), filename.c_str());
        }
        std::vector<std::wstring> files;
        Check(ReadPlaylistFiles(list, files) && files == std::vector<std::wstring>(2, fixture.wstring()),
            "long comments ignored and repeated relative paths preserved");
        std::filesystem::remove(list);
    }
    {
        ViewerApp viewer;
        auto& state = viewer.GetContext();
        state.hWnd = ctx.hWnd;
        state.loadingFilePath = fixture.wstring();
        state.imageTitleDetails = state.loadingFilePath + L" 10x10";
        state.imageFilePrefix = fixture.parent_path().wstring() + L"\\";
        state.imageFiles = { fixture.filename().wstring() };
        state.currentImageIndex = 0;
        RenameDialog rename{ viewer, state.loadSequenceId, state.loadingFilePath, fixture.stem().wstring(), L".bmp" };
        Check(RenameFile(rename, L"..\\escape") == ERROR_INVALID_NAME, "reject directory traversal");
        Check(RenameFile(rename, L"  ") == ERROR_INVALID_NAME, "reject blank name");
        const auto stem = rename.stem + L".edited";
        const auto target = fixture.parent_path() / (stem + L".bmp");
        {
            wil::unique_hfile occupied(CreateFileW(target.c_str(), GENERIC_WRITE, FILE_SHARE_DELETE, nullptr,
                CREATE_NEW, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr));
            Check(static_cast<bool>(occupied), "create occupied destination");
            Check(RenameFile(rename, stem) != ERROR_SUCCESS && state.loadingFilePath == fixture.wstring() &&
                std::filesystem::exists(fixture), "collision leaves original intact");
        }
        Check(RenameFile(rename, stem) == ERROR_SUCCESS && std::filesystem::exists(target) &&
            state.ImagePath(0) == target.wstring() && state.loadingFilePath == target.wstring() &&
            state.imageTitleDetails == target.wstring() + L" 10x10" && state.loadSequenceId == rename.sequence &&
            !state.pendingImageLoad, "rename keeps current image and updates compact listing and title");
        state.playlistActive = true;
        state.currentDirectory = fixture.parent_path().wstring();
        state.imageFilePrefix.clear();
        state.imageFiles = { target.wstring(), L"other.bmp", target.wstring() };
        state.currentImageIndex = 2;
        RenameDialog restore{ viewer, state.loadSequenceId, target.wstring(), stem, L".bmp" };
        Check(RenameFile(restore, rename.stem) == ERROR_SUCCESS && !state.directoryScanPending &&
            state.imageFiles == std::vector<std::wstring>{ fixture.wstring(), L"other.bmp", fixture.wstring() } &&
            state.currentImageIndex == 2, "playlist rename preserves order and updates repeats");
        state.askToDelete = true;
        navigateDuringPrompt = &state;
        viewer.DeleteCurrentImage();
        navigateDuringPrompt = nullptr;
        Check(operationFlags == 0 && state.imageFiles.size() == 3, "changed selection cancels delete");
        state.askToDelete = false;
        state.currentImageIndex = 2;
        state.imageLoadWorkerActive = true;
        state.wrapAroundNavigation = false;
        viewer.DeleteCurrentImage();
        Check(state.imageFiles == std::vector<std::wstring>{ L"other.bmp" } &&
            state.loadingFilePath == L"other.bmp", "playlist delete removes repeated paths");
        operationFlags = 0;
    }
    ctx.askToDelete = false;
    ctx.isLoading = false;
    ctx.imageLoadWorkerActive = true; // Keep requests queued without decoding.
    ctx.imageFiles.push_back(L"C:\\second.bmp");
    ctx.imageFiles.push_back(L"C:\\third.bmp");
    ctx.imageFiles.emplace_back(MAX_PATH, L'x');
    app.WndProc(ctx.hWnd, WM_COMMAND, IDM_NEXT_IMG, 0);
    app.WndProc(ctx.hWnd, WM_COMMAND, IDM_NEXT_IMG, 0);
    Check(ctx.isLoading && ctx.currentImageIndex == 0 && ctx.loadingFilePath == ctx.imageFiles[2],
        "rapid navigation advances the request only");
    before = reports;
    app.DeleteCurrentImage();
    Check(reports == before && operationFlags == 0 && ctx.imageFiles.size() == 4,
        "delete is disabled during navigation");
    const int pendingSequence = ctx.loadSequenceId;
    app.WndProc(ctx.hWnd, WM_COMMAND, IDM_NEXT_IMG, 0);
    Check(reports == before + 1 && ctx.loadSequenceId == pendingSequence &&
        ctx.currentImageIndex == 0 && ctx.loadingFilePath == ctx.imageFiles[2],
        "rejected navigation preserves the displayed image and pending request");
    app.WndProc(ctx.hWnd, WM_COMMAND, IDM_PREV_IMG, 0);
    Check(ctx.loadingFilePath == ctx.imageFiles[1], "reverse navigation uses last accepted target");
    ctx.pendingImageLoad.reset();
    ctx.imageLoadWorkerActive = false;
    ctx.isLoading = false;
    ctx.loadingFilePath = fixture.wstring();
    ctx.imageFiles = { ctx.loadingFilePath };
    auto failedDelete = [&]() {
        const int previous = reports;
        app.DeleteCurrentImage();
        Check(reports == previous + 1 && ctx.imageFiles.size() == 1 && ctx.currentImageIndex == 0 &&
            ctx.loadingFilePath == fixture.wstring(), "failed recycling reports error and preserves image");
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
    before = reports;
    itemResult = COPYENGINE_S_DONT_PROCESS_CHILDREN;
    for (bool animated : { true, false }) {
        ctx.loadingFilePath = fixture.wstring();
        ctx.imageFiles = { ctx.loadingFilePath };
        ctx.currentImageIndex = 0;
        if (animated) {
            ctx.isAnimated = true;
            ctx.animationDeadline = std::chrono::steady_clock::now();
            ctx.animationCompositePending = true;
            ctx.animationFrameDelays = { 100, 100 };
        }
        else {
            ctx.isSvg = true;
            ctx.svgData.ptr = std::make_shared<BYTE[]>(1);
            ctx.svgData.len = 1;
        }
        const int scan = ++ctx.directoryScanId;
        ctx.directoryScanPending = true;
        ctx.stagedDirectoryScanId = scan;
        ctx.stagedImageFiles = ctx.imageFiles;
        const int load = ctx.loadSequenceId;
        app.DeleteCurrentImage();
        Check(reports == before && ctx.imageFiles.empty() && ctx.currentImageIndex == -1 && ctx.loadingFilePath.empty(),
            "successful recycling with a Shell success code removes image");
        Check(!ctx.isAnimated && !ctx.animationCompositePending && ctx.animationFrameDelays.empty() &&
            ctx.animationDeadline == std::chrono::steady_clock::time_point{}, "last deletion stops animation");
        Check(!ctx.isSvg && ctx.svgData.empty(), "last deletion clears SVG");
        app.OnDirReady(scan);
        Check(ctx.loadSequenceId != load && ctx.directoryScanId != scan && !ctx.directoryScanPending &&
            ctx.stagedImageFiles.empty() && ctx.imageFiles.empty(), "late scan cannot restore deleted image");
    }
    Check(std::filesystem::exists(fixture), "mock operations never delete real files");
    std::filesystem::remove(fixture);

    Check(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&ctx.wicFactory))), "WIC");
    ctx.rotationAngle = 90;
    ctx.isFlippedHorizontal = true;
    ctx.pasteRetryUntil = GetTickCount64() + 5000;
    app.HandlePaste();
    Check(!clipboardOpen && ctx.rotationAngle == 90 && ctx.isFlippedHorizontal,
        "empty clipboard preserves orientation");
    clipboardBitmap.reset(CreateBitmap(2, 1, 1, 32, nullptr));
    Check(static_cast<bool>(clipboardBitmap), "clipboard bitmap");
    ctx.pasteRetryUntil = GetTickCount64() + 5000;
    app.HandlePaste();
    Check(!clipboardOpen && ctx.wicConverter && ctx.loadingFilePath == L"Clipboard Image", "bitmap pasted");
    Check(ctx.rotationAngle == 0 && !ctx.isFlippedHorizontal, "pasted bitmap starts unrotated and unflipped");
    DestroyWindow(ctx.hWnd);
    std::puts("File action checks passed");
}
