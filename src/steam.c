#include "steam.h"
#include "fs_util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

static bool path_list_push(sm_path_list *list, char *owned) {
    if (!owned) return false;
    if (list->count == list->cap) {
        size_t ncap = list->cap ? list->cap * 2 : 8;
        char **nitems = (char **)realloc(list->items, ncap * sizeof(char *));
        if (!nitems) {
            free(owned);
            return false;
        }
        list->items = nitems;
        list->cap = ncap;
    }
    list->items[list->count++] = owned;
    return true;
}

void sm_path_list_free(sm_path_list *list) {
    if (!list) return;
    for (size_t i = 0; i < list->count; i++) free(list->items[i]);
    free(list->items);
    list->items = nullptr;
    list->count = 0;
    list->cap = 0;
}

static int cmp_str_ptr(const void *a, const void *b) {
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return strcmp(sa, sb);
}

/* ---- Steam KeyValues (libraryfolders.vdf) parser ---- */

typedef enum : uint8_t {
    VDF_EOF = 0,
    VDF_STRING,
    VDF_OPEN,
    VDF_CLOSE,
    VDF_BAD
} vdf_tok_kind;

typedef struct {
    const char *data;
    size_t len;
    size_t pos;
    char key[4096];
    char value[4096];
} vdf_lexer;

static vdf_tok_kind vdf_next(vdf_lexer *vx, char *out, size_t cap) {
    while (vx->pos < vx->len) {
        unsigned char c = (unsigned char)vx->data[vx->pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            vx->pos++;
            continue;
        }
        if (c == '/' && vx->pos + 1 < vx->len && vx->data[vx->pos + 1] == '/') {
            vx->pos += 2;
            while (vx->pos < vx->len && vx->data[vx->pos] != '\n') vx->pos++;
            continue;
        }
        break;
    }
    if (vx->pos >= vx->len) return VDF_EOF;

    char c = vx->data[vx->pos];
    if (c == '{') { vx->pos++; return VDF_OPEN; }
    if (c == '}') { vx->pos++; return VDF_CLOSE; }

    size_t used = 0;
    if (c == '"') {
        vx->pos++;
        while (vx->pos < vx->len) {
            char ch = vx->data[vx->pos++];
            if (ch == '"') {
                if (cap > 0) out[used < cap ? used : cap - 1] = '\0';
                return VDF_STRING;
            }
            if (ch == '\\' && vx->pos < vx->len) {
                ch = vx->data[vx->pos++];
            }
            if (used + 1 < cap) out[used++] = ch;
            else return VDF_BAD;
        }
        return VDF_BAD;
    }

    while (vx->pos < vx->len) {
        unsigned char ch = (unsigned char)vx->data[vx->pos];
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' ||
            ch == '{' || ch == '}') {
            break;
        }
        if (used + 1 >= cap) return VDF_BAD;
        out[used++] = (char)ch;
        vx->pos++;
    }
    if (cap > 0) out[used] = '\0';
    return used > 0 ? VDF_STRING : VDF_BAD;
}

static bool vdf_parse_object(vdf_lexer *vx, int depth, sm_path_list *out) {
    if (depth > 16) return false;
    while (true) {
        vdf_tok_kind k = vdf_next(vx, vx->key, sizeof(vx->key));
        if (k == VDF_EOF) return false;
        if (k == VDF_CLOSE) return true;
        if (k != VDF_STRING) return false;

        bool is_path = (strcmp(vx->key, "path") == 0);
        vdf_tok_kind v = vdf_next(vx, vx->value, sizeof(vx->value));
        if (v == VDF_OPEN) {
            if (!vdf_parse_object(vx, depth + 1, out)) return false;
            continue;
        }
        if (v == VDF_EOF || v == VDF_CLOSE) return false;
        if (v != VDF_STRING) return false;

        if (is_path && vx->value[0] != '\0') {
            if (!path_list_push(out, sm_xstrdup(vx->value))) return false;
        }
    }
}

