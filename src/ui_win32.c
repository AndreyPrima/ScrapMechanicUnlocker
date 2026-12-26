#ifdef _WIN32

#include <windows.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <objbase.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fs_util.h"
#include "prefs.h"
#include "service.h"
#include "steam.h"
#include "unlock.h"
#include "view_win32.h"

#define ID_TITLE   100
#define ID_SUB     101
#define ID_EDIT    102
#define ID_BROWSE  103
#define ID_UNLOCK  104
#define ID_RESTORE 105
#define ID_STATUS  106
#define ID_THEME   107
#define ID_DATA    108
#define ID_GAME    109
#define ID_VIEW    110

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
static HWND g_data, g_game_btn, g_view_btn, g_viewer;
static HBRUSH g_br_bg, g_br_panel, g_br_pressed;
static HPEN g_pen_border, g_pen_focus;
static HFONT g_font, g_font_title;
static WNDPROC g_orig_edit_proc;
static int g_dpi = 96;
static int g_light = 0;
static const theme_colors *g_tc = &THEME_DARK;

static sm_outfit_set g_outfits;
static char g_pending[4096];
static char g_last_dir[4096];
static char g_game_dir[4096];
static char g_data_detail[256];

static int dpi_px(int px) {
    return MulDiv(px, g_dpi, 96);
}

static void enable_dpi_awareness(void) {
    typedef BOOL (WINAPI *set_ctx_fn)(HANDLE);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        FARPROC raw = GetProcAddress(user32, "SetProcessDpiAwarenessContext");
        if (raw) {
            set_ctx_fn fn = (set_ctx_fn)(void (*)(void))raw;
            if (fn((HANDLE)(INT_PTR)-4)) return; /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */
        }
    }
    SetProcessDPIAware();
}

static int system_prefers_light(void) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0, KEY_READ, &key) != ERROR_SUCCESS) {
        return 0;
    }
    DWORD val = 0, sz = sizeof(val), type = 0;
    LONG rc = RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, &type, (LPBYTE)&val, &sz);
    RegCloseKey(key);
    return (rc == ERROR_SUCCESS && type == REG_DWORD && val != 0);
}

