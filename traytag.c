/* TrayTag — tiny Windows XP system-tray watermark app.
 * Shows a turtle tray icon (tooltip "@jak_wolb") + a Last.fm-style tray
 * icon, a balloon on start, and a small draggable always-on-top tag
 * window ("@jak_wolb" + turtle) in the corner.
 *
 * XP compatibility notes:
 *  - NOTIFYICONDATA must be the V2 (488-byte) size, or XP adds the icon
 *    but renders it blank/transparent.
 *  - Icons are created at RUNTIME from raw BGRA pixel arrays via
 *    CreateIconIndirect (32bpp color DIB + 1bpp zero AND mask). This
 *    bypasses all .ico file-format pitfalls (PNG-compressed entries etc.)
 *    and is the most reliable way to get a visible icon on XP.
 *  - The window icon is set explicitly with WM_SETICON (small + big).
 *
 * Compile (MinGW i686):
 *   i686-w64-mingw32-windres traytag.rc -O coff -o traytag.res
 *   i686-w64-mingw32-gcc -mwindows -O2 -o tray-tag.exe traytag.c traytag.res -luser32 -lshell32 -lgdi32
 */
#define _WIN32_WINNT 0x0501
#define WINVER 0x0501
#ifndef NOTIFYICONDATA_V2_SIZE
#define NOTIFYICONDATA_V2_SIZE 488
#endif
#include <windows.h>
#include <shellapi.h>
#include <string.h>
#include "icons.h"

#define IDI_TURTLE 1
#define WM_TRAYICON (WM_APP + 1)
#define WM_TRAYICON_LF (WM_APP + 2)
#define IDM_SHOW 1001
#define IDM_HIDE 1002
#define IDM_EXIT 1003

static const char *TAG = "@jak_wolb";
static const char *APP_NAME = "Instagram";
static HWND g_main, g_tag;
static NOTIFYICONDATA g_nid, g_nid_lf;
static HICON g_hTurtle16, g_hTurtle32, g_hLf16;

/* ---------- runtime icon creation (XP-safe) ---------- */
static HICON MakeIcon(const unsigned char *bgra, int w, int h)
{
    HDC hdc = GetDC(NULL);
    HICON hic = NULL;
    HBITMAP hbmpColor = NULL, hbmpMask = NULL;
    BITMAPINFO bi;
    void *bits = NULL;

    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    hbmpColor = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (hbmpColor && bits) {
        memcpy(bits, bgra, (size_t)w * h * 4);

        ZeroMemory(&bi, sizeof(bi));
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 1;
        hbmpMask = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
        if (hbmpMask && bits) {
            memset(bits, 0, (size_t)((w + 7) / 8) * h);
            ICONINFO ii;
            ii.fIcon = TRUE;
            ii.xHotspot = 0;
            ii.yHotspot = 0;
            ii.hbmMask = hbmpMask;
            ii.hbmColor = hbmpColor;
            hic = CreateIconIndirect(&ii);
        }
        if (hbmpMask) DeleteObject(hbmpMask);
    }
    if (hbmpColor) DeleteObject(hbmpColor);
    ReleaseDC(NULL, hdc);
    return hic;
}

/* ---------- tag window ---------- */
static LRESULT CALLBACK TagProc(HWND hw, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_NCHITTEST:
        return HTCAPTION;               /* drag anywhere */
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hw, &ps);
        RECT r; GetClientRect(hw, &r);
        HBRUSH bg = CreateSolidBrush(RGB(236, 233, 216));
        FillRect(dc, &r, bg); DeleteObject(bg);
        DrawEdge(dc, &r, EDGE_RAISED, BF_RECT);
        if (g_hTurtle16)
            DrawIconEx(dc, 3, 3, g_hTurtle16, 16, 16, 0, NULL, DI_NORMAL);
        HFONT f = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        HFONT of = (HFONT)SelectObject(dc, f);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(0, 0, 0));
        RECT tr = { 24, 2, r.right - 4, r.bottom - 2 };
        DrawText(dc, TAG, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, of);
        EndPaint(hw, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    }
    return DefWindowProc(hw, msg, wp, lp);
}

static void ShowTag(int show)
{
    if (!g_tag) return;
    ShowWindow(g_tag, show ? SW_SHOWNOACTIVATE : SW_HIDE);
}

static void CreateTagWindow(HINSTANCE hi)
{
    WNDCLASS wc = {0};
    wc.lpfnWndProc = TagProc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "TrayTagTag";
    RegisterClass(&wc);

    g_tag = CreateWindowEx(WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
                           "TrayTagTag", TAG, WS_POPUP,
                           0, 0, 132, 24, NULL, NULL, hi, NULL);

    RECT wa; SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0);
    RECT r; GetWindowRect(g_tag, &r);
    int w = r.right - r.left, h = r.bottom - r.top;
    SetWindowPos(g_tag, HWND_TOPMOST, wa.right - w - 8, wa.bottom - h - 8,
                 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
}