sm_err sm_steam_read_library_folders(const char *vdf_path, sm_path_list *out) {
    if (!vdf_path || !out) return SM_ERR_IO;

    uint8_t *buf = nullptr;
    size_t len = 0;
    sm_err err = sm_fs_read_file(vdf_path, 2u * 1024u * 1024u, true,
                                 SM_ERR_GAME_NOT_FOUND, &buf, &len, nullptr);
    if (err != SM_OK) return err;

    vdf_lexer *vx = (vdf_lexer *)calloc(1, sizeof(*vx));
    if (!vx) {
        free(buf);
        return SM_ERR_NOMEM;
    }
    vx->data = (const char *)buf;
    vx->len = len;
    if (len >= 3 && buf[0] == 0xEF && buf[1] == 0xBB && buf[2] == 0xBF) {
        vx->pos = 3;
    }

    vdf_tok_kind k = vdf_next(vx, vx->key, sizeof(vx->key));
    if (k == VDF_STRING) k = vdf_next(vx, vx->key, sizeof(vx->key));
    bool ok = (k == VDF_OPEN) && vdf_parse_object(vx, 0, out);
    free(vx);
    free(buf);
    return ok ? SM_OK : SM_ERR_GAME_PARSE;
}

#ifdef _WIN32

static bool seen_has_path_win(const sm_path_list *seen, const char *p) {
    for (size_t i = 0; i < seen->count; i++) {
        if (sm_paths_equal_win(seen->items[i], p)) return true;
    }
    return false;
}

static char *reg_read_utf8(HKEY root, const wchar_t *subkey, const wchar_t *value) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subkey, 0, KEY_READ, &key) != ERROR_SUCCESS) return nullptr;
    DWORD size = 0, type = 0;
    LONG rc = RegQueryValueExW(key, value, nullptr, &type, nullptr, &size);
    if (rc != ERROR_SUCCESS || type != REG_SZ || size == 0) {
        RegCloseKey(key);
        return nullptr;
    }
    size_t nchars = size / sizeof(wchar_t) + 1;
    wchar_t *buf = (wchar_t *)calloc(nchars, sizeof(wchar_t));
    if (!buf) {
        RegCloseKey(key);
        return nullptr;
    }
    rc = RegQueryValueExW(key, value, nullptr, &type, (LPBYTE)buf, &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS || type != REG_SZ) {
        free(buf);
        return nullptr;
    }
    char *out = sm_wide_to_utf8(buf);
    free(buf);
    return out;
}

static void roots_add_unique(sm_path_list *roots, char *owned) {
    if (!owned) return;
    if (owned[0] == '\0' || seen_has_path_win(roots, owned)) {
        free(owned);
        return;
    }
    path_list_push(roots, owned);
}

