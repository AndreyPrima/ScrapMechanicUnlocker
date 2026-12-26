#include "prefs.h"
#include "fs_util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *prefs_path_for(const char *name, bool mk) {
    if (!name || name[0] == '\0') return nullptr;
#ifdef _WIN32
    char *appdata = sm_fs_getenv_utf8("APPDATA");
    if (!appdata || appdata[0] == '\0') {
        free(appdata);
        return nullptr;
    }
    char *base = sm_join_path(appdata, "smunlocker");
    free(appdata);
#else
    char *base = nullptr;
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0] != '\0') {
        base = sm_join_path(xdg, "smunlocker");
    } else {
        const char *home = getenv("HOME");
        if (!home || home[0] == '\0') return nullptr;
        base = sm_join_path(home, ".config/smunlocker");
    }
#endif
    if (!base) return nullptr;
    if (mk) sm_mkdir_p(base);
    char *full = sm_join_path(base, name);
    free(base);
    return full;
}

static bool read_pref(const char *name, char *out, size_t cap) {
    if (!out || cap == 0) return false;
    out[0] = '\0';
    char *path = prefs_path_for(name, false);
    if (!path) return false;
    FILE *fp = sm_fs_open_utf8(path, "rb");
    free(path);
    if (!fp) return false;
    size_t n = fread(out, 1, cap - 1, fp);
    fclose(fp);
    out[n] = '\0';
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r')) out[--n] = '\0';
    return n > 0;
}

static void write_pref(const char *name, const char *value) {
    if (!value || value[0] == '\0') return;
    char *path = prefs_path_for(name, true);
    if (!path) return;
    FILE *fp = sm_fs_open_utf8(path, "wb");
    free(path);
    if (!fp) return;
    (void)fwrite(value, 1, strlen(value), fp);
    (void)fclose(fp);
}

bool sm_prefs_load_last_dir(char *out, size_t cap) {
    return read_pref("last_dir", out, cap);
}

void sm_prefs_save_last_dir(const char *dir) {
    write_pref("last_dir", dir);
}

bool sm_prefs_load_game_dir(char *out, size_t cap) {
    return read_pref("game_dir", out, cap);
}

void sm_prefs_save_game_dir(const char *dir) {
    write_pref("game_dir", dir);
}

#ifdef _WIN32
int sm_prefs_load_theme(void) {
    char buf[16];
    if (!read_pref("theme", buf, sizeof(buf))) return -1;
    if (strcmp(buf, "light") == 0) return 1;
    if (strcmp(buf, "dark") == 0) return 0;
    return -1;
}

void sm_prefs_save_theme(int light) {
    write_pref("theme", light ? "light" : "dark");
}
#endif
