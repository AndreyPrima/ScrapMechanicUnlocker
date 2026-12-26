#include "steam.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

static char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = (char *)malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

static char *join_path(const char *a, const char *b) {
#ifdef _WIN32
    const char sep = '\\';
#else
    const char sep = '/';
#endif
    size_t la = strlen(a), lb = strlen(b);
    int need_sep = (la > 0 && a[la - 1] != '/' && a[la - 1] != '\\');
    char *out = (char *)malloc(la + (size_t)need_sep + lb + 1);
    if (!out) return NULL;
    memcpy(out, a, la);
    if (need_sep) out[la++] = sep;
    memcpy(out + la, b, lb);
    out[la + lb] = '\0';
    return out;
}

static int path_list_push(sm_path_list *list, char *owned) {
    if (!owned) return 0;
    if (list->count == list->cap) {
        size_t ncap = list->cap ? list->cap * 2 : 8;
        char **nitems = (char **)realloc(list->items, ncap * sizeof(char *));
        if (!nitems) {
            free(owned);
            return 0;
        }
        list->items = nitems;
        list->cap = ncap;
    }
    list->items[list->count++] = owned;
    return 1;
}

void sm_path_list_free(sm_path_list *list) {
    if (!list) return;
    for (size_t i = 0; i < list->count; i++) free(list->items[i]);
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->cap = 0;
}

static int cmp_str_ptr(const void *a, const void *b) {
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return strcmp(sa, sb);
}

#ifdef _WIN32
static wchar_t *utf8_to_wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (!w) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

static char *wide_to_utf8(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    char *s = (char *)malloc((size_t)n);
    if (!s) return NULL;
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}

