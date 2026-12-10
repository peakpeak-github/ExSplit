#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <commctrl.h>
#include <string>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

using namespace std;
#include "exsplit.h"

static const int PANE_COUNT = 2;
static const int SPLITTER_WIDTH = 6;   // 96-dpi units
static const int ADDRESS_HEIGHT = 26;  // 96-dpi units
static const char *DEFAULT_PATH = "C:\\";

class BrowserEvents : public IExplorerBrowserEvents
{
public:
    explicit BrowserEvents(int index) : m_index(index) {}
    IFACEMETHODIMP QueryInterface(REFIID riid, void **ppv);
    IFACEMETHODIMP_(ULONG) AddRef() { return 1; }
    IFACEMETHODIMP_(ULONG) Release() { return 1; }
    IFACEMETHODIMP OnNavigationPending(PCIDLIST_ABSOLUTE) { return S_OK; }
    IFACEMETHODIMP OnViewCreated(IShellView *) { return S_OK; }
    IFACEMETHODIMP OnNavigationComplete(PCIDLIST_ABSOLUTE pidlFolder);
    IFACEMETHODIMP OnNavigationFailed(PCIDLIST_ABSOLUTE) { return S_OK; }
private:
    int m_index;
};
struct Pane
{
    HWND address;
    IExplorerBrowser *browser;
    BrowserEvents *events;
    DWORD adviseCookie;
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

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int showCmd)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // OLE (not just COM) is required for drag and drop
    if (FAILED(OleInitialize(nullptr)))
        return 1;
    INITCOMMONCONTROLSEX icc = {};
    icc.dwSize = static_cast<DWORD>(sizeof(icc));
    icc.dwICC = ICC_STANDARD_CLASSES;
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
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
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
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}
// Enter in the address bar navigates the pane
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

    pane.address = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        0, 0, 0, 0, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(100 + index)), GetModuleHandleA(nullptr), nullptr);
    SendMessageA(pane.address, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
    SetWindowSubclass(pane.address, AddressProc, static_cast<UINT_PTR>(index), 0);

    if (FAILED(CoCreateInstance(CLSID_ExplorerBrowser, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pane.browser))))
        return false;
    RECT rc = {};
    FOLDERSETTINGS fs = {};
    fs.ViewMode = FVM_DETAILS;
    fs.fFlags = 0;
    if (FAILED(pane.browser->Initialize(parent, &rc, &fs)))
    {
        pane.browser->Release();
        pane.browser = nullptr;
        return false;
    }
    // Show the navigation pane (folder tree) like the classic Explorer
    pane.browser->SetOptions(static_cast<EXPLORER_BROWSER_OPTIONS>(EBO_SHOWFRAMES | EBO_NOBORDER));
    pane.events = new BrowserEvents(index);
    pane.browser->Advise(pane.events, &pane.adviseCookie);

    // Saved path may no longer exist (e.g. removed USB drive)
    if (!NavigateTo(index, path))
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
    int leftWidth = static_cast<int>(static_cast<double>(width - splitter) * g_splitRatio);

    int x[PANE_COUNT] = { 0, leftWidth + splitter };
    int w[PANE_COUNT] = { leftWidth, width - splitter - leftWidth };
    SetRect(&g_splitterRect, leftWidth, 0, leftWidth + splitter, height);

    for (int i = 0; i < PANE_COUNT; i++)
    {
        MoveWindow(g_panes[i].address, x[i], 0, w[i], addressHeight, TRUE);
        if (g_panes[i].browser != nullptr)
        {
            RECT browserRect = {};
            SetRect(&browserRect, x[i], addressHeight, x[i] + w[i], height);
            g_panes[i].browser->SetRect(nullptr, browserRect);
        }
    }
    InvalidateRect(hwnd, &g_splitterRect, TRUE);
}
// Routes keyboard input to the pane that has focus; returns true if consumed
static bool HandleKeyboard(MSG &msg)
{
    if (msg.message < WM_KEYFIRST || msg.message > WM_KEYLAST)
    {
        return false;
    }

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
// Copies or moves the selected items to the folder shown in the other pane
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
// Returns the pane index that owns hwnd, or -1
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
// Walks up to the ancestor that is a direct child of the main window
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
// Exsplit.ini next to the executable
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
static void CreateUiFont()
{
    if (g_font != nullptr)
        DeleteObject(g_font);
    NONCLIENTMETRICSW ncm = {};
    ncm.cbSize = static_cast<UINT>(sizeof(ncm));
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, ncm.cbSize, &ncm, 0, g_dpi);
    g_font = CreateFontIndirectW(&ncm.lfMessageFont);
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
    *ppv = nullptr;
    return E_NOINTERFACE;
}
// Keeps the address bar in sync and remembers the folder for next start
IFACEMETHODIMP BrowserEvents::OnNavigationComplete(PCIDLIST_ABSOLUTE pidlFolder)
{
    PWSTR name = nullptr;
    if (SUCCEEDED(SHGetNameFromIDList(pidlFolder, SIGDN_DESKTOPABSOLUTEEDITING, &name)))
    {
        SetWindowTextA(g_panes[m_index].address, ToAnsi(name).c_str());
        CoTaskMemFree(name);
    }

    // Parsing name also works for virtual folders like "This PC"
    PWSTR parsingName = nullptr;
    if (SUCCEEDED(SHGetNameFromIDList(pidlFolder, SIGDN_DESKTOPABSOLUTEPARSING, &parsingName)))
    {
        g_currentPaths[m_index] = ToAnsi(parsingName);
        CoTaskMemFree(parsingName);
    }
    return S_OK;
}
