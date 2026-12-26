#ifdef _WIN32

#include "view_win32.h"
#include "catalog.h"
#include "fs_util.h"
#include "service.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER 0x1501
#endif
#ifndef LVS_EX_DOUBLEBUFFER
#define LVS_EX_DOUBLEBUFFER 0x00010000
#endif
#ifndef LVS_EX_LABELTIP
#define LVS_EX_LABELTIP 0x00004000
#endif

#define IDC_VIEW_CATEGORY 2001
#define IDC_VIEW_STATE    2002
#define IDC_VIEW_SEARCH   2003
#define IDC_VIEW_LIST     2004

static const wchar_t VIEW_CLASS_NAME[] = L"SMUnlockerViewerClass";

typedef struct {
    COLORREF bg;
    COLORREF panel;
    COLORREF text;
    COLORREF dim;
    uint8_t ph_bg;
    uint8_t ph_border;
    uint8_t ph_fg;
} view_theme;

static const view_theme VIEW_THEME_DARK = {
    .bg        = RGB(24, 24, 24),
    .panel     = RGB(36, 36, 36),
    .text      = RGB(245, 245, 245),
    .dim       = RGB(165, 165, 165),
    .ph_bg     = 48,
    .ph_border = 96,
    .ph_fg     = 190,
};

static const view_theme VIEW_THEME_LIGHT = {
    .bg        = RGB(243, 243, 243),
    .panel     = RGB(255, 255, 255),
    .text      = RGB(20, 20, 20),
    .dim       = RGB(95, 95, 95),
    .ph_bg     = 224,
    .ph_border = 150,
    .ph_fg     = 90,
};

typedef struct {
    HWND hwnd;
    HWND title_lbl;
    HWND count_lbl;
    HWND summary_lbl;
    HWND cat_lbl;
    HWND cat_combo;
    HWND state_lbl;
    HWND state_combo;
    HWND search_edit;
    HWND list;
    HWND item_detail;

    HFONT font;
    HFONT bold_font;
    bool fonts_owned;
    HBRUSH br_bg;
    HBRUSH br_panel;
    int light;
    const view_theme *tc;
    int dpi;

    sm_outfit_catalog cat;
    wchar_t **titles_lower;
    bool *owned;
    bool has_unlock;
    size_t owned_count;
    int *img_indices;
    int placeholder_idx;
    HIMAGELIST image_list;
    int icon_size;
    bool suppress_filter;
} win_viewer;

static void view_set_text(HWND hwnd, const char *text) {
    if (!hwnd) return;
    wchar_t *w = sm_utf8_to_wide(text ? text : "");
    if (!w) return;
    SetWindowTextW(hwnd, w);
    free(w);
}

static HBITMAP make_crop_dib(const sm_outfit_catalog *cat, int32_t ix, int32_t iy, int size) {
    if (!cat || !cat->atlas_rgba || size <= 0 || size > 512) return nullptr;
    BITMAPINFO bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        return nullptr;
    }
    uint8_t *dst = (uint8_t *)bits;
    for (int y = 0; y < size; y++) {
        const uint8_t *src = cat->atlas_rgba +
            ((size_t)(iy + y) * (size_t)cat->atlas_width + (size_t)ix) * 4u;
        uint8_t *row = dst + (size_t)y * (size_t)size * 4u;
        for (int x = 0; x < size; x++) {
            uint8_t r = src[x * 4 + 0];
            uint8_t g = src[x * 4 + 1];
            uint8_t b = src[x * 4 + 2];
            uint8_t a = src[x * 4 + 3];
            /* Premultiply RGB for ILC_COLOR32 blending on semi-transparent icon edges. */
            if (a < 255) {
                r = (uint8_t)(((unsigned)r * (unsigned)a + 127u) / 255u);
                g = (uint8_t)(((unsigned)g * (unsigned)a + 127u) / 255u);
                b = (uint8_t)(((unsigned)b * (unsigned)a + 127u) / 255u);
            }
            row[x * 4 + 0] = b;
            row[x * 4 + 1] = g;
            row[x * 4 + 2] = r;
            row[x * 4 + 3] = a;
        }
    }
    return bmp;
}

