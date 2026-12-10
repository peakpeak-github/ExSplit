#pragma once
static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
static LRESULT CALLBACK AddressProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR refData);
static bool CreatePane(HWND parent, int index, const string &path);
static void DestroyPanes();
static void LayoutPanes(HWND hwnd);
static bool HandleKeyboard(MSG &msg);
static bool NavigateTo(int index, const string &path);
static void TransferSelection(int sourceIndex, bool move);
static void FocusView(int index);
static int PaneFromWindow(HWND hwnd);
static HWND GetTopChild(HWND hwnd);
static void LoadSettings();
static void SaveSettings();
static string GetSettingsPath();
static void CreateUiFont();
static int Scale(int value);
static wstring ToWide(const string &text);
static string ToAnsi(const wchar_t *text);