static int is_dir(const char *path) {
    wchar_t *w = utf8_to_wide(path);
    if (!w) return 0;
    DWORD attr = GetFileAttributesW(w);
    free(w);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

static int is_reg_file(const char *path) {
    wchar_t *w = utf8_to_wide(path);
    if (!w) return 0;
    DWORD attr = GetFileAttributesW(w);
    free(w);
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

static void mkdir_p_win(const char *path) {
    if (!path || path[0] == '\0') return;
    if (strlen(path) <= 3) {
        wchar_t *w = utf8_to_wide(path);
        if (w) { CreateDirectoryW(w, NULL); free(w); }
        return;
    }
    char *copy = xstrdup(path);
    if (!copy) return;
    for (char *p = copy + 3; *p; p++) {
        if (*p == '\\' || *p == '/') {
            char c = *p;
            *p = '\0';
            wchar_t *w = utf8_to_wide(copy);
            if (w) { CreateDirectoryW(w, NULL); free(w); }
            *p = c;
        }
    }
    wchar_t *w = utf8_to_wide(copy);
    if (w) { CreateDirectoryW(w, NULL); free(w); }
    free(copy);
}

static int seen_has_str(sm_path_list *seen, const char *p) {
    for (size_t i = 0; i < seen->count; i++) {
        if (_stricmp(seen->items[i], p) == 0) return 1;
    }
    return 0;
}

static char *getenv_utf8(const char *name) {
    wchar_t *wn = utf8_to_wide(name);
    if (!wn) return NULL;
    DWORD need = GetEnvironmentVariableW(wn, NULL, 0);
    if (need == 0) { free(wn); return NULL; }
    wchar_t *buf = (wchar_t *)malloc((size_t)need * sizeof(wchar_t));
    if (!buf) { free(wn); return NULL; }
    GetEnvironmentVariableW(wn, buf, need);
    free(wn);
    char *out = wide_to_utf8(buf);
    free(buf);
    return out;
}

sm_path_list sm_steam_user_dirs(void) {
    sm_path_list out = {0};
    char *appdata = getenv_utf8("APPDATA");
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
        char *pat = join_path(dirs[i], "User_*");
        if (!pat) continue;
        wchar_t *wpat = utf8_to_wide(pat);
        free(pat);
        if (!wpat) continue;

        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(wpat, &fd);
        free(wpat);
        if (h == INVALID_HANDLE_VALUE) continue;

        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            char *name = wide_to_utf8(fd.cFileName);
            if (!name) continue;
            if (strncmp(name, "User_", 5) == 0 && name[5] != '\0') {
                char *udir = join_path(dirs[i], name);
                if (udir) {
                    char *fp = join_path(udir, "unlock");
                    free(udir);
                    if (fp && is_reg_file(fp) && !seen_has_str(&seen, fp)) {
                        path_list_push(&seen, xstrdup(fp));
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
        if (is_dir(dirs.items[i])) {
            char *res = xstrdup(dirs.items[i]);
            sm_path_list_free(&dirs);
            return res;
        }
    }
    if (dirs.count > 0) {
        mkdir_p_win(dirs.items[0]);
        char *res = xstrdup(dirs.items[0]);
        sm_path_list_free(&dirs);
        return res;
    }
    sm_path_list_free(&dirs);
    char *prof = getenv_utf8("USERPROFILE");
    if (prof && prof[0] != '\0') return prof;
    free(prof);
    return xstrdup(".");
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

static int file_id_insert(file_id_set *set, const struct stat *st) {
    for (size_t i = 0; i < set->count; i++) {
        if (set->items[i].dev == st->st_dev && set->items[i].ino == st->st_ino) {
            return 0; /* already seen */
        }
    }
    if (set->count == set->cap) {
        size_t ncap = set->cap ? set->cap * 2 : 16;
        file_id *ni = (file_id *)realloc(set->items, ncap * sizeof(file_id));
        if (!ni) return 1;
        set->items = ni;
        set->cap = ncap;
    }
    set->items[set->count].dev = st->st_dev;
    set->items[set->count].ino = st->st_ino;
    set->count++;
    return 1;
}

static int is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static char *make_proton_user_dir(const char *steam_root) {
    const char *suffix =
        "steamapps/compatdata/" SM_STEAM_APP_ID
        "/pfx/drive_c/users/steamuser/AppData/Roaming/Axolot Games/Scrap Mechanic/User";
    return join_path(steam_root, suffix);
}

static void add_candidate(sm_path_list *existing, sm_path_list *rest,
                          file_id_set *seen_dirs, sm_path_list *seen_strs,
                          char *path) {
    if (!path) return;
    for (size_t i = 0; i < seen_strs->count; i++) {
        if (strcmp(seen_strs->items[i], path) == 0) {
            free(path);
            return;
        }
    }
    struct stat st;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        if (!file_id_insert(seen_dirs, &st)) {
            free(path);
            return; /* symlink alias to an already-added dir */
        }
        path_list_push(seen_strs, xstrdup(path));
        path_list_push(existing, path);
    } else {
        path_list_push(seen_strs, xstrdup(path));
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
            join_path(compat, "pfx/drive_c/users/steamuser/AppData/Roaming/Axolot Games/Scrap Mechanic/User"));
        char *root_guess = join_path(compat, "../..");
        if (root_guess) {
            add_candidate(&existing, &rest, &seen_dirs, &seen_strs,
                          make_proton_user_dir(root_guess));
            free(root_guess);
        }
    }

    const char *home = getenv("HOME");
    if (home && home[0] != '\0') {
        static const char *const REL_ROOTS[] = {
            ".steam/steam",
            ".steam/debian-installation",
            ".local/share/Steam",
            ".steam/root",
            "snap/steam/common/.local/share/Steam",
            ".var/app/com.valvesoftware.Steam/data/Steam",
        };
        for (size_t i = 0; i < sizeof(REL_ROOTS) / sizeof(REL_ROOTS[0]); i++) {
            char *root = join_path(home, REL_ROOTS[i]);
            if (root) {
                add_candidate(&existing, &rest, &seen_dirs, &seen_strs,
                              make_proton_user_dir(root));
                free(root);
            }
        }
        add_candidate(&existing, &rest, &seen_dirs, &seen_strs,
                      join_path(home, ".local/share/Axolot Games/Scrap Mechanic/User"));
    }

    for (size_t i = 0; i < rest.count; i++) {
        path_list_push(&existing, rest.items[i]);
        rest.items[i] = NULL;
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
        while ((ent = readdir(dp)) != NULL) {
            const char *name = ent->d_name;
            if (strncmp(name, "User_", 5) != 0 || name[5] == '\0') continue;

            char *udir = join_path(dirs[i], name);
            if (!udir) continue;
            struct stat dst;
            if (stat(udir, &dst) != 0 || !S_ISDIR(dst.st_mode)) {
                free(udir);
                continue;
            }
            char *fp = join_path(udir, "unlock");
            free(udir);
            if (!fp) continue;

            struct stat fst;
            if (stat(fp, &fst) == 0 && !S_ISDIR(fst.st_mode) && file_id_insert(&seen, &fst)) {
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
        if (is_dir(dirs.items[i])) {
            char *res = xstrdup(dirs.items[i]);
            sm_path_list_free(&dirs);
            return res;
        }
    }
    sm_path_list_free(&dirs);
    const char *home = getenv("HOME");
    return xstrdup((home && home[0] != '\0') ? home : ".");
}
#endif

sm_path_list sm_steam_find_unlock_files(void) {
    sm_path_list dirs = sm_steam_user_dirs();
    sm_path_list found = sm_steam_find_unlock_files_in((const char *const *)dirs.items, dirs.count);
    sm_path_list_free(&dirs);
    return found;
}