static void put_pixel_bgra(uint8_t *base, int size, int x, int y,
                           uint8_t b, uint8_t g, uint8_t r, uint8_t a) {
    if (x < 0 || y < 0 || x >= size || y >= size) return;
    uint8_t *p = base + ((size_t)y * (size_t)size + (size_t)x) * 4u;
    p[0] = b;
    p[1] = g;
    p[2] = r;
    p[3] = a;
}

static HBITMAP make_placeholder_dib(int size, const view_theme *tc) {
    if (size <= 0 || size > 512) return nullptr;
    BITMAPINFO bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        return nullptr;
    }
    uint8_t *dst = (uint8_t *)bits;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            put_pixel_bgra(dst, size, x, y, tc->ph_bg, tc->ph_bg, tc->ph_bg, 255);
        }
    }
    int border = size / 48 + 1;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            if (x < border || y < border || x >= size - border || y >= size - border) {
                put_pixel_bgra(dst, size, x, y,
                               tc->ph_border, tc->ph_border, tc->ph_border, 255);
            }
        }
    }
    static const char *const qmark[9] = {
        "0111110",
        "1100011",
        "0000011",
        "0000110",
        "0001100",
        "0011000",
        "0011000",
        "0000000",
        "0011000",
    };
    int cell = size / 14;
    if (cell < 1) cell = 1;
    int gw = 7 * cell, gh = 9 * cell;
    int ox = (size - gw) / 2, oy = (size - gh) / 2;
    for (int r = 0; r < 9; r++) {
        for (int c = 0; c < 7; c++) {
            if (qmark[r][c] != '1') continue;
            for (int dy = 0; dy < cell; dy++) {
                for (int dx = 0; dx < cell; dx++) {
                    put_pixel_bgra(dst, size, ox + c * cell + dx, oy + r * cell + dy,
                                   tc->ph_fg, tc->ph_fg, tc->ph_fg, 255);
                }
            }
        }
    }
    return bmp;
}

static HIMAGELIST build_view_image_list(win_viewer *v) {
    int size = (int)v->cat.icon_size;
    if (size <= 0 || size > 512) size = 96;
    v->icon_size = size;
    v->placeholder_idx = -1;
    if (v->cat.count > 0) {
        v->img_indices = (int *)malloc(v->cat.count * sizeof(*v->img_indices));
        if (!v->img_indices) return nullptr;
        for (size_t i = 0; i < v->cat.count; i++) v->img_indices[i] = -1;
    }

    HIMAGELIST list = ImageList_Create(size, size, ILC_COLOR32,
                                       (int)v->cat.count + 1, 4);
    if (!list) return nullptr;

    HBITMAP placeholder = make_placeholder_dib(size, v->tc);
    if (placeholder) {
        v->placeholder_idx = ImageList_Add(list, placeholder, nullptr);
        DeleteObject(placeholder);
    }

    for (size_t i = 0; i < v->cat.count; i++) {
        const sm_catalog_item *item = &v->cat.items[i];
        int img_idx = v->placeholder_idx;
        if (item->has_icon && v->cat.atlas_rgba) {
            HBITMAP crop = make_crop_dib(&v->cat, item->icon_x, item->icon_y, size);
            if (crop) {
                int added = ImageList_Add(list, crop, nullptr);
                DeleteObject(crop);
                if (added >= 0) img_idx = added;
            }
        }
        if (v->img_indices) v->img_indices[i] = img_idx;
    }
    return list;
}

