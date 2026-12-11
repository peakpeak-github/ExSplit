#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <shldisp.h>
#include <shdispid.h>
#include <commctrl.h>
#include <string>
#include "resource.h"

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")

using namespace std;
#include "exsplit.h"

constexpr const int PANE_COUNT = 2;
constexpr const int SPLITTER_WIDTH = 6;   // 96-dpi units
constexpr const int ADDRESS_HEIGHT = 26;  // 96-dpi units
constexpr const int ADDRESS_ID_BASE = 100;
constexpr const int BACK_ID_BASE = 200;
constexpr const int UP_ID_BASE = 300;
constexpr const char *DEFAULT_PATH = "C:\\";

class BrowserEvents : public IExplorerBrowserEvents, public IServiceProvider, public ICommDlgBrowser, public IDispatch
{
public:
    explicit BrowserEvents(int index) : m_index(index) {}
    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void **ppv);
    IFACEMETHODIMP_(ULONG) AddRef() { return 1; }
    IFACEMETHODIMP_(ULONG) Release() { return 1; }
    // IExplorerBrowserEvents
    IFACEMETHODIMP OnNavigationPending(PCIDLIST_ABSOLUTE);
    IFACEMETHODIMP OnNavigationFailed(PCIDLIST_ABSOLUTE);
    IFACEMETHODIMP OnViewCreated(IShellView *view);
    IFACEMETHODIMP OnNavigationComplete(PCIDLIST_ABSOLUTE pidlFolder);
    // IServiceProvider
    IFACEMETHODIMP QueryService(REFGUID guidService, REFIID riid, void **ppv);
    // ICommDlgBrowser
    IFACEMETHODIMP OnDefaultCommand(IShellView *view);
    IFACEMETHODIMP OnStateChange(IShellView *, ULONG) { return S_OK; }
    IFACEMETHODIMP IncludeObject(IShellView *, PCUITEMID_CHILD) { return S_OK; }
    // IDispatch (DShellFolderViewEvents from the view)
    IFACEMETHODIMP GetTypeInfoCount(UINT *count) { *count = 0; return S_OK; }
    IFACEMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **) { return E_NOTIMPL; }
    IFACEMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *, UINT, LCID, DISPID *) { return E_NOTIMPL; }
    IFACEMETHODIMP Invoke(DISPID dispIdMember, REFIID riid, LCID lcid, WORD flags, DISPPARAMS *params, VARIANT *result, EXCEPINFO *exception, UINT *argError);