sm_path_list sm_steam_roots(void) {
    sm_path_list roots = {0};

    roots_add_unique(&roots, sm_fs_getenv_utf8("SM_STEAM_ROOT"));

    char *p = reg_read_utf8(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath");
    roots_add_unique(&roots, p);

    p = reg_read_utf8(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath");
    roots_add_unique(&roots, p);

    p = reg_read_utf8(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath");
    roots_add_unique(&roots, p);

    char *pf = sm_fs_getenv_utf8("ProgramFiles(x86)");
    if (pf && pf[0] != '\0') {
        roots_add_unique(&roots, sm_join_path(pf, "Steam"));
    }
    free(pf);
    return roots;
}

static void add_existing_dir_win(sm_path_list *out, sm_path_list *seen, const char *path) {
    if (!sm_fs_is_dir(path)) return;
    if (seen_has_path_win(seen, path)) return;
    path_list_push(seen, sm_xstrdup(path));
    path_list_push(out, sm_xstrdup(path));
}

sm_path_list sm_steam_libraries(void) {
    sm_path_list roots = sm_steam_roots();
    sm_path_list out = {0};
    sm_path_list seen = {0};

    for (size_t i = 0; i < roots.count; i++) {
        add_existing_dir_win(&out, &seen, roots.items[i]);
        char *vdf = sm_join_path(roots.items[i], "steamapps\\libraryfolders.vdf");
        if (!vdf) continue;
        sm_path_list parsed = {0};
        if (sm_steam_read_library_folders(vdf, &parsed) == SM_OK) {
            for (size_t j = 0; j < parsed.count; j++) {
                add_existing_dir_win(&out, &seen, parsed.items[j]);
            }
        }
        sm_path_list_free(&parsed);
        free(vdf);
    }

    sm_path_list_free(&roots);
    sm_path_list_free(&seen);
    if (out.count > 1) qsort(out.items, out.count, sizeof(char *), cmp_str_ptr);
    return out;
}

sm_path_list sm_steam_find_game_files_in(const char *const *libraries, size_t n_libraries) {
    sm_path_list out = {0};
    sm_path_list seen = {0};
    const char *suffix =
        "steamapps\\common\\Scrap Mechanic\\Survival\\Scripts\\game\\survival_items.lua";

    for (size_t i = 0; i < n_libraries; i++) {
        char *path = sm_join_path(libraries[i], suffix);
        if (!path) continue;
        if (sm_fs_is_reg_file(path) && !seen_has_path_win(&seen, path)) {
            path_list_push(&seen, sm_xstrdup(path));
            path_list_push(&out, path);
        } else {
            free(path);
        }
    }
    sm_path_list_free(&seen);
    if (out.count > 1) qsort(out.items, out.count, sizeof(char *), cmp_str_ptr);
    return out;
}

sm_path_list sm_steam_user_dirs(void) {
    sm_path_list out = {0};
    char *appdata = sm_fs_getenv_utf8("APPDATA");
    if (appdata && appdata[0] != '\0') {
        size_t n = strlen(appdata) + 64;
        char *p = (char *)malloc(n);
        if (p) {
            snprintf(p, n, "%s\\Axolot Games\\Scrap Mechanic\\User", appdata);
            path_list_push(&out, p);
        }
    }
    free(appdata);
    return out;
}

sm_path_list sm_steam_find_unlock_files_in(const char *const *dirs, size_t n_dirs) {
    sm_path_list out = {0};
    sm_path_list seen = {0};
    for (size_t i = 0; i < n_dirs; i++) {
        char *pat = sm_join_path(dirs[i], "User_*");
        if (!pat) continue;
        wchar_t *wpat = sm_utf8_to_wide(pat);
        free(pat);
        if (!wpat) continue;

        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(wpat, &fd);
        free(wpat);
        if (h == INVALID_HANDLE_VALUE) continue;

        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            char *name = sm_wide_to_utf8(fd.cFileName);
            if (!name) continue;
            if (strncmp(name, "User_", 5) == 0 && name[5] != '\0') {
                char *udir = sm_join_path(dirs[i], name);
                if (udir) {
                    char *fp = sm_join_path(udir, "unlock");
                    free(udir);
                    if (fp && sm_fs_is_reg_file(fp) && !seen_has_path_win(&seen, fp)) {
                        path_list_push(&seen, sm_xstrdup(fp));
                        path_list_push(&out, fp);
                    } else {
                        free(fp);
                    }
                }
            }
            free(name);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    sm_path_list_free(&seen);
    if (out.count > 1) qsort(out.items, out.count, sizeof(char *), cmp_str_ptr);
    return out;
}

char *sm_steam_default_dir(void) {
    sm_path_list dirs = sm_steam_user_dirs();
    for (size_t i = 0; i < dirs.count; i++) {
        if (sm_fs_is_dir(dirs.items[i])) {
            char *res = sm_xstrdup(dirs.items[i]);
            sm_path_list_free(&dirs);
            return res;
        }
    }
    if (dirs.count > 0) {
        sm_mkdir_p(dirs.items[0]);
        char *res = sm_xstrdup(dirs.items[0]);
        sm_path_list_free(&dirs);
        return res;
    }
    sm_path_list_free(&dirs);
    char *prof = sm_fs_getenv_utf8("USERPROFILE");
    if (prof && prof[0] != '\0') return prof;
    free(prof);
    return sm_xstrdup(".");
}

#else /* POSIX / Linux */

typedef struct {
    dev_t dev;
    ino_t ino;
} file_id;

typedef struct {
    file_id *items;
    size_t count;
    size_t cap;
} file_id_set;

/* Returns 1 if inserted, 0 if already present, -1 on OOM. */
static int file_id_insert(file_id_set *set, const struct stat *st) {
    for (size_t i = 0; i < set->count; i++) {
        if (set->items[i].dev == st->st_dev && set->items[i].ino == st->st_ino) {
            return 0;
        }
    }
    if (set->count == set->cap) {
        size_t ncap = set->cap ? set->cap * 2 : 16;
        file_id *ni = (file_id *)realloc(set->items, ncap * sizeof(file_id));
        if (!ni) return -1;
        set->items = ni;
        set->cap = ncap;
    }
    set->items[set->count].dev = st->st_dev;
    set->items[set->count].ino = st->st_ino;
    set->count++;
    return 1;
}

static bool seen_has_str(const sm_path_list *seen, const char *p) {
    for (size_t i = 0; i < seen->count; i++) {
        if (strcmp(seen->items[i], p) == 0) return true;
    }
    return false;
}

static void roots_add_unique(sm_path_list *roots, char *owned) {
    if (!owned) return;
    if (owned[0] == '\0' || seen_has_str(roots, owned)) {
        free(owned);
        return;
    }
    path_list_push(roots, owned);
}

static char *library_root_from_compat(const char *compat) {
    static const char needle[] = "/steamapps";
    const size_t nlen = sizeof(needle) - 1;
    const char *last = nullptr;
    const char *p = compat;
    while ((p = strstr(p, needle)) != nullptr) {
        if (p[nlen] == '/' || p[nlen] == '\0') {
            last = p;
        }
        p++;
    }
    if (!last || last == compat) return nullptr;
    size_t len = (size_t)(last - compat);
    char *out = (char *)malloc(len + 1);
    if (!out) return nullptr;
    memcpy(out, compat, len);
    out[len] = '\0';
    return out;
}

sm_path_list sm_steam_roots(void) {
    sm_path_list roots = {0};

    const char *env_root = getenv("SM_STEAM_ROOT");
    if (env_root && env_root[0] != '\0') roots_add_unique(&roots, sm_xstrdup(env_root));

    const char *compat = getenv("STEAM_COMPAT_DATA_PATH");
    if (compat && compat[0] != '\0') {
        roots_add_unique(&roots, library_root_from_compat(compat));
    }

    const char *home = getenv("HOME");
    if (home && home[0] != '\0') {
        static const char *const REL_ROOTS[] = {
            ".local/share/Steam",
            ".steam/steam",
            ".steam/debian-installation",
            ".steam/root",
            "snap/steam/common/.local/share/Steam",
            ".var/app/com.valvesoftware.Steam/data/Steam",
        };
        for (size_t i = 0; i < sizeof(REL_ROOTS) / sizeof(REL_ROOTS[0]); i++) {
            roots_add_unique(&roots, sm_join_path(home, REL_ROOTS[i]));
        }
    }
    return roots;
}

static void add_existing_dir_posix(sm_path_list *out, file_id_set *seen,
                                   sm_path_list *seen_strs, const char *path) {
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) return;
    if (file_id_insert(seen, &st) != 1) return;
    if (seen_has_str(seen_strs, path)) return;
    path_list_push(seen_strs, sm_xstrdup(path));
    path_list_push(out, sm_xstrdup(path));
}

sm_path_list sm_steam_libraries(void) {
    sm_path_list roots = sm_steam_roots();
    sm_path_list out = {0};
    sm_path_list seen_strs = {0};
    file_id_set seen_dirs = {0};

    for (size_t i = 0; i < roots.count; i++) {
        add_existing_dir_posix(&out, &seen_dirs, &seen_strs, roots.items[i]);
        char *vdf = sm_join_path(roots.items[i], "steamapps/libraryfolders.vdf");
        if (!vdf) continue;
        if (sm_fs_is_reg_file(vdf)) {
            sm_path_list parsed = {0};
            if (sm_steam_read_library_folders(vdf, &parsed) == SM_OK) {
                for (size_t j = 0; j < parsed.count; j++) {
                    add_existing_dir_posix(&out, &seen_dirs, &seen_strs, parsed.items[j]);
                }
            }
            sm_path_list_free(&parsed);
        }
        free(vdf);
    }

    sm_path_list_free(&roots);
    sm_path_list_free(&seen_strs);
    free(seen_dirs.items);
    if (out.count > 1) qsort(out.items, out.count, sizeof(char *), cmp_str_ptr);
    return out;
}

sm_path_list sm_steam_find_game_files_in(const char *const *libraries, size_t n_libraries) {
    sm_path_list out = {0};
    file_id_set seen = {0};
    const char *suffix =
        "steamapps/common/Scrap Mechanic/Survival/Scripts/game/survival_items.lua";

    for (size_t i = 0; i < n_libraries; i++) {
        char *path = sm_join_path(libraries[i], suffix);
        if (!path) continue;
        struct stat st;
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode) && file_id_insert(&seen, &st) == 1) {
            path_list_push(&out, path);
        } else {
            free(path);
        }
    }
    free(seen.items);
    if (out.count > 1) qsort(out.items, out.count, sizeof(char *), cmp_str_ptr);
    return out;
}

static char *make_proton_user_dir(const char *steam_library) {
    const char *suffix =
        "steamapps/compatdata/" SM_STEAM_APP_ID
        "/pfx/drive_c/users/steamuser/AppData/Roaming/Axolot Games/Scrap Mechanic/User";
    return sm_join_path(steam_library, suffix);
}

static void add_candidate(sm_path_list *existing, sm_path_list *rest,
                          file_id_set *seen_dirs, sm_path_list *seen_strs,
                          char *path) {
    if (!path) return;
    if (seen_has_str(seen_strs, path)) {
        free(path);
        return;
    }
    struct stat st;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        if (file_id_insert(seen_dirs, &st) != 1) {
            free(path);
            return;
        }
        path_list_push(seen_strs, sm_xstrdup(path));
        path_list_push(existing, path);
    } else {
        path_list_push(seen_strs, sm_xstrdup(path));
        path_list_push(rest, path);
    }
}

