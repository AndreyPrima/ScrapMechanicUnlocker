#include "fs_util.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <io.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

char *sm_xstrdup(const char *s) {
    if (!s) return nullptr;
    size_t n = strlen(s) + 1;
    char *p = (char *)malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

void sm_copy_text(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

void sm_trim_inplace(char *s) {
    if (!s) return;
    size_t start = 0;
    while (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n') {
        start++;
    }
    if (start > 0) memmove(s, s + start, strlen(s + start) + 1);
    size_t len = strlen(s);
    while (len > 0 &&
           (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
}

char *sm_join_path(const char *a, const char *b) {
    if (!a || !b) return nullptr;
#ifdef _WIN32
    const char sep = '\\';
#else
    const char sep = '/';
#endif
    size_t la = strlen(a);
    while (*b == '/' || *b == '\\') {
        if (la == 0) break;
        b++;
    }
    size_t lb = strlen(b);
    bool need_sep = la > 0 && lb > 0 && a[la - 1] != '/' && a[la - 1] != '\\';
    char *out = (char *)malloc(la + (need_sep ? 1u : 0u) + lb + 1);
    if (!out) return nullptr;
    memcpy(out, a, la);
    size_t pos = la;
    if (need_sep) out[pos++] = sep;
    memcpy(out + pos, b, lb);
    out[pos + lb] = '\0';
#ifdef _WIN32
    for (size_t i = pos; i < pos + lb; i++) {
        if (out[i] == '/') out[i] = '\\';
    }
#endif
    return out;
}

char *sm_parent_dir_of(const char *path) {
    if (!path || path[0] == '\0') return sm_xstrdup(".");
    size_t len = strlen(path);
    while (len > 0 && path[len - 1] != '/' && path[len - 1] != '\\') {
        len--;
    }
    if (len == 0) {
#ifdef _WIN32
        if (((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) &&
            path[1] == ':') {
            char drv[4] = { path[0], ':', '.', '\0' };
            return sm_xstrdup(drv);
        }
#endif
        return sm_xstrdup(".");
    }
    while (len > 1 && (path[len - 1] == '/' || path[len - 1] == '\\')) {
#ifdef _WIN32
        if (len == 3 && path[1] == ':') break;
#endif
        len--;
    }
    char *dir = (char *)malloc(len + 1);
    if (!dir) return nullptr;
    memcpy(dir, path, len);
    dir[len] = '\0';
    return dir;
}

size_t sm_fs_pick_newest(const char *const *paths, size_t count) {
    if (!paths || count <= 1) return 0;
    size_t best = 0;
    int64_t best_mt = sm_fs_mtime_ns(paths[0]);
    for (size_t i = 1; i < count; i++) {
        int64_t mt = sm_fs_mtime_ns(paths[i]);
        if (mt > best_mt) {
            best_mt = mt;
            best = i;
        }
    }
    return best;
}

#ifdef _WIN32

wchar_t *sm_utf8_to_wide(const char *s) {
    if (!s) return nullptr;
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (n <= 0) return nullptr;
    wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (!w) return nullptr;
    if (MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) <= 0) {
        free(w);
        return nullptr;
    }
    return w;
}

char *sm_wide_to_utf8(const wchar_t *w) {
    if (!w) return nullptr;
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 0) return nullptr;
    char *s = (char *)malloc((size_t)n);
    if (!s) return nullptr;
    if (WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, nullptr, nullptr) <= 0) {
        free(s);
        return nullptr;
    }
    return s;
}

void sm_utf8_to_wide_buf(const char *src, wchar_t *dst, int cap) {
    if (!dst || cap <= 0) return;
    if (!src || src[0] == '\0') {
        dst[0] = L'\0';
        return;
    }
    if (MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, cap) <= 0) {
        dst[0] = L'\0';
    }
}

void sm_wide_to_utf8_buf(const wchar_t *src, char *dst, int cap) {
    if (!dst || cap <= 0) return;
    if (!src || src[0] == L'\0') {
        dst[0] = '\0';
        return;
    }
    if (WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, cap, nullptr, nullptr) <= 0) {
        dst[0] = '\0';
    }
}

char *sm_fs_getenv_utf8(const char *name) {
    if (!name || name[0] == '\0') return nullptr;
    wchar_t *wn = sm_utf8_to_wide(name);
    if (!wn) return nullptr;
    DWORD need = GetEnvironmentVariableW(wn, nullptr, 0);
    if (need == 0) {
        free(wn);
        return nullptr;
    }
    wchar_t *buf = (wchar_t *)malloc((size_t)need * sizeof(wchar_t));
    if (!buf) {
        free(wn);
        return nullptr;
    }
    DWORD got = GetEnvironmentVariableW(wn, buf, need);
    free(wn);
    if (got == 0 || got >= need) {
        free(buf);
        return nullptr;
    }
    char *out = sm_wide_to_utf8(buf);
    free(buf);
    return out;
}