private:
    int m_index;
};
struct Pane
{
    HWND backButton;
    HWND upButton;
    HWND address;
    IExplorerBrowser *browser;
    BrowserEvents *events;
    DWORD adviseCookie;
    IConnectionPoint *viewEvents;
    DWORD viewEventsCookie;
};
static HWND g_mainWnd = nullptr;
static Pane g_panes[PANE_COUNT] = {};
static string g_startPaths[PANE_COUNT];
static string g_currentPaths[PANE_COUNT];
static double g_splitRatio = 0.5;
static bool g_dragging = false;
static RECT g_splitterRect = {};
static UINT g_dpi = 96;
static HFONT g_font = nullptr;
static HFONT g_iconFont = nullptr;

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int showCmd)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // OLE (not just COM) is required for drag and drop
    if (FAILED(OleInitialize(nullptr)))
        return 1;
    INITCOMMONCONTROLSEX icc = {};
    icc.dwSize = static_cast<DWORD>(sizeof(icc));
    icc.dwICC = ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS;
    InitCommonControlsEx(&icc);

    // Last used paths, overridden by command line arguments
    LoadSettings();
    if (__argc > 1)
        g_startPaths[0] = __argv[1];
    if (__argc > 2)
        g_startPaths[1] = __argv[2];

    WNDCLASSEXA wc = {};
    wc.cbSize = static_cast<UINT>(sizeof(wc));
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconA(instance, MAKEINTRESOURCEA(IDI_EXSPLIT));
    wc.hbrBackground = reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(COLOR_BTNFACE + 1));
    wc.lpszClassName = "ExsplitMain";
    RegisterClassExA(&wc);

    HWND hwnd = CreateWindowExA(0, "ExsplitMain", "Exsplit", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr, instance, nullptr);
    if (hwnd == nullptr)
    {
        OleUninitialize();
        return 1;
    }
    ShowWindow(hwnd, showCmd);
    UpdateWindow(hwnd);

    MSG msg = {};
    while (GetMessageA(&msg, nullptr, 0, 0) > 0)
    {
        if (HandleKeyboard(msg))
            continue;
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    OleUninitialize();
    return static_cast<int>(msg.wParam);
}
static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        g_mainWnd = hwnd;
        g_dpi = GetDpiForWindow(hwnd);
        CreateUiFont();
        for (int i = 0; i < PANE_COUNT; i++)
            if (!CreatePane(hwnd, i, g_startPaths[i]))
                return -1;
        return 0;
    }
    case WM_SIZE:
        LayoutPanes(hwnd);
        return 0;
    case WM_SETFOCUS:
        FocusView(0);
        return 0;
    case WM_COMMAND:
    {
        if (HIWORD(wParam) == BN_CLICKED)
        {
            int id = static_cast<int>(LOWORD(wParam));
            for (int i = 0; i < PANE_COUNT; i++)
            {
                if (g_panes[i].browser == nullptr)
                    continue;
                if (id == BACK_ID_BASE + i)
                {
                    g_panes[i].browser->BrowseToIDList(nullptr, SBSP_NAVIGATEBACK);
                    FocusView(i);
                    return 0;
                }
                if (id == UP_ID_BASE + i)
                {
                    g_panes[i].browser->BrowseToIDList(nullptr, SBSP_PARENT);
                    FocusView(i);
                    return 0;
                }
            }
        }
        break;
    }
    case WM_SETCURSOR:
    {
        if (reinterpret_cast<HWND>(wParam) == hwnd && LOWORD(lParam) == HTCLIENT)
        {
            POINT pt = {};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            if (PtInRect(&g_splitterRect, pt))
            {
                SetCursor(LoadCursor(nullptr, IDC_SIZEWE));
                return TRUE;
            }
        }
        break;
    }
    case WM_LBUTTONDOWN:
    {
        POINT pt = { static_cast<LONG>(static_cast<short>(LOWORD(lParam))), static_cast<LONG>(static_cast<short>(HIWORD(lParam))) };
        if (PtInRect(&g_splitterRect, pt))
        {
            g_dragging = true;
            SetCapture(hwnd);
        }
        return 0;
    }
    case WM_MOUSEMOVE:
    {
        if (g_dragging)
        {
            RECT client = {};
            GetClientRect(hwnd, &client);
            if (client.right > 0)
            {
                int x = static_cast<int>(static_cast<short>(LOWORD(lParam)));
                double ratio = static_cast<double>(x) / static_cast<double>(client.right);
                if (ratio < 0.15)
                {
                    ratio = 0.15;
                }
                if (ratio > 0.85)
                {
                    ratio = 0.85;
                }
                g_splitRatio = ratio;
                LayoutPanes(hwnd);
            }
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (g_dragging)
        {
            g_dragging = false;
            ReleaseCapture();
        }
        return 0;
    case WM_CAPTURECHANGED:
        g_dragging = false;
        return 0;
    case WM_DPICHANGED:
    {
        g_dpi = static_cast<UINT>(HIWORD(wParam));
        CreateUiFont();
        for (int i = 0; i < PANE_COUNT; i++)
        {
            SendMessageA(g_panes[i].backButton, WM_SETFONT, reinterpret_cast<WPARAM>(g_iconFont), TRUE);
            SendMessageA(g_panes[i].upButton, WM_SETFONT, reinterpret_cast<WPARAM>(g_iconFont), TRUE);
            SendMessageA(g_panes[i].address, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
        }
        const RECT *suggested = reinterpret_cast<const RECT *>(lParam);
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
            suggested->right - suggested->left, suggested->bottom - suggested->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_DESTROY:
        SaveSettings();
        DestroyPanes();
        if (g_font != nullptr)
        {
            DeleteObject(g_font);
            g_font = nullptr;
        }
        if (g_iconFont != nullptr)
        {
            DeleteObject(g_iconFont);
            g_iconFont = nullptr;
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}
////////////////////////////////////////////////////////////////////////////////////
// Enter in the address bar navigates the pane
//
static LRESULT CALLBACK AddressProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR)
{
    if (msg == WM_KEYDOWN && wParam == VK_RETURN)
    {
        int length = GetWindowTextLengthA(hwnd);
        string text(static_cast<size_t>(length) + 1, '\0');
        GetWindowTextA(hwnd, &text[0], length + 1);
        text.resize(static_cast<size_t>(length));
        if (NavigateTo(static_cast<int>(id), text))
            FocusView(static_cast<int>(id));
        else
            MessageBeep(MB_ICONWARNING);
        return 0;
    }
    if (msg == WM_CHAR && wParam == VK_RETURN)
        return 0; // suppress the beep
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(hwnd, AddressProc, id);
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}
static bool CreatePane(HWND parent, int index, const string &path)
{
    Pane &pane = g_panes[index];
    HINSTANCE instance = GetModuleHandleA(nullptr);

    // Back and Up buttons using Segoe MDL2 Assets glyphs (same icons as Explorer)
    pane.backButton = CreateWindowExW(0, L"BUTTON", L"\xE72B", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, 0, 0, 0, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(BACK_ID_BASE + index)), instance, nullptr);
    pane.upButton = CreateWindowExW(0, L"BUTTON", L"\xE74A", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, 0, 0, 0, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(UP_ID_BASE + index)), instance, nullptr);
    SendMessageA(pane.backButton, WM_SETFONT, reinterpret_cast<WPARAM>(g_iconFont), TRUE);
    SendMessageA(pane.upButton, WM_SETFONT, reinterpret_cast<WPARAM>(g_iconFont), TRUE);

    pane.address = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        0, 0, 0, 0, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ADDRESS_ID_BASE + index)), instance, nullptr);
    SendMessageA(pane.address, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
    SetWindowSubclass(pane.address, AddressProc, static_cast<UINT_PTR>(index), 0);

    if (FAILED(CoCreateInstance(CLSID_ExplorerBrowser, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pane.browser))))
        return false;

    // Site must be set before Initialize so the view finds our ICommDlgBrowser
    pane.events = new BrowserEvents(index);
    IUnknown_SetSite(pane.browser, static_cast<IServiceProvider *>(pane.events));

    RECT rc = {};
    FOLDERSETTINGS fs = {};
    fs.ViewMode = FVM_DETAILS;
    fs.fFlags = 0;
    if (FAILED(pane.browser->Initialize(parent, &rc, &fs)))
    {
        IUnknown_SetSite(pane.browser, nullptr);
        pane.browser->Release();
        pane.browser = nullptr;
        return false;
    }
    // Show the navigation pane (folder tree) like the classic Explorer
    pane.browser->SetOptions(static_cast<EXPLORER_BROWSER_OPTIONS>(EBO_SHOWFRAMES | EBO_NOBORDER));
    pane.browser->Advise(pane.events, &pane.adviseCookie);

    // Saved path may no longer exist (e.g. removed USB drive); remote paths need a login and would block
    if (IsRemotePath(path) || !NavigateTo(index, path))
        NavigateTo(index, DEFAULT_PATH);
    return true;
}
static void DestroyPanes()
{
    for (int i = 0; i < PANE_COUNT; i++)
    {
        Pane &pane = g_panes[i];
        if (pane.browser != nullptr)
        {
            if (pane.adviseCookie != 0)
                pane.browser->Unadvise(pane.adviseCookie);
            DisconnectViewEvents(i);
            IUnknown_SetSite(pane.browser, nullptr);
            pane.browser->Destroy();
            pane.browser->Release();
            pane.browser = nullptr;
        }
        delete pane.events;
        pane.events = nullptr;
    }
}
static void LayoutPanes(HWND hwnd)
{
    if (g_panes[0].address == nullptr || g_panes[1].address == nullptr)
        return;

    RECT client = {};
    GetClientRect(hwnd, &client);
    int width = static_cast<int>(client.right - client.left);
    int height = static_cast<int>(client.bottom - client.top);
    int splitter = Scale(SPLITTER_WIDTH);
    int addressHeight = Scale(ADDRESS_HEIGHT);
    int buttonWidth = addressHeight;
    int leftWidth = static_cast<int>(static_cast<double>(width - splitter) * g_splitRatio);

    int x[PANE_COUNT] = { 0, leftWidth + splitter };
    int w[PANE_COUNT] = { leftWidth, width - splitter - leftWidth };
    SetRect(&g_splitterRect, leftWidth, 0, leftWidth + splitter, height);

    for (int i = 0; i < PANE_COUNT; i++)
    {
        int addressWidth = w[i] - 2 * buttonWidth;
        if (addressWidth < 0)
            addressWidth = 0;
        MoveWindow(g_panes[i].backButton, x[i], 0, buttonWidth, addressHeight, TRUE);
        MoveWindow(g_panes[i].upButton, x[i] + buttonWidth, 0, buttonWidth, addressHeight, TRUE);
        MoveWindow(g_panes[i].address, x[i] + 2 * buttonWidth, 0, addressWidth, addressHeight, TRUE);
        if (g_panes[i].browser != nullptr)
        {
            RECT browserRect = {};
            SetRect(&browserRect, x[i], addressHeight, x[i] + w[i], height);
            g_panes[i].browser->SetRect(nullptr, browserRect);
        }
    }
    InvalidateRect(hwnd, &g_splitterRect, TRUE);
}
////////////////////////////////////////////////////////////////////////////////////
// Routes keyboard input to the pane that has focus; returns true if consumed
//
static bool HandleKeyboard(MSG &msg)
{
    if (msg.message < WM_KEYFIRST || msg.message > WM_KEYLAST)
        return false;
    int index = PaneFromWindow(msg.hwnd);
    if (index < 0)
        return false;
    // Leave address bar and inline rename edit alone
    char className[32] = {};
    GetClassNameA(msg.hwnd, className, static_cast<int>(sizeof(className)));
    if (lstrcmpiA(className, "Edit") == 0)
        return false;
    Pane &pane = g_panes[index];
    if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN)
    {
        bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        if (!alt && msg.wParam == VK_F5)
        {
            TransferSelection(index, false);
            return true;
        }
        if (!alt && msg.wParam == VK_F6)
        {
            TransferSelection(index, true);
            return true;
        }
        if ((alt && msg.wParam == VK_LEFT) || (!alt && msg.wParam == VK_BACK))
        {
            pane.browser->BrowseToIDList(nullptr, SBSP_NAVIGATEBACK);
            return true;
        }
        if (alt && msg.wParam == VK_RIGHT)
        {
            pane.browser->BrowseToIDList(nullptr, SBSP_NAVIGATEFORWARD);
            return true;
        }
        if (alt && msg.wParam == VK_UP)
        {
            pane.browser->BrowseToIDList(nullptr, SBSP_PARENT);
            return true;
        }
    }
    // Let the view handle its own accelerators (Delete, F2, Ctrl+C, Ctrl+V ...)
    bool handled = false;
    IInputObject *input = nullptr;
    if (SUCCEEDED(pane.browser->QueryInterface(IID_PPV_ARGS(&input))))
    {
        handled = (input->TranslateAcceleratorIO(&msg) == S_OK);
        input->Release();
    }
    return handled;
}
static bool NavigateTo(int index, const string &path)
{
    wstring widePath = ToWide(path);
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(SHParseDisplayName(widePath.c_str(), nullptr, &pidl, 0, nullptr)))
        return false;
    HRESULT hr = g_panes[index].browser->BrowseToIDList(pidl, SBSP_ABSOLUTE);
    CoTaskMemFree(pidl);
    return SUCCEEDED(hr);
}
////////////////////////////////////////////////////////////////////////////////////
// Copies or moves the selected items to the folder shown in the other pane
//
static void TransferSelection(int sourceIndex, bool move)
{
    IFolderView2 *sourceView = nullptr;
    IFolderView2 *targetView = nullptr;
    IShellItemArray *items = nullptr;
    IShellItem *destination = nullptr;
    IFileOperation *operation = nullptr;

    if (SUCCEEDED(g_panes[sourceIndex].browser->GetCurrentView(IID_PPV_ARGS(&sourceView))) &&
        SUCCEEDED(sourceView->GetSelection(FALSE, &items)) && items != nullptr &&
        SUCCEEDED(g_panes[1 - sourceIndex].browser->GetCurrentView(IID_PPV_ARGS(&targetView))) &&
        SUCCEEDED(targetView->GetFolder(IID_PPV_ARGS(&destination))) &&
        SUCCEEDED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&operation))))
    {
        operation->SetOwnerWindow(g_mainWnd);
        HRESULT hr = move ? operation->MoveItems(items, destination) : operation->CopyItems(items, destination);
        if (SUCCEEDED(hr))
            operation->PerformOperations();
    }
    if (operation != nullptr)
        operation->Release();
    if (destination != nullptr)
        destination->Release();
    if (targetView != nullptr)
        targetView->Release();
    if (items != nullptr)
        items->Release();
    if (sourceView != nullptr)
        sourceView->Release();
}
static void FocusView(int index)
{
    if (g_panes[index].browser == nullptr)
        return;
    IShellView *view = nullptr;
    if (SUCCEEDED(g_panes[index].browser->GetCurrentView(IID_PPV_ARGS(&view))))
    {
        HWND viewWnd = nullptr;
        if (SUCCEEDED(view->GetWindow(&viewWnd)) && viewWnd != nullptr)
            SetFocus(viewWnd);
        view->Release();
    }
}
////////////////////////////////////////////////////////////////////////////////////
// Returns the pane index that owns hwnd, or -1
//
static int PaneFromWindow(HWND hwnd)
{
    HWND top = GetTopChild(hwnd);
    if (top == nullptr)
        return -1;
    for (int i = 0; i < PANE_COUNT; i++)
    {
        if (top == g_panes[i].address)
            return i;
        if (g_panes[i].browser == nullptr)
            continue;
        IShellView *view = nullptr;
        if (SUCCEEDED(g_panes[i].browser->GetCurrentView(IID_PPV_ARGS(&view))))
        {
            HWND viewWnd = nullptr;
            bool match = SUCCEEDED(view->GetWindow(&viewWnd)) && GetTopChild(viewWnd) == top;
            view->Release();
            if (match)
                return i;
        }
    }
    return -1;
}
////////////////////////////////////////////////////////////////////////////////////
// Walks up to the ancestor that is a direct child of the main window
//
static HWND GetTopChild(HWND hwnd)
{
    while (hwnd != nullptr)
    {
        HWND parent = GetParent(hwnd);
        if (parent == g_mainWnd)
            return hwnd;
        hwnd = parent;
    }
    return nullptr;
}
static void LoadSettings()
{
    string file = GetSettingsPath();
    for (int i = 0; i < PANE_COUNT; i++)
    {
        string key = "Pane" + to_string(i);
        char value[2048] = {};
        GetPrivateProfileStringA("Paths", key.c_str(), DEFAULT_PATH, value, static_cast<DWORD>(sizeof(value)), file.c_str());
        g_startPaths[i] = value;
    }
}
static void SaveSettings()
{
    string file = GetSettingsPath();
    for (int i = 0; i < PANE_COUNT; i++)
    {
        if (!g_currentPaths[i].empty())
        {
            string key = "Pane" + to_string(i);
            WritePrivateProfileStringA("Paths", key.c_str(), g_currentPaths[i].c_str(), file.c_str());
        }
    }
}
////////////////////////////////////////////////////////////////////////////////////
// Exsplit.ini next to the executable
//
static string GetSettingsPath()
{
    char buffer[MAX_PATH] = {};
    DWORD length = GetModuleFileNameA(nullptr, buffer, static_cast<DWORD>(sizeof(buffer)));
    string path(buffer, static_cast<size_t>(length));
    size_t dot = path.find_last_of('.');
    if (dot != string::npos)
        path.resize(dot);
    return path + ".ini";
}
/////////////////////////////////////////////////////////////////////////////////////////
// Text font for the address bars and icon font for the buttons, scaled to current DPI
//
static void CreateUiFont()
{
    if (g_font != nullptr)
        DeleteObject(g_font);
    if (g_iconFont != nullptr)
        DeleteObject(g_iconFont);
    NONCLIENTMETRICSW ncm = {};
    ncm.cbSize = static_cast<UINT>(sizeof(ncm));
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, ncm.cbSize, &ncm, 0, g_dpi);
    g_font = CreateFontIndirectW(&ncm.lfMessageFont);

    LOGFONTW iconFont = {};
    iconFont.lfHeight = -MulDiv(10, static_cast<int>(g_dpi), 72);
    iconFont.lfWeight = FW_NORMAL;
    iconFont.lfCharSet = DEFAULT_CHARSET;
    iconFont.lfQuality = CLEARTYPE_QUALITY;
    lstrcpyW(iconFont.lfFaceName, L"Segoe MDL2 Assets");
    g_iconFont = CreateFontIndirectW(&iconFont);
}
static int Scale(int value)
{
    return MulDiv(value, static_cast<int>(g_dpi), 96);
}
static wstring ToWide(const string &text)
{
    int length = MultiByteToWideChar(CP_ACP, 0, text.c_str(), -1, nullptr, 0);
    if (length <= 0)
        return wstring();
    wstring result(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_ACP, 0, text.c_str(), -1, &result[0], length);
    result.resize(static_cast<size_t>(length - 1));
    return result;
}
static string ToAnsi(const wchar_t *text)
{
    int length = WideCharToMultiByte(CP_ACP, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (length <= 0)
        return string();
    string result(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_ACP, 0, text, -1, &result[0], length, nullptr, nullptr);
    result.resize(static_cast<size_t>(length - 1));
    return result;
}
IFACEMETHODIMP BrowserEvents::QueryInterface(REFIID riid, void **ppv)
{
    if (riid == IID_IUnknown || riid == IID_IExplorerBrowserEvents)
    {
        *ppv = static_cast<IExplorerBrowserEvents *>(this);
        return S_OK;
    }
    if (riid == IID_IServiceProvider)
    {
        *ppv = static_cast<IServiceProvider *>(this);
        return S_OK;
    }
    if (riid == IID_ICommDlgBrowser)
    {
        *ppv = static_cast<ICommDlgBrowser *>(this);
        return S_OK;
    }
    if (riid == IID_IDispatch || riid == DIID_DShellFolderViewEvents)
    {
        *ppv = static_cast<IDispatch *>(this);
        return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
}
////////////////////////////////////////////////////////////////////////////////////
// Keeps the address bar in sync and remembers the folder for next start
//
IFACEMETHODIMP BrowserEvents::OnNavigationComplete(PCIDLIST_ABSOLUTE pidlFolder)
{
    PWSTR name = nullptr;

    // Normally the indicator stays until the view reports the file list is done
    // (see Invoke); without view events there is nothing to wait for
    if (g_panes[m_index].viewEvents == nullptr)
        StopBusyIndicator();

    if (SUCCEEDED(SHGetNameFromIDList(pidlFolder, SIGDN_DESKTOPABSOLUTEEDITING, &name)))
    {
        SetWindowTextA(g_panes[m_index].address, ToAnsi(name).c_str());
        CoTaskMemFree(name);
    }

    // Parsing name also works for virtual folders like "This PC".
    // Remote locations are not remembered (no login at startup); keep the last local folder
    PWSTR parsingName = nullptr;
    if (SUCCEEDED(SHGetNameFromIDList(pidlFolder, SIGDN_DESKTOPABSOLUTEPARSING, &parsingName)))
    {
        string path = ToAnsi(parsingName);
        if (!IsRemotePath(path))
            g_currentPaths[m_index] = path;
        CoTaskMemFree(parsingName);
    }
    return S_OK;
}
////////////////////////////////////////////////////////////////////////////////////
// The view asks the browser frame for ICommDlgBrowser through this service
//
IFACEMETHODIMP BrowserEvents::QueryService(REFGUID guidService, REFIID riid, void **ppv)
{
    if (guidService == SID_SExplorerBrowserFrame)
        return QueryInterface(riid, ppv);
    *ppv = nullptr;
    return E_NOINTERFACE;
}
////////////////////////////////////////////////////////////////////////////////////
// Double-click / Enter: browse folders in place instead of letting
// the namespace (e.g. FTP) open them in a new Explorer window
//
IFACEMETHODIMP BrowserEvents::OnDefaultCommand(IShellView *view)
{
    HRESULT result = S_FALSE; // S_FALSE = let the view perform its default action
    IFolderView2 *folderView = nullptr;
    if (SUCCEEDED(view->QueryInterface(IID_PPV_ARGS(&folderView))))
    {
        IShellItemArray *items = nullptr;
        if (SUCCEEDED(folderView->GetSelection(FALSE, &items)) && items != nullptr)
        {
            DWORD count = 0;
            items->GetCount(&count);
            IShellItem *item = nullptr;
            if (count == 1 && SUCCEEDED(items->GetItemAt(0, &item)))
            {
                // Folders only; zip files (folder + stream) keep their normal behavior
                SFGAOF attributes = 0;
                item->GetAttributes(SFGAO_FOLDER | SFGAO_STREAM, &attributes);
                if ((attributes & SFGAO_FOLDER) != 0 && (attributes & SFGAO_STREAM) == 0)
                {
                    if (SUCCEEDED(g_panes[m_index].browser->BrowseToObject(item, SBSP_DEFBROWSER)))
                        result = S_OK;
                }
                else
                {
                    // ftp:// has no handler on modern Windows; open a local copy instead
                    PWSTR url = nullptr;
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &url)))
                    {
                        bool isFtp = _wcsnicmp(url, L"ftp://", 6) == 0;
                        CoTaskMemFree(url);
                        if (isFtp)
                        {
                            OpenRemoteFile(item);
                            result = S_OK;
                        }
                    }
                }
                item->Release();
            }
            items->Release();
        }
        folderView->Release();
    }
    return result;
}
//////////////////////////////////////////////////////////////////////////////////////////////////////
// Copies a file from an FTP folder to %TEMP%\ExSplit and opens it with its associated program
//
static void OpenRemoteFile(IShellItem *item)
{
    PWSTR name = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &name)))
        return;
    wstring fileName = name;
    CoTaskMemFree(name);

    wchar_t tempPath[MAX_PATH] = {};
    GetTempPathW(static_cast<DWORD>(MAX_PATH), tempPath);
    wstring folder = wstring(tempPath) + L"ExSplit";
    CreateDirectoryW(folder.c_str(), nullptr);

    IShellItem *destination = nullptr;
    IFileOperation *operation = nullptr;
    bool copied = false;
    if (SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&destination))) &&
        SUCCEEDED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&operation))))
    {
        operation->SetOwnerWindow(g_mainWnd);
        // Overwrite an earlier temp copy without asking
        operation->SetOperationFlags(static_cast<DWORD>(FOF_NOCONFIRMATION | FOF_NOCONFIRMMKDIR));
        BOOL aborted = FALSE;
        if (SUCCEEDED(operation->CopyItem(item, destination, fileName.c_str(), nullptr)) &&
            SUCCEEDED(operation->PerformOperations()) &&
            SUCCEEDED(operation->GetAnyOperationsAborted(&aborted)) && !aborted)
            copied = true;
    }
    if (operation != nullptr)
        operation->Release();
    if (destination != nullptr)
        destination->Release();

    if (copied)
    {
        wstring localPath = folder + L"\\" + fileName;
        ShellExecuteW(g_mainWnd, nullptr, localPath.c_str(), nullptr, folder.c_str(), SW_SHOWNORMAL);
    }
}
//////////////////////////////////////////////////////////////////////////////
// FTP URLs and network locations (folder shortcuts in Network Shortcuts)
// need a login, so they are neither remembered nor opened at startup
//
static bool IsRemotePath(const string &path)
{
    if (_strnicmp(path.c_str(), "ftp://", 6) == 0)
        return true;
    bool remote = false;
    PWSTR netHood = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_NetHood, 0, nullptr, &netHood)))
    {
        string prefix = ToAnsi(netHood) + "\\";
        remote = _strnicmp(path.c_str(), prefix.c_str(), prefix.size()) == 0;
        CoTaskMemFree(netHood);
    }
    return remote;
}
//////////////////////////////////////////////////////////////////////////////
// Busy indicator: a marquee progress window on its own thread, so it keeps
// animating while a slow navigation (FTP) blocks the main thread
//
static HANDLE g_busyThread = nullptr;
static HANDLE g_busyDone = nullptr;
static RECT g_busyRect = {};