sm_path_list sm_steam_user_dirs(void) {
    sm_path_list existing = {0};
    sm_path_list rest = {0};
    sm_path_list seen_strs = {0};
    file_id_set seen_dirs = {0};

    const char *compat = getenv("STEAM_COMPAT_DATA_PATH");
    if (compat && compat[0] != '\0') {
        add_candidate(&existing, &rest, &seen_dirs, &seen_strs,
            sm_join_path(compat, "pfx/drive_c/users/steamuser/AppData/Roaming/Axolot Games/Scrap Mechanic/User"));
    }

    sm_path_list libraries = sm_steam_libraries();
    for (size_t i = 0; i < libraries.count; i++) {
        add_candidate(&existing, &rest, &seen_dirs, &seen_strs,
                      make_proton_user_dir(libraries.items[i]));
    }
    sm_path_list_free(&libraries);

    const char *home = getenv("HOME");
    if (home && home[0] != '\0') {
        add_candidate(&existing, &rest, &seen_dirs, &seen_strs,
                      sm_join_path(home, ".local/share/Axolot Games/Scrap Mechanic/User"));
    }

    for (size_t i = 0; i < rest.count; i++) {
        path_list_push(&existing, rest.items[i]);
        rest.items[i] = nullptr;
    }
    free(rest.items);
    free(seen_dirs.items);
    sm_path_list_free(&seen_strs);
    return existing;
}

