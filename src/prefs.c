#include "prefs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>

static int prefs_file(wchar_t *out, size_t cap, const wchar_t *name) {
    wchar_t appdata[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return 0;
    int w = _snwprintf(out, cap, L"%s\\smunlocker", appdata);
    if (w <= 0 || (size_t)w >= cap) return 0;
    CreateDirectoryW(out, NULL);
    w = _snwprintf(out, cap, L"%s\\smunlocker\\%s", appdata, name);
    return (w > 0 && (size_t)w < cap);
}

static int read_pref(const wchar_t *name, char *out, size_t cap) {
    if (!out || cap == 0) return 0;
    out[0] = '\0';
    wchar_t path[MAX_PATH];
    if (!prefs_file(path, MAX_PATH, name)) return 0;
    FILE *fp = _wfopen(path, L"rb");
    if (!fp) return 0;
    size_t n = fread(out, 1, cap - 1, fp);
    fclose(fp);
    out[n] = '\0';
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r')) out[--n] = '\0';
    return n > 0;
}

static void write_pref(const wchar_t *name, const char *val) {
    if (!val || val[0] == '\0') return;
    wchar_t path[MAX_PATH];
    if (!prefs_file(path, MAX_PATH, name)) return;
    FILE *fp = _wfopen(path, L"wb");
    if (!fp) return;
    fwrite(val, 1, strlen(val), fp);
    fclose(fp);
}

int sm_prefs_load_last_dir(char *out, size_t cap) {
    return read_pref(L"last_dir", out, cap);
}

void sm_prefs_save_last_dir(const char *dir) {
    write_pref(L"last_dir", dir);
}

int sm_prefs_load_theme(void) {
    char buf[16];
    if (!read_pref(L"theme", buf, sizeof(buf))) return -1;
    if (strcmp(buf, "light") == 0) return 1;
    if (strcmp(buf, "dark") == 0) return 0;
    return -1;
}

void sm_prefs_save_theme(int light) {
    write_pref(L"theme", light ? "light" : "dark");
}

#else
#include <sys/stat.h>

static void mkdir_p(const char *path, mode_t mode) {
    char tmp[4096];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(tmp)) return;
    memcpy(tmp, path, len + 1);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            (void)mkdir(tmp, mode);
            *p = '/';
        }
    }
    (void)mkdir(tmp, mode);
}

static int prefs_path(char *out, size_t cap, int mk) {
    const char *xdg = getenv("XDG_CONFIG_HOME");
    char base[4096];
    int bw;
    if (xdg && xdg[0] != '\0') {
        bw = snprintf(base, sizeof(base), "%s/smunlocker", xdg);
    } else {
        const char *home = getenv("HOME");
        if (!home || home[0] == '\0') return 0;
        bw = snprintf(base, sizeof(base), "%s/.config/smunlocker", home);
    }
    if (bw <= 0 || (size_t)bw >= sizeof(base)) return 0;
    if (mk) mkdir_p(base, 0700);
    int w = snprintf(out, cap, "%s/last_dir", base);
    return (w > 0 && (size_t)w < cap);
}

int sm_prefs_load_last_dir(char *out, size_t cap) {
    if (!out || cap == 0) return 0;
    out[0] = '\0';
    char path[4096];
    if (!prefs_path(path, sizeof(path), 0)) return 0;
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    size_t n = fread(out, 1, cap - 1, fp);
    fclose(fp);
    out[n] = '\0';
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r')) out[--n] = '\0';
    return n > 0;
}

void sm_prefs_save_last_dir(const char *dir) {
    if (!dir || dir[0] == '\0') return;
    char path[4096];
    if (!prefs_path(path, sizeof(path), 1)) return;
    FILE *fp = fopen(path, "wb");
    if (!fp) return;
    fwrite(dir, 1, strlen(dir), fp);
    fclose(fp);
}
#endif