/* ---------- main hidden-ish window ---------- */
static void ShowMenu(HWND hw)
{
    HMENU m = CreatePopupMenu();
    AppendMenu(m, MF_STRING, IDM_SHOW, "Show tag window");
    AppendMenu(m, MF_STRING, IDM_HIDE, "Hide tag window");
    AppendMenu(m, MF_SEPARATOR, 0, NULL);
    AppendMenu(m, MF_STRING, IDM_EXIT, "Exit");
    POINT p; GetCursorPos(&p);
    SetForegroundWindow(hw);
    TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_LEFTALIGN, p.x, p.y, 0, hw, NULL);
    DestroyMenu(m);
}

static LRESULT CALLBACK MainProc(HWND hw, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hw, &ps);
        RECT r; GetClientRect(hw, &r);
        HBRUSH bg = CreateSolidBrush(RGB(236, 233, 216));
        FillRect(dc, &r, bg); DeleteObject(bg);
        if (g_hTurtle32)
            DrawIconEx(dc, 10, 10, g_hTurtle32, 32, 32, 0, NULL, DI_NORMAL);
        HFONT f = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        HFONT of = (HFONT)SelectObject(dc, f);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(0, 0, 0));
        /* center text vertically on the turtle (turtle center y = 26) */
        RECT tr = { 50, 0, r.right - 6, r.bottom - 2 };
        DrawText(dc, TAG, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, of);
        EndPaint(hw, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_TRAYICON:
        if (LOWORD(lp) == WM_RBUTTONUP)
            ShowMenu(hw);
        else if (LOWORD(lp) == WM_LBUTTONDBLCLK)
            ShowTag(IsWindowVisible(g_tag) ? 0 : 1);
        return 0;
    case WM_TRAYICON_LF:
        if (LOWORD(lp) == WM_RBUTTONUP)
            ShowMenu(hw);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDM_SHOW: ShowTag(1); break;
        case IDM_HIDE: ShowTag(0); break;
        case IDM_EXIT:
            Shell_NotifyIcon(NIM_DELETE, &g_nid);
            Shell_NotifyIcon(NIM_DELETE, &g_nid_lf);
            DestroyWindow(hw);
            break;
        }
        return 0;
    case WM_DESTROY:
        Shell_NotifyIcon(NIM_DELETE, &g_nid);
        Shell_NotifyIcon(NIM_DELETE, &g_nid_lf);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hw, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    WNDCLASS wc = {0};
    wc.lpfnWndProc = MainProc;
    wc.hInstance = hi;
    wc.hIcon = LoadIcon(hi, MAKEINTRESOURCE(IDI_TURTLE));
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "TrayTagMain";
    RegisterClass(&wc);

    /* runtime icons from raw pixels — guaranteed valid on XP */
    g_hTurtle16 = MakeIcon(turtle_16, 16, 16);
    g_hTurtle32 = MakeIcon(turtle_32, 32, 32);
    g_hLf16 = MakeIcon(lastfm_16, 16, 16);
    if (!g_hTurtle16) g_hTurtle16 = LoadIcon(hi, MAKEINTRESOURCE(IDI_TURTLE));
    if (!g_hTurtle32) g_hTurtle32 = g_hTurtle16;

    /* main app window — visible, compact, with caption + taskbar button */
    g_main = CreateWindowEx(0, "TrayTagMain", TAG,
                            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                            CW_USEDEFAULT, CW_USEDEFAULT, 170, 82,
                            NULL, NULL, hi, NULL);
    /* force the taskbar/title icon to the turtle, explicitly */
    SendMessage(g_main, WM_SETICON, ICON_SMALL, (LPARAM)g_hTurtle16);
    SendMessage(g_main, WM_SETICON, ICON_BIG, (LPARAM)g_hTurtle32);
    ShowWindow(g_main, SW_SHOW);
    UpdateWindow(g_main);

    CreateTagWindow(hi);

    /* tray icon — turtle */
    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize = NOTIFYICONDATA_V2_SIZE;
    g_nid.hWnd = g_main;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_INFO;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = g_hTurtle16;
    lstrcpyn(g_nid.szTip, APP_NAME, sizeof(g_nid.szTip) / sizeof(g_nid.szTip[0]));
    lstrcpyn(g_nid.szInfo, TAG, sizeof(g_nid.szInfo) / sizeof(g_nid.szInfo[0]));
    lstrcpyn(g_nid.szInfoTitle, APP_NAME, sizeof(g_nid.szInfoTitle) / sizeof(g_nid.szInfoTitle[0]));
    g_nid.dwInfoFlags = NIIF_INFO;
    Shell_NotifyIcon(NIM_ADD, &g_nid);

    /* tray icon — Last.fm */
    ZeroMemory(&g_nid_lf, sizeof(g_nid_lf));
    g_nid_lf.cbSize = NOTIFYICONDATA_V2_SIZE;
    g_nid_lf.hWnd = g_main;
    g_nid_lf.uID = 2;
    g_nid_lf.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid_lf.uCallbackMessage = WM_TRAYICON_LF;
    g_nid_lf.hIcon = g_hLf16 ? g_hLf16 : g_hTurtle16;
    lstrcpyn(g_nid_lf.szTip, "Last.fm", sizeof(g_nid_lf.szTip) / sizeof(g_nid_lf.szTip[0]));
    Shell_NotifyIcon(NIM_ADD, &g_nid_lf);

    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return 0;
}