static void free_theme_gdi(void) {
    if (g_br_bg)      { DeleteObject(g_br_bg);      g_br_bg = nullptr; }
    if (g_br_panel)   { DeleteObject(g_br_panel);   g_br_panel = nullptr; }
    if (g_br_pressed) { DeleteObject(g_br_pressed); g_br_pressed = nullptr; }
    if (g_pen_border) { DeleteObject(g_pen_border); g_pen_border = nullptr; }
    if (g_pen_focus)  { DeleteObject(g_pen_focus);  g_pen_focus = nullptr; }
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
    if (g_viewer && IsWindow(g_viewer)) {
        sm_view_win32_set_theme(g_viewer, g_light);
    }
    if (save_pref) sm_prefs_save_theme(g_light);
    if (hwnd) {
        RedrawWindow(hwnd, nullptr, nullptr,
                     RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
    }
}

static void set_text_utf8(HWND hwnd, const char *msg) {
    if (!hwnd) return;
    wchar_t *w = sm_utf8_to_wide(msg ? msg : "");
    if (!w) return;
    SetWindowTextW(hwnd, w);
    free(w);
}

static void set_status(const char *msg) {
    set_text_utf8(g_status, msg);
}

static void update_count_labels(void) {
    size_t count = sm_outfits_count(&g_outfits);
    char sub[128];
    snprintf(sub, sizeof(sub), "Unlock all %zu Scrap Mechanic customization items", count);
    set_text_utf8(g_sub, sub);

    char label[64];
    snprintf(label, sizeof(label), "Unlock all (%zu)", count);
    set_text_utf8(g_unlock, label);
    InvalidateRect(g_unlock, nullptr, TRUE);
}

static void update_data_label(void) {
    size_t count = sm_outfits_count(&g_outfits);
    char text[4224];
    if (g_outfits.source == SM_OUTFITS_SOURCE_LIVE) {
        const char *path = g_outfits.source_path ? g_outfits.source_path : "survival_items.lua";
        snprintf(text, sizeof(text), "Game data: %zu items loaded from %s", count, path);
    } else {
        snprintf(text, sizeof(text),
                 "Warning: built-in %zu-item fallback — click Locate game…", count);
    }
    set_text_utf8(g_data, text);
}

static void load_initial_outfits(void) {
    sm_outfits_init(&g_outfits);
    sm_err err = sm_outfits_load_auto(&g_outfits, g_game_dir);
    if (err != SM_OK) {
        snprintf(g_data_detail, sizeof(g_data_detail), "%s", sm_err_str(err));
        sm_err fallback = sm_outfits_load_builtin(&g_outfits);
        if (fallback != SM_OK) {
            snprintf(g_data_detail, sizeof(g_data_detail),
                     "fallback failed: %s", sm_err_str(fallback));
        }
    }
}

static void save_dir_of(const char *path) {
    char *dir = sm_parent_dir_of(path);
    if (dir && dir[0] != '\0') {
        sm_copy_text(g_last_dir, sizeof(g_last_dir), dir);
        sm_prefs_save_last_dir(g_last_dir);
    }
    free(dir);
}

static void refresh_viewer_unlock(void) {
    if (g_viewer && IsWindow(g_viewer)) {
        sm_view_win32_set_unlock(g_viewer, &g_outfits, g_pending);
    }
}

static void apply_result(const char *path, const sm_result *r,
                         bool post_unlock, const char *prefix, const char *suffix) {
    snprintf(g_pending, sizeof(g_pending), "%s", path);
    refresh_viewer_unlock();
    set_text_utf8(g_edit, path);
    EnableWindow(g_restore, r->has_backup ? TRUE : FALSE);

    size_t remaining = post_unlock ? 0 : r->added;
    size_t have = (remaining <= r->total) ? (r->total - remaining) : 0;
    char core[320];
    if (remaining == 0 && (post_unlock || r->crc_valid)) {
        EnableWindow(g_unlock, FALSE);
        snprintf(core, sizeof(core), "User %s: Already unlocked (%zu/%zu).",
                 r->steam_id, have, r->total);
    } else if (remaining == 0 && !r->crc_valid) {
        EnableWindow(g_unlock, TRUE);
        snprintf(core, sizeof(core),
                 "User %s: %zu/%zu — CRC mismatch, click Unlock to repair.",
                 r->steam_id, have, r->total);
    } else {
        EnableWindow(g_unlock, TRUE);
        snprintf(core, sizeof(core), "User %s: %zu/%zu — %zu to add%s.",
                 r->steam_id, have, r->total, remaining,
                 r->crc_valid ? "" : " (CRC mismatch)");
    }

    char msg[640];
    snprintf(msg, sizeof(msg), "%s%s%s",
             prefix ? prefix : "", core, suffix ? suffix : "");
    set_status(msg);
    InvalidateRect(g_unlock, nullptr, TRUE);
    InvalidateRect(g_restore, nullptr, TRUE);
}

static void inspect_path(const char *raw_path, const char *suffix) {
    char path[4096];
    snprintf(path, sizeof(path), "%s", raw_path ? raw_path : "");
    sm_trim_inplace(path);

    if (path[0] == '\0') {
        g_pending[0] = '\0';
        refresh_viewer_unlock();
        EnableWindow(g_unlock, FALSE);
        EnableWindow(g_restore, FALSE);
        set_status("Select your unlock file.");
        return;
    }

    sm_result r;
    sm_err err = sm_service_inspect(path, &g_outfits, &r);
    if (err != SM_OK) {
        g_pending[0] = '\0';
        refresh_viewer_unlock();
        EnableWindow(g_unlock, FALSE);
        EnableWindow(g_restore, FALSE);
        char msg[4224];
        snprintf(msg, sizeof(msg), "Error: %s: %s", sm_err_str(err), path);
        set_status(msg);
        return;
    }
    apply_result(path, &r, false, nullptr, suffix);
}

static void do_locate_game(void) {
    HRESULT com_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    BROWSEINFOW bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.hwndOwner = g_hwnd;
    bi.lpszTitle = L"Select Scrap Mechanic folder";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        wchar_t wpath[4096];
        if (SHGetPathFromIDListW(pidl, wpath)) {
            char chosen[4096];
            sm_wide_to_utf8_buf(wpath, chosen, sizeof(chosen));
            sm_outfit_set candidate;
            sm_outfits_init(&candidate);
            sm_err err = sm_outfits_load_from_game_dir(chosen, &candidate);
            if (err == SM_OK) {
                if (g_viewer && IsWindow(g_viewer)) DestroyWindow(g_viewer);
                g_viewer = nullptr;
                sm_outfits_free(&g_outfits);
                g_outfits = candidate;
                snprintf(g_game_dir, sizeof(g_game_dir), "%s", chosen);
                g_data_detail[0] = '\0';
                sm_prefs_save_game_dir(g_game_dir);
                update_count_labels();
                update_data_label();
                if (g_pending[0] != '\0') {
                    inspect_path(g_pending, " Game data reloaded.");
                } else {
                    char msg[4224];
                    snprintf(msg, sizeof(msg), "Game data reloaded: %zu items from %s",
                             sm_outfits_count(&g_outfits), chosen);
                    set_status(msg);
                }
            } else {
                sm_outfits_free(&candidate);
                char msg[4224];
                snprintf(msg, sizeof(msg), "Could not load game data from %s: %s",
                         chosen, sm_err_str(err));
                set_status(msg);
            }
        }
        CoTaskMemFree(pidl);
    }
    if (SUCCEEDED(com_hr)) CoUninitialize();
}