static void apply_view_theme(win_viewer *v, int light) {
    v->light = light ? 1 : 0;
    v->tc = v->light ? &VIEW_THEME_LIGHT : &VIEW_THEME_DARK;

    if (v->br_bg) { DeleteObject(v->br_bg); v->br_bg = nullptr; }
    if (v->br_panel) { DeleteObject(v->br_panel); v->br_panel = nullptr; }
    v->br_bg = CreateSolidBrush(v->tc->bg);
    v->br_panel = CreateSolidBrush(v->tc->panel);

    if (v->hwnd) {
        BOOL dark_title = v->light ? FALSE : TRUE;
        DwmSetWindowAttribute(v->hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE,
                              &dark_title, sizeof(dark_title));
    }
    if (v->list) {
        ListView_SetBkColor(v->list, v->tc->panel);
        ListView_SetTextBkColor(v->list, v->tc->panel);
        ListView_SetTextColor(v->list, v->tc->text);
    }
    if (v->image_list && v->placeholder_idx >= 0) {
        HBITMAP placeholder = make_placeholder_dib(v->icon_size, v->tc);
        if (placeholder) {
            ImageList_Replace(v->image_list, v->placeholder_idx, placeholder, nullptr);
            DeleteObject(placeholder);
        }
    }
    if (v->hwnd) {
        RedrawWindow(v->hwnd, nullptr, nullptr,
                     RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
    }
}

static void view_update_detail(win_viewer *v) {
    if (!v || !v->item_detail) return;
    int sel = v->list ? ListView_GetNextItem(v->list, -1, LVNI_SELECTED) : -1;
    if (sel < 0) {
        view_set_text(v->item_detail, "Select an item to see its name, category, and unlock state.");
        return;
    }
    LVITEMW lv;
    ZeroMemory(&lv, sizeof(lv));
    lv.mask = LVIF_PARAM;
    lv.iItem = sel;
    if (!ListView_GetItem(v->list, &lv)) {
        view_set_text(v->item_detail, "Select an item to see its name, category, and unlock state.");
        return;
    }
    size_t idx = (size_t)lv.lParam;
    if (idx >= v->cat.count) return;
    const sm_catalog_item *item = &v->cat.items[idx];
    const char *status = "";
    if (v->has_unlock && v->owned) {
        status = v->owned[idx] ? "  -  Already in unlock file" : "  -  Will be added";
    }
    char line[512];
    snprintf(line, sizeof(line), "%s  -  %s%s\nKey: %s",
             item->title, sm_outfit_category_label(item->category), status,
             item->key[0] ? item->key : "(unknown)");
    view_set_text(v->item_detail, line);
}

static void view_populate_list(win_viewer *v) {
    if (!v || !v->list) return;
    v->suppress_filter = true;
    SendMessageW(v->list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(v->list);

    int cat_sel = (int)SendMessageW(v->cat_combo, CB_GETCURSEL, 0, 0);
    int state_sel = (int)SendMessageW(v->state_combo, CB_GETCURSEL, 0, 0);
    wchar_t qw[128] = {0};
    if (v->search_edit) {
        int qlen = GetWindowTextW(v->search_edit, qw, (int)(sizeof(qw) / sizeof(qw[0])));
        if (qlen > 0) CharLowerBuffW(qw, (DWORD)qlen);
    }

    int row = 0;
    size_t shown = 0;
    for (size_t i = 0; i < v->cat.count; i++) {
        const sm_catalog_item *item = &v->cat.items[i];
        bool match = true;
        if (cat_sel > 0 && (int)item->category != cat_sel - 1) match = false;
        if (match && v->has_unlock && v->owned) {
            if (state_sel == 1 && v->owned[i]) match = false;
            if (state_sel == 2 && !v->owned[i]) match = false;
        }
        if (match && qw[0] != L'\0') {
            const wchar_t *hay = (v->titles_lower && v->titles_lower[i])
                                     ? v->titles_lower[i]
                                     : L"";
            if (wcsstr(hay, qw) == nullptr) match = false;
        }
        if (!match) continue;

        wchar_t title_w[256];
        sm_utf8_to_wide_buf(item->title, title_w, (int)(sizeof(title_w) / sizeof(title_w[0])));
        LVITEMW lv;
        ZeroMemory(&lv, sizeof(lv));
        lv.mask = LVIF_TEXT | LVIF_PARAM;
        lv.iItem = row;
        lv.pszText = title_w;
        lv.lParam = (LPARAM)(INT_PTR)i;
        if (v->img_indices && v->img_indices[i] >= 0) {
            lv.mask |= LVIF_IMAGE;
            lv.iImage = v->img_indices[i];
        }
        ListView_InsertItem(v->list, &lv);
        row++;
        shown++;
    }

    SendMessageW(v->list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(v->list, nullptr, TRUE);

    char count[160];
    if (v->cat.count == 0) {
        snprintf(count, sizeof(count), "No items loaded.");
    } else {
        snprintf(count, sizeof(count), "Showing %zu of %zu items", shown, v->cat.count);
    }
    view_set_text(v->count_lbl, count);
    view_update_detail(v);
    v->suppress_filter = false;
}

static int view_px(const win_viewer *v, int px) {
    int dpi = (v && v->dpi > 0) ? v->dpi : 96;
    return MulDiv(px, dpi, 96);
}

static void view_layout(win_viewer *v, int w, int h) {
    if (!v || !v->list) return;
    int pad = view_px(v, 12);
    int gap = view_px(v, 8);
    int x = pad;
    int cw = w - pad * 2;
    if (cw < view_px(v, 320)) cw = view_px(v, 320);
    int y = pad;

    int title_h = view_px(v, 28);
    int count_h = view_px(v, 18);
    int summary_h = view_px(v, 34);
    int row_h = view_px(v, 26);
    int detail_h = view_px(v, 42);

    MoveWindow(v->title_lbl, x, y, cw, title_h, TRUE);
    y += title_h;
    MoveWindow(v->count_lbl, x, y, cw, count_h, TRUE);
    y += count_h;
    MoveWindow(v->summary_lbl, x, y, cw, summary_h, TRUE);
    y += summary_h + gap;

    int cat_lbl_w = view_px(v, 64);
    int cat_combo_w = view_px(v, 156);
    int state_lbl_w = view_px(v, 44);
    int state_combo_w = view_px(v, 170);
    int cx = x;
    MoveWindow(v->cat_lbl, cx, y + view_px(v, 3), cat_lbl_w, row_h, TRUE);
    cx += cat_lbl_w + view_px(v, 4);
    MoveWindow(v->cat_combo, cx, y, cat_combo_w, view_px(v, 220), TRUE);
    cx += cat_combo_w + gap;
    MoveWindow(v->state_lbl, cx, y + view_px(v, 3), state_lbl_w, row_h, TRUE);
    cx += state_lbl_w + view_px(v, 4);
    MoveWindow(v->state_combo, cx, y, state_combo_w, view_px(v, 220), TRUE);
    cx += state_combo_w + gap;
    int search_w = x + cw - cx;
    if (search_w < view_px(v, 100)) search_w = view_px(v, 100);
    MoveWindow(v->search_edit, cx, y, search_w, row_h, TRUE);
    y += row_h + gap;

    int bottom_y = h - pad - detail_h;
    int list_h = bottom_y - gap - y;
    if (list_h < view_px(v, 60)) list_h = view_px(v, 60);
    MoveWindow(v->list, x, y, cw, list_h, TRUE);
    MoveWindow(v->item_detail, x, bottom_y, cw, detail_h, TRUE);
}

static void view_cleanup(win_viewer *v) {
    if (!v) return;
    if (v->list) ListView_SetImageList(v->list, nullptr, LVSIL_NORMAL);
    if (v->image_list) {
        ImageList_Destroy(v->image_list);
        v->image_list = nullptr;
    }
    if (v->br_bg) { DeleteObject(v->br_bg); v->br_bg = nullptr; }
    if (v->br_panel) { DeleteObject(v->br_panel); v->br_panel = nullptr; }
    if (v->fonts_owned) {
        if (v->font) DeleteObject(v->font);
        if (v->bold_font) DeleteObject(v->bold_font);
    }
    if (v->titles_lower) {
        for (size_t i = 0; i < v->cat.count; i++) free(v->titles_lower[i]);
        free(v->titles_lower);
    }
    sm_catalog_free(&v->cat);
    free(v->owned);
    free(v->img_indices);
    free(v);
}

static LRESULT CALLBACK view_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    win_viewer *v = (win_viewer *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)lp;
        v = (win_viewer *)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)v);
        v->hwnd = hwnd;

        HDC hdc = GetDC(hwnd);
        v->dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
        if (hdc) ReleaseDC(hwnd, hdc);

        NONCLIENTMETRICSW ncm;
        ZeroMemory(&ncm, sizeof(ncm));
        ncm.cbSize = sizeof(ncm);
        if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
            v->font = CreateFontIndirectW(&ncm.lfMessageFont);
            LOGFONTW lf = ncm.lfMessageFont;
            lf.lfHeight = MulDiv(lf.lfHeight, 140, 100);
            lf.lfWeight = FW_BOLD;
            v->bold_font = CreateFontIndirectW(&lf);
            v->fonts_owned = (v->font != nullptr && v->bold_font != nullptr);
        }
        if (!v->font) v->font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        if (!v->bold_font) v->bold_font = v->font;

        v->title_lbl = CreateWindowW(L"STATIC", L"Items you are unlocking",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            0, 0, 0, 0, hwnd, nullptr, nullptr, nullptr);
        v->count_lbl = CreateWindowW(L"STATIC", L"",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            0, 0, 0, 0, hwnd, nullptr, nullptr, nullptr);
        v->summary_lbl = CreateWindowW(L"STATIC", L"",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            0, 0, 0, 0, hwnd, nullptr, nullptr, nullptr);

        v->cat_lbl = CreateWindowW(L"STATIC", L"Category:",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            0, 0, 0, 0, hwnd, nullptr, nullptr, nullptr);
        v->cat_combo = CreateWindowExW(0, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_VIEW_CATEGORY, nullptr, nullptr);
        v->state_lbl = CreateWindowW(L"STATIC", L"Show:",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            0, 0, 0, 0, hwnd, nullptr, nullptr, nullptr);
        v->state_combo = CreateWindowExW(0, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_VIEW_STATE, nullptr, nullptr);
        v->search_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
            0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_VIEW_SEARCH, nullptr, nullptr);
        SendMessageW(v->search_edit, EM_SETCUEBANNER, TRUE, (LPARAM)L"Search items…");

        v->list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_ICON | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
            0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_VIEW_LIST, nullptr, nullptr);
        ListView_SetExtendedListViewStyle(v->list,
            LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        SendMessageW(v->list, LVM_SETICONSPACING, 0,
                     MAKELPARAM(view_px(v, 122), view_px(v, 134)));
        if (v->image_list) {
            ListView_SetImageList(v->list, v->image_list, LVSIL_NORMAL);
        }

        v->item_detail = CreateWindowW(L"STATIC", L"Select an item to see its name, category, and unlock state.",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            0, 0, 0, 0, hwnd, nullptr, nullptr, nullptr);

        HWND all[] = {
            v->title_lbl, v->count_lbl, v->summary_lbl,
            v->cat_lbl, v->cat_combo, v->state_lbl, v->state_combo,
            v->search_edit, v->list, v->item_detail
        };
        for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
            SendMessageW(all[i], WM_SETFONT,
                         (WPARAM)(i == 0 ? v->bold_font : v->font), TRUE);
        }

        SendMessageW(v->cat_combo, CB_ADDSTRING, 0, (LPARAM)L"All categories");
        for (int c = 0; c < (int)SM_OUTFIT_CATEGORY_COUNT; c++) {
            wchar_t w[96];
            sm_utf8_to_wide_buf(sm_outfit_category_label((sm_outfit_category)c),
                              w, (int)(sizeof(w) / sizeof(w[0])));
            SendMessageW(v->cat_combo, CB_ADDSTRING, 0, (LPARAM)w);
        }
        SendMessageW(v->cat_combo, CB_SETCURSEL, 0, 0);

        SendMessageW(v->state_combo, CB_ADDSTRING, 0, (LPARAM)L"All items");
        SendMessageW(v->state_combo, CB_ADDSTRING, 0, (LPARAM)L"Will be added");
        SendMessageW(v->state_combo, CB_ADDSTRING, 0, (LPARAM)L"Already in unlock file");
        SendMessageW(v->state_combo, CB_SETCURSEL, 0, 0);
        EnableWindow(v->state_combo, FALSE);

        apply_view_theme(v, v->light);

        RECT rc;
        GetClientRect(hwnd, &rc);
        view_layout(v, rc.right - rc.left, rc.bottom - rc.top);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mmi = (MINMAXINFO *)lp;
        int dpi = v ? v->dpi : 96;
        mmi->ptMinTrackSize.x = MulDiv(620, dpi, 96);
        mmi->ptMinTrackSize.y = MulDiv(460, dpi, 96);
        return 0;
    }
    case WM_SIZE:
        view_layout(v, LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_ERASEBKGND:
        if (v && v->br_bg) {
            RECT rc;
            GetClientRect(hwnd, &rc);
            FillRect((HDC)wp, &rc, v->br_bg);
            return 1;
        }
        break;
    case WM_CTLCOLOREDIT:
        if (v && v->br_panel) {
            HDC hdc = (HDC)wp;
            SetTextColor(hdc, v->tc->text);
            SetBkColor(hdc, v->tc->panel);
            return (LRESULT)v->br_panel;
        }
        break;
    case WM_CTLCOLORSTATIC:
        if (v && v->br_bg) {
            HDC hdc = (HDC)wp;
            HWND ctrl = (HWND)lp;
            SetTextColor(hdc, (ctrl == v->count_lbl || ctrl == v->summary_lbl)
                                  ? v->tc->dim
                                  : v->tc->text);
            SetBkColor(hdc, v->tc->bg);
            return (LRESULT)v->br_bg;
        }
        break;
    case WM_COMMAND: {
        int id = LOWORD(wp);
        int code = HIWORD(wp);
        if (!v) break;
        if ((id == IDC_VIEW_CATEGORY || id == IDC_VIEW_STATE) && code == CBN_SELCHANGE) {
            if (!v->suppress_filter) view_populate_list(v);
            return 0;
        }
        if (id == IDC_VIEW_SEARCH && code == EN_CHANGE) {
            if (!v->suppress_filter) view_populate_list(v);
            return 0;
        }
        break;
    }
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (!v || !nm || nm->hwndFrom != v->list) break;
        if (nm->code == LVN_ITEMCHANGED) {
            NMLISTVIEW *nv = (NMLISTVIEW *)lp;
            if ((nv->uChanged & LVIF_STATE) &&
                ((nv->uNewState ^ nv->uOldState) & LVIS_SELECTED)) {
                if (!v->suppress_filter) view_update_detail(v);
            }
        }
        break;
    }
    case WM_DESTROY:
        if (v) {
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            view_cleanup(v);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static bool ensure_view_class(void) {
    static bool tried = false;
    static bool ok = false;
    if (tried) return ok;
    tried = true;
    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = view_wnd_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = VIEW_CLASS_NAME;
    if (RegisterClassW(&wc)) {
        ok = true;
    } else if (GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
        ok = true;
    }
    return ok;
}

void sm_view_win32_set_theme(HWND viewer, int light) {
    if (!viewer || !IsWindow(viewer)) return;
    win_viewer *v = (win_viewer *)GetWindowLongPtrW(viewer, GWLP_USERDATA);
    if (!v) return;
    apply_view_theme(v, light);
}

void sm_view_win32_set_unlock(HWND viewer, const sm_outfit_set *outfits,
                              const char *unlock_path) {
    if (!viewer || !IsWindow(viewer)) return;
    win_viewer *v = (win_viewer *)GetWindowLongPtrW(viewer, GWLP_USERDATA);
    if (!v) return;

    free(v->owned);
    v->owned = nullptr;
    v->owned_count = 0;
    v->has_unlock = false;

    if (unlock_path && unlock_path[0] != '\0' && outfits && v->cat.count > 0) {
        bool *sorted = nullptr;
        size_t sorted_count = 0;
        if (sm_service_presence(unlock_path, outfits, &sorted, &sorted_count) == SM_OK &&
            sorted_count == sm_outfits_count(outfits)) {
            bool *mapped = (bool *)calloc(v->cat.count, sizeof(*mapped));
            if (mapped) {
                for (size_t i = 0; i < v->cat.count; i++) {
                    size_t oi = v->cat.items[i].outfit_index;
                    if (oi < sorted_count && sorted[oi]) {
                        mapped[i] = true;
                        v->owned_count++;
                    }
                }
                v->owned = mapped;
                v->has_unlock = true;
            }
        }
        free(sorted);
    }

    if (v->state_combo) {
        v->suppress_filter = true;
        EnableWindow(v->state_combo, v->has_unlock ? TRUE : FALSE);
        SendMessageW(v->state_combo, CB_SETCURSEL, 0, 0);
        v->suppress_filter = false;
    }
    if (v->summary_lbl) {
        if (v->has_unlock) {
            char line[512];
            snprintf(line, sizeof(line), "%s %zu of %zu items are already in the unlock file.",
                     v->cat.detail, v->owned_count, v->cat.count);
            view_set_text(v->summary_lbl, line);
        } else {
            view_set_text(v->summary_lbl, v->cat.detail);
        }
    }
    view_populate_list(v);
}

HWND sm_view_win32_open(HWND parent, const sm_outfit_set *outfits,
                        const char *game_dir, const char *unlock_path, int light) {
    if (!ensure_view_class()) return nullptr;
    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&icc);

    win_viewer *v = (win_viewer *)calloc(1, sizeof(*v));
    if (!v) return nullptr;
    v->light = light ? 1 : 0;
    v->tc = v->light ? &VIEW_THEME_LIGHT : &VIEW_THEME_DARK;

    sm_catalog_init(&v->cat);
    sm_catalog_build(&v->cat, outfits, game_dir);
    if (v->cat.count > 0) {
        v->titles_lower = (wchar_t **)calloc(v->cat.count, sizeof(*v->titles_lower));
        if (v->titles_lower) {
            for (size_t i = 0; i < v->cat.count; i++) {
                wchar_t *w = sm_utf8_to_wide(v->cat.items[i].title);
                if (w) {
                    size_t wlen = wcslen(w);
                    if (wlen > 0) CharLowerBuffW(w, (DWORD)wlen);
                    v->titles_lower[i] = w;
                }
            }
        }
    }
    v->image_list = build_view_image_list(v);

    HDC screen = GetDC(nullptr);
    int dpi = screen ? GetDeviceCaps(screen, LOGPIXELSY) : 96;
    if (screen) ReleaseDC(nullptr, screen);
    int w = MulDiv(920, dpi, 96);
    int h = MulDiv(740, dpi, 96);

    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, VIEW_CLASS_NAME,
        L"Items you are unlocking", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, w, h, parent, nullptr,
        GetModuleHandleW(nullptr), v);
    if (!hwnd) {
        view_cleanup(v);
        return nullptr;
    }
    sm_view_win32_set_unlock(hwnd, outfits, unlock_path);
    ShowWindow(hwnd, SW_SHOWNORMAL);
    UpdateWindow(hwnd);
    return hwnd;
}

#endif