static wchar_t *normalize_wide_path(const char *s, size_t *out_len) {
    *out_len = 0;
    wchar_t *w = sm_utf8_to_wide(s);
    if (!w) return nullptr;
    size_t len = wcslen(w);
    wchar_t *norm = (wchar_t *)malloc((len + 1) * sizeof(wchar_t));
    if (!norm) {
        free(w);
        return nullptr;
    }
    size_t pos = 0;
    bool unc = (len >= 2 && (w[0] == L'\\' || w[0] == L'/') && (w[1] == L'\\' || w[1] == L'/'));
    size_t i = 0;
    if (unc) {
        norm[pos++] = L'\\';
        norm[pos++] = L'\\';
        while (i < len && (w[i] == L'\\' || w[i] == L'/')) i++;
    }
    for (; i < len; i++) {
        wchar_t c = (w[i] == L'/') ? L'\\' : w[i];
        if (c == L'\\' && pos > 0 && norm[pos - 1] == L'\\') continue;
        norm[pos++] = c;
    }
    free(w);
    while (pos > 1 && norm[pos - 1] == L'\\') {
        if (pos == 3 && norm[1] == L':') break;
        if (unc && pos == 2) break;
        pos--;
    }
    norm[pos] = L'\0';
    *out_len = pos;
    return norm;
}

bool sm_paths_equal_win(const char *a, const char *b) {
    if (!a || !b) return false;
    size_t la = 0, lb = 0;
    wchar_t *na = normalize_wide_path(a, &la);
    wchar_t *nb = normalize_wide_path(b, &lb);
    bool eq = false;
    if (na && nb && la == lb) {
        eq = CompareStringOrdinal(na, (int)la, nb, (int)lb, TRUE) == CSTR_EQUAL;
    }
    free(na);
    free(nb);
    return eq;
}

void sm_mkdir_p(const char *path) {
    if (!path || path[0] == '\0') return;
    wchar_t *w = sm_utf8_to_wide(path);
    if (!w) return;
    size_t len = wcslen(w);
    for (size_t i = 0; i < len; i++) {
        if (w[i] == L'/') w[i] = L'\\';
    }
    size_t start = 0;
    if (len >= 2 && w[0] == L'\\' && w[1] == L'\\') {
        /* UNC path: skip \\server\share\ */
        size_t slashes = 0;
        for (start = 2; start < len; start++) {
            if (w[start] == L'\\') {
                slashes++;
                if (slashes == 2) {
                    start++;
                    break;
                }
            }
        }
    } else if (len >= 2 && w[1] == L':') {
        start = (len >= 3 && w[2] == L'\\') ? 3 : 2;
    } else if (w[0] == L'\\') {
        start = 1;
    }

    for (size_t i = start; i < len; i++) {
        if (w[i] == L'\\') {
            if (i == start) continue;
            w[i] = L'\0';
            CreateDirectoryW(w, nullptr);
            w[i] = L'\\';
        }
    }
    CreateDirectoryW(w, nullptr);
    free(w);
}