IFACEMETHODIMP BrowserEvents::OnNavigationPending(PCIDLIST_ABSOLUTE)
{
    StartBusyIndicator(m_index);
    return S_OK;
}
IFACEMETHODIMP BrowserEvents::OnNavigationFailed(PCIDLIST_ABSOLUTE)
{
    StopBusyIndicator();
    return S_OK;
}
IFACEMETHODIMP BrowserEvents::OnViewCreated(IShellView *view)
{
    ConnectViewEvents(m_index, view);
    return S_OK;
}
//////////////////////////////////////////////////////////////////////////////
// View event: the file list has been fully enumerated (may take long on FTP)
//
IFACEMETHODIMP BrowserEvents::Invoke(DISPID dispIdMember, REFIID, LCID, WORD, DISPPARAMS *, VARIANT *, EXCEPINFO *, UINT *)
{
    if (dispIdMember == DISPID_FILELISTENUMDONE)
        StopBusyIndicator();
    return S_OK;
}
//////////////////////////////////////////////////////////////////////////////
// Subscribes to DShellFolderViewEvents of a newly created view
//
static void ConnectViewEvents(int index, IShellView *view)
{
    DisconnectViewEvents(index);
    Pane &pane = g_panes[index];
    IDispatch *viewDispatch = nullptr;
    if (FAILED(view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARGS(&viewDispatch))))
        return;
    IConnectionPointContainer *container = nullptr;
    if (SUCCEEDED(viewDispatch->QueryInterface(IID_PPV_ARGS(&container))))
    {
        if (SUCCEEDED(container->FindConnectionPoint(DIID_DShellFolderViewEvents, &pane.viewEvents)) &&
            FAILED(pane.viewEvents->Advise(static_cast<IDispatch *>(pane.events), &pane.viewEventsCookie)))
        {
            pane.viewEvents->Release();
            pane.viewEvents = nullptr;
        }
        container->Release();
    }
    viewDispatch->Release();
}
//////////////////////////////////////////////////////////////////////////////
// Unsubscribes from the current view's events
//
static void DisconnectViewEvents(int index)
{
    Pane &pane = g_panes[index];
    if (pane.viewEvents == nullptr)
        return;
    pane.viewEvents->Unadvise(pane.viewEventsCookie);
    pane.viewEvents->Release();
    pane.viewEvents = nullptr;
    pane.viewEventsCookie = 0;
}
//////////////////////////////////////////////////////////////////////////////
// Starts the indicator thread, centered over the pane's file list
//
static void StartBusyIndicator(int index)
{
    StopBusyIndicator();

    RECT backRect = {};
    RECT addressRect = {};
    RECT clientRect = {};
    GetWindowRect(g_panes[index].backButton, &backRect);
    GetWindowRect(g_panes[index].address, &addressRect);
    GetClientRect(g_mainWnd, &clientRect);
    POINT bottom = { 0, clientRect.bottom };
    ClientToScreen(g_mainWnd, &bottom);

    int width = Scale(260);
    int height = Scale(60);
    int centerX = static_cast<int>((backRect.left + addressRect.right) / 2);
    int centerY = static_cast<int>((addressRect.bottom + bottom.y) / 2);
    SetRect(&g_busyRect, centerX - width / 2, centerY - height / 2, centerX + width / 2, centerY + height / 2);

    g_busyDone = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    g_busyThread = CreateThread(nullptr, 0, BusyThreadProc, g_busyDone, 0, nullptr);
}
//////////////////////////////////////////////////////////////////////////////
// Signals the indicator thread to close and waits for it
//
static void StopBusyIndicator()
{
    if (g_busyThread == nullptr)
        return;
    SetEvent(g_busyDone);
    WaitForSingleObject(g_busyThread, 2000);
    CloseHandle(g_busyThread);
    CloseHandle(g_busyDone);
    g_busyThread = nullptr;
    g_busyDone = nullptr;
}
//////////////////////////////////////////////////////////////////////////////
// Indicator thread: shows an unowned, non-activating popup with a marquee bar
// until the done event is signaled
//
static DWORD WINAPI BusyThreadProc(LPVOID param)
{
    HANDLE doneEvent = static_cast<HANDLE>(param);

    // Short navigations finish before the indicator would appear
    if (WaitForSingleObject(doneEvent, 400) == WAIT_OBJECT_0)
        return 0;

    HINSTANCE instance = GetModuleHandleA(nullptr);
    WNDCLASSEXA wc = {};
    wc.cbSize = static_cast<UINT>(sizeof(wc));
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(nullptr, IDC_WAIT);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(COLOR_WINDOW + 1));
    wc.lpszClassName = "ExsplitBusy";
    RegisterClassExA(&wc); // fails harmlessly if already registered

    int width = static_cast<int>(g_busyRect.right - g_busyRect.left);
    int height = static_cast<int>(g_busyRect.bottom - g_busyRect.top);
    // No owner: an owner on the blocked main thread would block this window too
    HWND popup = CreateWindowExA(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, "ExsplitBusy", "",
        WS_POPUP | WS_BORDER, g_busyRect.left, g_busyRect.top, width, height, nullptr, nullptr, instance, nullptr);
    if (popup == nullptr)
        return 0;

    int margin = Scale(10);
    int labelHeight = Scale(18);
    int barHeight = Scale(16);
    HWND label = CreateWindowExA(0, "STATIC", "Loading...", WS_CHILD | WS_VISIBLE | SS_CENTER,
        margin, margin, width - 2 * margin, labelHeight, popup, nullptr, instance, nullptr);
    SendMessageA(label, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), FALSE);
    HWND bar = CreateWindowExA(0, PROGRESS_CLASSA, "", WS_CHILD | WS_VISIBLE | PBS_MARQUEE,
        margin, margin + labelHeight + Scale(4), width - 2 * margin, barHeight, popup, nullptr, instance, nullptr);
    SendMessageA(bar, PBM_SETMARQUEE, TRUE, 30);
    ShowWindow(popup, SW_SHOWNOACTIVATE);

    // Pump messages (marquee animation runs on timers) until done;
    // give up after 60 s as a safety net in case the done event never comes
    ULONGLONG deadline = GetTickCount64() + 60000;
    MSG msg = {};
    for (;;)
    {
        ULONGLONG now = GetTickCount64();
        if (now >= deadline)
            break;
        DWORD wait = MsgWaitForMultipleObjects(1, &doneEvent, FALSE, static_cast<DWORD>(deadline - now), QS_ALLINPUT);
        if (wait != WAIT_OBJECT_0 + 1) // done, timeout or error
            break;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }
    DestroyWindow(popup);
    return 0;
}
