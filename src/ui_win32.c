#ifdef _WIN32

#include <windows.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "prefs.h"
#include "service.h"
#include "steam.h"
#include "unlock.h"

#define ID_TITLE   100
#define ID_SUB     101
#define ID_EDIT    102
#define ID_BROWSE  103
#define ID_UNLOCK  104
#define ID_RESTORE 105
#define ID_STATUS  106
#define ID_THEME   107

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

typedef struct {
    COLORREF bg;
    COLORREF panel;
    COLORREF pressed;
    COLORREF border;
    COLORREF focus;
    COLORREF text;
    COLORREF dim;
    COLORREF disabled;
} theme_colors;

static const theme_colors THEME_DARK = {
    .bg       = RGB(24, 24, 24),
    .panel    = RGB(36, 36, 36),
    .pressed  = RGB(58, 58, 58),
    .border   = RGB(74, 74, 74),
    .focus    = RGB(255, 255, 255),
    .text     = RGB(245, 245, 245),
    .dim      = RGB(165, 165, 165),
    .disabled = RGB(115, 115, 115),
};

static const theme_colors THEME_LIGHT = {
    .bg       = RGB(243, 243, 243),
    .panel    = RGB(255, 255, 255),
    .pressed  = RGB(224, 224, 224),
    .border   = RGB(190, 190, 190),
    .focus    = RGB(0, 0, 0),
    .text     = RGB(20, 20, 20),
    .dim      = RGB(95, 95, 95),
    .disabled = RGB(145, 145, 145),
};

static HWND g_hwnd, g_title, g_sub, g_edit, g_browse, g_unlock, g_restore, g_status, g_theme_btn;
static HBRUSH g_br_bg, g_br_panel, g_br_pressed;
static HPEN g_pen_border, g_pen_focus;
static HFONT g_font, g_font_title;
static WNDPROC g_orig_edit_proc;
static int g_dpi = 96;
static int g_light = 0;
static const theme_colors *g_tc = &THEME_DARK;

static char g_pending[4096];
static char g_last_dir[4096];

static int dpi_px(int px) {
    return MulDiv(px, g_dpi, 96);
}

static int system_prefers_light(void) {
    HKEY key = NULL;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0, KEY_READ, &key) != ERROR_SUCCESS) {
        return 0;
    }
    DWORD val = 0, sz = sizeof(val), type = 0;
    LONG rc = RegQueryValueExW(key, L"AppsUseLightTheme", NULL, &type, (LPBYTE)&val, &sz);
    RegCloseKey(key);
    return (rc == ERROR_SUCCESS && type == REG_DWORD && val != 0);
}

static void free_theme_gdi(void) {
    if (g_br_bg)      { DeleteObject(g_br_bg);      g_br_bg = NULL; }
    if (g_br_panel)   { DeleteObject(g_br_panel);   g_br_panel = NULL; }
    if (g_br_pressed) { DeleteObject(g_br_pressed); g_br_pressed = NULL; }
    if (g_pen_border) { DeleteObject(g_pen_border); g_pen_border = NULL; }
    if (g_pen_focus)  { DeleteObject(g_pen_focus);  g_pen_focus = NULL; }
}

static void apply_theme(HWND hwnd, int light, int save_pref) {
    g_light = light ? 1 : 0;
    g_tc = g_light ? &THEME_LIGHT : &THEME_DARK;

    free_theme_gdi();
    g_br_bg      = CreateSolidBrush(g_tc->bg);
    g_br_panel   = CreateSolidBrush(g_tc->panel);
    g_br_pressed = CreateSolidBrush(g_tc->pressed);
    g_pen_border = CreatePen(PS_SOLID, 1, g_tc->border);
    g_pen_focus  = CreatePen(PS_SOLID, 1, g_tc->focus);

    if (hwnd) {
        BOOL dark_title = g_light ? FALSE : TRUE;
        DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE,
                              &dark_title, sizeof(dark_title));
    }
    if (g_theme_btn) {
        SetWindowTextW(g_theme_btn, g_light ? L"Theme: Light" : L"Theme: Dark");
    }
    if (save_pref) sm_prefs_save_theme(g_light);
    if (hwnd) {
        RedrawWindow(hwnd, NULL, NULL,
                     RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
    }
}