static void do_view_items(void) {
    if (g_viewer && !IsWindow(g_viewer)) g_viewer = nullptr;
    if (g_viewer) {
        SetForegroundWindow(g_viewer);
        return;
    }
    g_viewer = sm_view_win32_open(g_hwnd, &g_outfits,
                                  g_game_dir[0] != '\0' ? g_game_dir : nullptr,
                                  g_pending, g_light);
}

static void do_browse(void) {
    wchar_t file[4096] = {0};
    wchar_t init_dir[4096] = {0};

    if (g_last_dir[0] != '\0') {
        sm_utf8_to_wide_buf(g_last_dir, init_dir, 4096);
    } else {
        char *def = sm_steam_default_dir();
        if (def) {
            sm_utf8_to_wide_buf(def, init_dir, 4096);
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
    ofn.lpstrInitialDir = init_dir[0] ? init_dir : nullptr;
    ofn.lpstrTitle = L"Select your unlock file";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    if (GetOpenFileNameW(&ofn)) {
        char utf8[4096];
        sm_wide_to_utf8_buf(file, utf8, sizeof(utf8));
        save_dir_of(utf8);
        inspect_path(utf8, nullptr);
    }
}

static void do_unlock(void) {
    if (g_pending[0] == '\0') return;
    EnableWindow(g_unlock, FALSE);
    InvalidateRect(g_unlock, nullptr, TRUE);
    set_status("Working…");

    sm_result r;
    sm_err err = sm_service_unlock(g_pending, &g_outfits, &r);
    if (err != SM_OK) {
        char msg[256];
        snprintf(msg, sizeof(msg), "Error: %s", sm_err_str(err));
        set_status(msg);
        if (sm_service_inspect(g_pending, &g_outfits, &r) == SM_OK &&
            (r.added > 0 || !r.crc_valid)) {
            EnableWindow(g_unlock, TRUE);
            InvalidateRect(g_unlock, nullptr, TRUE);
        }
        EnableWindow(g_restore, sm_service_has_backup(g_pending) ? TRUE : FALSE);
        InvalidateRect(g_restore, nullptr, TRUE);
        return;
    }
    apply_result(g_pending, &r, true, nullptr, nullptr);
}

static void do_restore(void) {
    if (g_pending[0] == '\0') return;
    sm_result r;
    sm_err err = sm_service_restore(g_pending, &g_outfits, &r);
    if (err != SM_OK) {
        char msg[256];
        snprintf(msg, sizeof(msg), "Error: %s", sm_err_str(err));
        set_status(msg);
        EnableWindow(g_restore, sm_service_has_backup(g_pending) ? TRUE : FALSE);
        InvalidateRect(g_restore, nullptr, TRUE);
        return;
    }
    apply_result(g_pending, &r, false, "Restored from unlock.bak. ", nullptr);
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
    int game_w   = dpi_px(112);
    int data_h   = dpi_px(36);
    int status_h = dpi_px(60);
    int theme_w  = dpi_px(100);
    int view_w   = dpi_px(150);
    int theme_h  = dpi_px(26);

    int card_h = title_h + dpi_px(2) + sub_h + dpi_px(14)
               + row_h + dpi_px(10)
               + (row_h + dpi_px(2)) + dpi_px(12)
               + data_h + dpi_px(10)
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

    MoveWindow(g_data, x0, y, card_w - game_w - gap, data_h, TRUE);
    MoveWindow(g_game_btn, x0 + card_w - game_w, y + dpi_px(5), game_w, dpi_px(26), TRUE);
    y += data_h + dpi_px(10);

    MoveWindow(g_status, x0, y, card_w, status_h, TRUE);
    y += status_h + dpi_px(8);

    MoveWindow(g_view_btn, x0, y, view_w, theme_h, TRUE);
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
        sm_wide_to_utf8_buf(w, utf8, sizeof(utf8));
        inspect_path(utf8, nullptr);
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
            WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 0, 0, hwnd, (HMENU)ID_TITLE, nullptr, nullptr);
        g_sub = CreateWindowW(L"STATIC", L"Unlocking customization items",
            WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 0, 0, hwnd, (HMENU)ID_SUB, nullptr, nullptr);
        g_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 0, 0, hwnd, (HMENU)ID_EDIT, nullptr, nullptr);
        g_browse = CreateWindowW(L"BUTTON", L"Browse…",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, hwnd, (HMENU)ID_BROWSE, nullptr, nullptr);
        g_unlock = CreateWindowW(L"BUTTON", L"Unlock all",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, hwnd, (HMENU)ID_UNLOCK, nullptr, nullptr);
        g_restore = CreateWindowW(L"BUTTON", L"Restore .bak",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, hwnd, (HMENU)ID_RESTORE, nullptr, nullptr);
        g_data = CreateWindowW(L"STATIC", L"Loading game data…",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX | SS_PATHELLIPSIS,
            0, 0, 0, 0, hwnd, (HMENU)ID_DATA, nullptr, nullptr);
        g_game_btn = CreateWindowW(L"BUTTON", L"Locate game…",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, hwnd, (HMENU)ID_GAME, nullptr, nullptr);
        g_status = CreateWindowW(L"STATIC", L"Select your unlock file.",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, 0, 0, 0, 0, hwnd, (HMENU)ID_STATUS, nullptr, nullptr);
        g_theme_btn = CreateWindowW(L"BUTTON", L"Theme: Dark",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, hwnd, (HMENU)ID_THEME, nullptr, nullptr);
        g_view_btn = CreateWindowW(L"BUTTON", L"View items…",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, hwnd, (HMENU)ID_VIEW, nullptr, nullptr);

        SendMessageW(g_title, WM_SETFONT, (WPARAM)g_font_title, TRUE);
        SendMessageW(g_sub, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_edit, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_browse, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_unlock, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_restore, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_data, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_game_btn, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_status, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_theme_btn, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(g_view_btn, WM_SETFONT, (WPARAM)g_font, TRUE);

        g_orig_edit_proc = (WNDPROC)SetWindowLongPtrW(g_edit, GWLP_WNDPROC, (LONG_PTR)edit_subclass_proc);

        EnableWindow(g_unlock, FALSE);
        EnableWindow(g_restore, FALSE);

        update_count_labels();
        update_data_label();
        if (g_outfits.source != SM_OUTFITS_SOURCE_LIVE) {
            char msg[4224];
            snprintf(msg, sizeof(msg),
                     "Warning: %s. Using the built-in %zu-item snapshot; click Locate game… to refresh.",
                     g_data_detail[0] ? g_data_detail : "game data unavailable",
                     sm_outfits_count(&g_outfits));
            set_status(msg);
        }

        apply_theme(hwnd, g_light, 0);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mmi = (MINMAXINFO *)lp;
        mmi->ptMinTrackSize.x = dpi_px(420);
        mmi->ptMinTrackSize.y = dpi_px(410);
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
        case ID_GAME:    do_locate_game();                return 0;
        case ID_VIEW:    do_view_items();                return 0;
        case ID_THEME:   apply_theme(hwnd, !g_light, 1); return 0;
        }
        break;
    case WM_DESTROY:
        if (g_viewer && IsWindow(g_viewer)) DestroyWindow(g_viewer);
        g_viewer = nullptr;
        sm_outfits_free(&g_outfits);
        free_theme_gdi();
        if (g_font_title && g_font_title != g_font) DeleteObject(g_font_title);
        if (g_font && g_font != (HFONT)GetStockObject(DEFAULT_GUI_FONT)) DeleteObject(g_font);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR cmdLine, int show) {
    (void)hPrev; (void)cmdLine;
    enable_dpi_awareness();
    sm_prefs_load_last_dir(g_last_dir, sizeof(g_last_dir));
    sm_prefs_load_game_dir(g_game_dir, sizeof(g_game_dir));
    load_initial_outfits();

    int saved_theme = sm_prefs_load_theme();
    g_light = (saved_theme >= 0) ? saved_theme : system_prefers_light();
    g_tc = g_light ? &THEME_LIGHT : &THEME_DARK;

    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"SMUnlockerClass";
    RegisterClassW(&wc);

    HDC screen_dc = GetDC(nullptr);
    int init_dpi = screen_dc ? GetDeviceCaps(screen_dc, LOGPIXELSY) : 96;
    if (screen_dc) ReleaseDC(nullptr, screen_dc);
    RECT wr = { 0, 0, MulDiv(580, init_dpi, 96), MulDiv(380, init_dpi, 96) };
    AdjustWindowRectEx(&wr, WS_OVERLAPPEDWINDOW, FALSE, 0);

    HWND hwnd = CreateWindowW(wc.lpszClassName, L"SM Unlocker",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
        wr.right - wr.left, wr.bottom - wr.top,
        nullptr, nullptr, hInst, nullptr);
    if (!hwnd) return 1;

    sm_path_list hits = sm_steam_find_unlock_files();
    if (hits.count == 1) {
        inspect_path(hits.items[0], nullptr);
    } else if (hits.count > 1) {
        size_t best = sm_fs_pick_newest((const char *const *)hits.items, hits.count);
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
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return (int)msg.wParam;
}
#endif