bool sm_fs_is_dir(const char *path) {
    if (!path || path[0] == '\0') return false;
    wchar_t *w = sm_utf8_to_wide(path);
    if (!w) return false;
    DWORD attr = GetFileAttributesW(w);
    free(w);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool sm_fs_is_reg_file(const char *path) {
    if (!path || path[0] == '\0') return false;
    wchar_t *w = sm_utf8_to_wide(path);
    if (!w) return false;
    DWORD attr = GetFileAttributesW(w);
    free(w);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

int64_t sm_fs_mtime_ns(const char *path) {
    if (!path || path[0] == '\0') return 0;
    wchar_t *w = sm_utf8_to_wide(path);
    if (!w) return 0;
    WIN32_FILE_ATTRIBUTE_DATA data;
    BOOL ok = GetFileAttributesExW(w, GetFileExInfoStandard, &data);
    free(w);
    if (!ok) return 0;
    ULARGE_INTEGER ui;
    ui.LowPart = data.ftLastWriteTime.dwLowDateTime;
    ui.HighPart = data.ftLastWriteTime.dwHighDateTime;
    return (int64_t)ui.QuadPart;
}

FILE *sm_fs_open_utf8(const char *path, const char *mode) {
    if (!path || !mode) return nullptr;
    wchar_t *w = sm_utf8_to_wide(path);
    wchar_t *wm = sm_utf8_to_wide(mode);
    FILE *fp = nullptr;
    if (w && wm) fp = _wfopen(w, wm);
    free(w);
    free(wm);
    return fp;
}

sm_err sm_fs_read_file(const char *path, size_t max_size,
                       bool nul_terminate, sm_err not_found_err,
                       uint8_t **out_data, size_t *out_len,
                       unsigned *out_mode) {
    *out_data = nullptr;
    *out_len = 0;
    if (out_mode) *out_mode = 0644u;
    if (!path || path[0] == '\0') return not_found_err;

    wchar_t *w = sm_utf8_to_wide(path);
    if (!w) return SM_ERR_NOMEM;
    FILE *fp = _wfopen(w, L"rb");
    int open_err = fp ? 0 : errno;
    free(w);
    if (!fp) {
        return (open_err == ENOENT || open_err == ENOTDIR) ? not_found_err : SM_ERR_IO;
    }

    struct _stat64 st;
    if (_fstat64(_fileno(fp), &st) != 0 ||
        (st.st_mode & _S_IFDIR) != 0 ||
        st.st_size < 0 ||
        (uint64_t)st.st_size > max_size) {
        fclose(fp);
        return SM_ERR_IO;
    }

    size_t sz = (size_t)st.st_size;
    size_t alloc_sz = nul_terminate ? (sz + 1u) : (sz ? sz : 1u);
    uint8_t *buf = (uint8_t *)malloc(alloc_sz);
    if (!buf) {
        fclose(fp);
        return SM_ERR_NOMEM;
    }
    size_t got = sz ? fread(buf, 1, sz, fp) : 0;
    bool bad = ferror(fp) != 0 || got != sz;
    fclose(fp);
    if (bad) {
        free(buf);
        return SM_ERR_IO;
    }
    if (nul_terminate) buf[sz] = '\0';
    *out_data = buf;
    *out_len = sz;
    return SM_OK;
}

HANDLE sm_fs_create_temp_win(const char *dir, wchar_t **out_path) {
    *out_path = nullptr;
    static volatile LONG g_seq = 0;
    DWORD pid = GetCurrentProcessId();
    ULONGLONG tick = GetTickCount64();

    for (int attempt = 0; attempt < 64; attempt++) {
        LONG seq = InterlockedIncrement(&g_seq);
        char name[96];
        snprintf(name, sizeof(name), "smu-%lu-%llu-%ld.tmp",
                 (unsigned long)pid, (unsigned long long)tick, (long)seq);
        char *joined = sm_join_path(dir, name);
        if (!joined) return INVALID_HANDLE_VALUE;
        wchar_t *wpath = sm_utf8_to_wide(joined);
        free(joined);
        if (!wpath) return INVALID_HANDLE_VALUE;

        HANDLE h = CreateFileW(wpath, GENERIC_WRITE, 0, nullptr,
                               CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            *out_path = wpath;
            return h;
        }
        DWORD err = GetLastError();
        free(wpath);
        if (err != ERROR_FILE_EXISTS && err != ERROR_ALREADY_EXISTS) {
            return INVALID_HANDLE_VALUE;
        }
    }
    return INVALID_HANDLE_VALUE;
}

#else /* POSIX */

void sm_mkdir_p(const char *path) {
    if (!path || path[0] == '\0') return;
    char *tmp = sm_xstrdup(path);
    if (!tmp) return;
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            (void)mkdir(tmp, 0700);
            *p = '/';
        }
    }
    (void)mkdir(tmp, 0700);
    free(tmp);
}

bool sm_fs_is_dir(const char *path) {
    if (!path || path[0] == '\0') return false;
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

bool sm_fs_is_reg_file(const char *path) {
    if (!path || path[0] == '\0') return false;
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

int64_t sm_fs_mtime_ns(const char *path) {
    if (!path || path[0] == '\0') return 0;
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    return (int64_t)st.st_mtim.tv_sec * 1000000000LL + (int64_t)st.st_mtim.tv_nsec;
}

FILE *sm_fs_open_utf8(const char *path, const char *mode) {
    if (!path || !mode) return nullptr;
    return fopen(path, mode);
}

sm_err sm_fs_read_fd_all(int fd, size_t max_size,
                         bool nul_terminate,
                         uint8_t **out_data, size_t *out_len,
                         unsigned *out_mode) {
    struct stat st;
    if (fstat(fd, &st) != 0 ||
        S_ISDIR(st.st_mode) ||
        st.st_size < 0 ||
        (uint64_t)st.st_size > max_size) {
        return SM_ERR_IO;
    }
    size_t sz = (size_t)st.st_size;
    size_t alloc_sz = nul_terminate ? (sz + 1u) : (sz ? sz : 1u);
    uint8_t *buf = (uint8_t *)malloc(alloc_sz);
    if (!buf) return SM_ERR_NOMEM;

    size_t off = 0;
    while (off < sz) {
        ssize_t n = read(fd, buf + off, sz - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            free(buf);
            return SM_ERR_IO;
        }
        if (n == 0) break;
        off += (size_t)n;
    }
    if (off != sz) {
        free(buf);
        return SM_ERR_IO;
    }
    if (nul_terminate) buf[sz] = '\0';
    *out_data = buf;
    *out_len = sz;
    if (out_mode) *out_mode = (unsigned)(st.st_mode & 0777);
    return SM_OK;
}

sm_err sm_fs_read_file(const char *path, size_t max_size,
                       bool nul_terminate, sm_err not_found_err,
                       uint8_t **out_data, size_t *out_len,
                       unsigned *out_mode) {
    *out_data = nullptr;
    *out_len = 0;
    if (!path || path[0] == '\0') return not_found_err;

    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        return (errno == ENOENT || errno == ENOTDIR) ? not_found_err : SM_ERR_IO;
    }
    sm_err err = sm_fs_read_fd_all(fd, max_size, nul_terminate, out_data, out_len, out_mode);
    close(fd);
    return err;
}

#endif