static void utf8_to_wide_buf(const char *src, wchar_t *dst, int cap) {
    if (cap <= 0) return;
    if (!src || src[0] == '\0') { dst[0] = L'\0'; return; }
    int n = MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, cap);
    if (n <= 0) dst[0] = L'\0';
}

static void wide_to_utf8_buf(const wchar_t *src, char *dst, int cap) {
    if (cap <= 0) return;
    if (!src || src[0] == L'\0') { dst[0] = '\0'; return; }
    int n = WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, cap, NULL, NULL);
    if (n <= 0) dst[0] = '\0';
}

static void set_status(const char *msg) {
    wchar_t w[1024];
    utf8_to_wide_buf(msg, w, 1024);
    SetWindowTextW(g_status, w);
}

static void trim_inplace(char *s) {
    size_t start = 0;
    while (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n') start++;
    if (start > 0) memmove(s, s + start, strlen(s + start) + 1);
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
}

static void save_dir_of(const char *path) {
    size_t len = strlen(path);
    while (len > 0 && path[len - 1] != '\\' && path[len - 1] != '/') len--;
    if (len > 0) {
        size_t copy = len < sizeof(g_last_dir) - 1 ? len : sizeof(g_last_dir) - 1;
        memcpy(g_last_dir, path, copy);
        g_last_dir[copy] = '\0';
        sm_prefs_save_last_dir(g_last_dir);
    }
}

static void apply_result(const char *path, const sm_result *r,
                         const char *prefix, const char *suffix) {
    snprintf(g_pending, sizeof(g_pending), "%s", path);
    wchar_t wpath[4096];
    utf8_to_wide_buf(path, wpath, 4096);
    SetWindowTextW(g_edit, wpath);
    EnableWindow(g_restore, r->has_backup ? TRUE : FALSE);

    size_t have = (r->added <= r->total) ? (r->total - r->added) : 0;
    char core[256];
    if (r->added == 0) {
        EnableWindow(g_unlock, FALSE);
        snprintf(core, sizeof(core), "User %s: Already unlocked (%zu/%zu).",
                 r->steam_id, have, r->total);
    } else {
        EnableWindow(g_unlock, TRUE);
        snprintf(core, sizeof(core), "User %s: %zu/%zu — %zu to add.",
                 r->steam_id, have, r->total, r->added);
    }

    char msg[640];
    snprintf(msg, sizeof(msg), "%s%s%s",
             prefix ? prefix : "", core, suffix ? suffix : "");
    set_status(msg);
    InvalidateRect(g_unlock, NULL, TRUE);
    InvalidateRect(g_restore, NULL, TRUE);
}

static void inspect_path(const char *raw_path, const char *suffix) {
    char path[4096];
    snprintf(path, sizeof(path), "%s", raw_path ? raw_path : "");
    trim_inplace(path);

    if (path[0] == '\0') {
        g_pending[0] = '\0';
        EnableWindow(g_unlock, FALSE);
        EnableWindow(g_restore, FALSE);
        set_status("Select your unlock file.");
        return;
    }

    sm_result r;
    sm_err err = sm_service_inspect(path, &r);
    if (err != SM_OK) {
        g_pending[0] = '\0';
        EnableWindow(g_unlock, FALSE);
        EnableWindow(g_restore, FALSE);
        char msg[512];
        snprintf(msg, sizeof(msg), "Error: %s: %s", sm_err_str(err), path);
        set_status(msg);
        return;
    }
    apply_result(path, &r, NULL, suffix);
}

static void do_browse(void) {
    wchar_t file[4096] = {0};
    wchar_t init_dir[4096] = {0};

    if (g_last_dir[0] != '\0') {
        utf8_to_wide_buf(g_last_dir, init_dir, 4096);
    } else {
        char *def = sm_steam_default_dir();
        if (def) {
            utf8_to_wide_buf(def, init_dir, 4096);
            free(def);
        }
    }

    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = L"All files\0*.*\0\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = 4096;
    ofn.lpstrInitialDir = init_dir[0] ? init_dir : NULL;
    ofn.lpstrTitle = L"Select your unlock file";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    if (GetOpenFileNameW(&ofn)) {
        char utf8[4096];
        wide_to_utf8_buf(file, utf8, sizeof(utf8));
        save_dir_of(utf8);
        inspect_path(utf8, NULL);
    }
}

static void do_unlock(void) {
    if (g_pending[0] == '\0') return;
    EnableWindow(g_unlock, FALSE);
    InvalidateRect(g_unlock, NULL, TRUE);
    set_status("Working…");

    sm_result r;
    sm_err err = sm_service_unlock(g_pending, &r);
    if (err != SM_OK) {
        char msg[256];
        snprintf(msg, sizeof(msg), "Error: %s", sm_err_str(err));
        set_status(msg);
        if (sm_service_inspect(g_pending, &r) == SM_OK && r.added > 0) {
            EnableWindow(g_unlock, TRUE);
            InvalidateRect(g_unlock, NULL, TRUE);
        }
        EnableWindow(g_restore, sm_service_has_backup(g_pending) ? TRUE : FALSE);
        InvalidateRect(g_restore, NULL, TRUE);
        return;
    }
    r.added = 0;
    apply_result(g_pending, &r, NULL, NULL);
}

static void do_restore(void) {
    if (g_pending[0] == '\0') return;
    sm_result r;
    sm_err err = sm_service_restore(g_pending, &r);
    if (err != SM_OK) {
        char msg[256];
        snprintf(msg, sizeof(msg), "Error: %s", sm_err_str(err));
        set_status(msg);
        EnableWindow(g_restore, sm_service_has_backup(g_pending) ? TRUE : FALSE);
        InvalidateRect(g_restore, NULL, TRUE);
        return;
    }
    apply_result(g_pending, &r, "Restored from unlock.bak. ", NULL);
}

static void layout_controls(int w, int h) {
    if (!g_title || !g_theme_btn) return;
    int pad = dpi_px(20);
    int gap = dpi_px(8);
    int max_card_w = dpi_px(480);
    int card_w = w - pad * 2;
    if (card_w > max_card_w) card_w = max_card_w;
    if (card_w < dpi_px(300)) card_w = dpi_px(300);

    int title_h  = dpi_px(28);
    int sub_h    = dpi_px(18);
    int row_h    = dpi_px(30);
    int browse_w = dpi_px(86);
    int status_h = dpi_px(60);
    int theme_w  = dpi_px(100);
    int theme_h  = dpi_px(26);

    int card_h = title_h + dpi_px(2) + sub_h + dpi_px(14)
               + row_h + dpi_px(10)
               + (row_h + dpi_px(2)) + dpi_px(12)
               + status_h + dpi_px(8)
               + theme_h;

    int x0 = (w - card_w) / 2;
    int y  = (h - card_h) / 2;
    if (x0 < pad) x0 = pad;
    if (y < pad) y = pad;

    MoveWindow(g_title, x0, y, card_w, title_h, TRUE);
    y += title_h + dpi_px(2);
    MoveWindow(g_sub, x0, y, card_w, sub_h, TRUE);
    y += sub_h + dpi_px(14);

    MoveWindow(g_edit, x0, y, card_w - browse_w - gap, row_h, TRUE);
    MoveWindow(g_browse, x0 + card_w - browse_w, y, browse_w, row_h, TRUE);
    y += row_h + dpi_px(10);

    int half = (card_w - gap) / 2;
    MoveWindow(g_unlock, x0, y, half, row_h + dpi_px(2), TRUE);
    MoveWindow(g_restore, x0 + half + gap, y, card_w - half - gap, row_h + dpi_px(2), TRUE);
    y += row_h + dpi_px(2) + dpi_px(12);

    MoveWindow(g_status, x0, y, card_w, status_h, TRUE);
    y += status_h + dpi_px(8);

    MoveWindow(g_theme_btn, x0 + card_w - theme_w, y, theme_w, theme_h, TRUE);
}

static LRESULT CALLBACK edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_GETDLGCODE) {
        LRESULT code = CallWindowProcW(g_orig_edit_proc, hwnd, msg, wp, lp);
        if (lp) {
            MSG *m = (MSG *)lp;
            if (m->message == WM_KEYDOWN && m->wParam == VK_RETURN) {
                code |= DLGC_WANTALLKEYS;
            }
        }
        return code;
    }
    if (msg == WM_KEYDOWN && wp == VK_RETURN) {
        wchar_t w[4096] = {0};
        GetWindowTextW(hwnd, w, 4096);
        char utf8[4096];
        wide_to_utf8_buf(w, utf8, sizeof(utf8));
        inspect_path(utf8, NULL);
        return 0;
    }
    if (msg == WM_CHAR && wp == L'\r') return 0;
    return CallWindowProcW(g_orig_edit_proc, hwnd, msg, wp, lp);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_hwnd = hwnd;
        HDC hdc = GetDC(hwnd);
        if (hdc) {
            g_dpi = GetDeviceCaps(hdc, LOGPIXELSY);
            ReleaseDC(hwnd, hdc);
        }

        NONCLIENTMETRICSW ncm;
        ZeroMemory(&ncm, sizeof(ncm));
        ncm.cbSize = sizeof(ncm);
        if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
            g_font = CreateFontIndirectW(&ncm.lfMessageFont);
            LOGFONTW lf = ncm.lfMessageFont;
            lf.lfHeight = MulDiv(lf.lfHeight, 145, 100);
            lf.lfWeight = FW_BOLD;
            g_font_title = CreateFontIndirectW(&lf);
        } else {
            g_font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            g_font_title = g_font;
        }

        g_title = CreateWindowW(L"STATIC", L"SM Unlocker",
            WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 0, 0, hwnd, (HMENU)ID_TITLE, NULL, NULL);
        wchar_t sub_w[96];
        _snwprintf(sub_w, 96, L"Unlock all %u Scrap Mechanic outfits", SM_OUTFIT_COUNT);
        g_sub = CreateWindowW(L"STATIC", sub_w,
            WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 0, 0, hwnd, (HMENU)ID_SUB, NULL, NULL);
        g_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 0, 0, hwnd, (HMENU)ID_EDIT, NULL, NULL);
        g_browse = CreateWindowW(L"BUTTON", L"Browse…",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, hwnd, (HMENU)ID_BROWSE, NULL, NULL);
        wchar_t ulabel[64];
        _snwprintf(ulabel, 64, L"Unlock all (%u)", SM_OUTFIT_COUNT);
        g_unlock = CreateWindowW(L"BUTTON", ulabel,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, hwnd, (HMENU)ID_UNLOCK, NULL, NULL);
        g_restore = CreateWindowW(L"BUTTON", L"Restore .bak",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, hwnd, (HMENU)ID_RESTORE, NULL, NULL);
        g_status = CreateWindowW(L"STATIC", L"Select your unlock file.",
            WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 0, 0, hwnd, (HMENU)ID_STATUS, NULL, NULL);
        g_theme_btn = CreateWindowW(L"BUTTON", L"Theme: Dark",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, hwnd, (HMENU)ID_THEME, NULL, NULL);

        SendMessageW(g_title, WM_SETFONT, (WPARAM)g_font_title, TRUE);
        SendMessageW(g_sub, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_edit, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_browse, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_unlock, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_restore, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_status, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_theme_btn, WM_SETFONT, (WPARAM)g_font, TRUE);

        g_orig_edit_proc = (WNDPROC)SetWindowLongPtrW(g_edit, GWLP_WNDPROC, (LONG_PTR)edit_subclass_proc);

        EnableWindow(g_unlock, FALSE);
        EnableWindow(g_restore, FALSE);

        apply_theme(hwnd, g_light, 0);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mmi = (MINMAXINFO *)lp;
        mmi->ptMinTrackSize.x = dpi_px(380);
        mmi->ptMinTrackSize.y = dpi_px(330);
        return 0;
    }
    case WM_SIZE:
        layout_controls(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_ERASEBKGND: {
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect((HDC)wp, &rc, g_br_bg);
        return 1;
    }
    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wp;
        SetTextColor(hdc, g_tc->text);
        SetBkColor(hdc, g_tc->panel);
        return (LRESULT)g_br_panel;
    }
    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wp;
        HWND ctrl = (HWND)lp;
        SetTextColor(hdc, (ctrl == g_sub) ? g_tc->dim : g_tc->text);
        SetBkColor(hdc, g_tc->bg);
        return (LRESULT)g_br_bg;
    }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *dis = (DRAWITEMSTRUCT *)lp;
        if (dis->CtlType != ODT_BUTTON) break;
        BOOL disabled = (dis->itemState & ODS_DISABLED) != 0;
        BOOL pressed = (dis->itemState & ODS_SELECTED) != 0;
        BOOL focused = (dis->itemState & ODS_FOCUS) != 0;
        FillRect(dis->hDC, &dis->rcItem, pressed ? g_br_pressed : g_br_panel);
        HGDIOBJ old_pen = SelectObject(dis->hDC, (focused && !disabled) ? g_pen_focus : g_pen_border);
        HGDIOBJ old_brush = SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
        Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
        SelectObject(dis->hDC, old_pen);
        SelectObject(dis->hDC, old_brush);
        wchar_t text[128] = {0};
        GetWindowTextW(dis->hwndItem, text, 128);
        SetBkMode(dis->hDC, TRANSPARENT);
        SetTextColor(dis->hDC, disabled ? g_tc->disabled : g_tc->text);
        HGDIOBJ old_font = SelectObject(dis->hDC, g_font);
        DrawTextW(dis->hDC, text, -1, &dis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dis->hDC, old_font);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_BROWSE:  do_browse();                    return 0;
        case ID_UNLOCK:  do_unlock();                    return 0;
        case ID_RESTORE: do_restore();                   return 0;
        case ID_THEME:   apply_theme(hwnd, !g_light, 1); return 0;
        }
        break;
    case WM_DESTROY:
        free_theme_gdi();
        if (g_font_title && g_font_title != g_font) DeleteObject(g_font_title);
        if (g_font && g_font != (HFONT)GetStockObject(DEFAULT_GUI_FONT)) DeleteObject(g_font);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static size_t pick_newest_file(const sm_path_list *hits) {
    size_t best = 0;
    int64_t best_mt = sm_service_mtime_ns(hits->items[0]);
    for (size_t i = 1; i < hits->count; i++) {
        int64_t mt = sm_service_mtime_ns(hits->items[i]);
        if (mt > best_mt) { best_mt = mt; best = i; }
    }
    return best;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR cmdLine, int show) {
    (void)hPrev; (void)cmdLine;
    SetProcessDPIAware();
    sm_prefs_load_last_dir(g_last_dir, sizeof(g_last_dir));

    int saved_theme = sm_prefs_load_theme();
    g_light = (saved_theme >= 0) ? saved_theme : system_prefers_light();
    g_tc = g_light ? &THEME_LIGHT : &THEME_DARK;

    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"SMUnlockerClass";
    RegisterClassW(&wc);

    HDC screen_dc = GetDC(NULL);
    int init_dpi = screen_dc ? GetDeviceCaps(screen_dc, LOGPIXELSY) : 96;
    if (screen_dc) ReleaseDC(NULL, screen_dc);
    RECT wr = { 0, 0, MulDiv(540, init_dpi, 96), MulDiv(290, init_dpi, 96) };
    AdjustWindowRectEx(&wr, WS_OVERLAPPEDWINDOW, FALSE, 0);

    HWND hwnd = CreateWindowW(wc.lpszClassName, L"SM Unlocker",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
        wr.right - wr.left, wr.bottom - wr.top,
        NULL, NULL, hInst, NULL);
    if (!hwnd) return 1;

    sm_path_list hits = sm_steam_find_unlock_files();
    if (hits.count == 1) {
        inspect_path(hits.items[0], NULL);
    } else if (hits.count > 1) {
        size_t best = pick_newest_file(&hits);
        char suffix[128];
        snprintf(suffix, sizeof(suffix),
                 " Found %zu unlock files — showing most recent, Browse to change.",
                 hits.count);
        inspect_path(hits.items[best], suffix);
    }
    sm_path_list_free(&hits);

    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return (int)msg.wParam;
}
#endif