sm_path_list sm_steam_find_unlock_files_in(const char *const *dirs, size_t n_dirs) {
    sm_path_list out = {0};
    file_id_set seen = {0};

    for (size_t i = 0; i < n_dirs; i++) {
        DIR *dp = opendir(dirs[i]);
        if (!dp) continue;
        struct dirent *ent;
        while ((ent = readdir(dp)) != nullptr) {
            const char *name = ent->d_name;
            if (strncmp(name, "User_", 5) != 0 || name[5] == '\0') continue;

            char *udir = sm_join_path(dirs[i], name);
            if (!udir) continue;
            struct stat dst;
            if (stat(udir, &dst) != 0 || !S_ISDIR(dst.st_mode)) {
                free(udir);
                continue;
            }
            char *fp = sm_join_path(udir, "unlock");
            free(udir);
            if (!fp) continue;

            struct stat fst;
            if (stat(fp, &fst) == 0 && S_ISREG(fst.st_mode) && file_id_insert(&seen, &fst) == 1) {
                path_list_push(&out, fp);
            } else {
                free(fp);
            }
        }
        closedir(dp);
    }
    free(seen.items);
    if (out.count > 1) qsort(out.items, out.count, sizeof(char *), cmp_str_ptr);
    return out;
}

char *sm_steam_default_dir(void) {
    sm_path_list dirs = sm_steam_user_dirs();
    for (size_t i = 0; i < dirs.count; i++) {
        if (sm_fs_is_dir(dirs.items[i])) {
            char *res = sm_xstrdup(dirs.items[i]);
            sm_path_list_free(&dirs);
            return res;
        }
    }
    sm_path_list_free(&dirs);
    const char *home = getenv("HOME");
    return sm_xstrdup((home && home[0] != '\0') ? home : ".");
}
#endif

sm_path_list sm_steam_find_game_files(void) {
    sm_path_list libraries = sm_steam_libraries();
    sm_path_list found = sm_steam_find_game_files_in(
        (const char *const *)libraries.items, libraries.count);
    sm_path_list_free(&libraries);
    return found;
}

sm_path_list sm_steam_find_unlock_files(void) {
    sm_path_list dirs = sm_steam_user_dirs();
    sm_path_list found = sm_steam_find_unlock_files_in(
        (const char *const *)dirs.items, dirs.count);
    sm_path_list_free(&dirs);
    return found;
}
