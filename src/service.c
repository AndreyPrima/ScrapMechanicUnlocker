#include "service.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <io.h>
#include <sys/stat.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#define SM_MAX_FILE_SIZE (16u * 1024u * 1024u)

static char *make_bak_path(const char *path) {
    size_t n = strlen(path);
    char *bak = (char *)malloc(n + 5);
    if (!bak) return NULL;
    memcpy(bak, path, n);
    memcpy(bak + n, ".bak", 5);
    return bak;
}

static char *parent_dir_of(const char *path) {
    size_t len = strlen(path);
    while (len > 0 && path[len - 1] != '/' && path[len - 1] != '\\') {
        len--;
    }
    if (len == 0) {
        char *dot = (char *)malloc(2);
        if (dot) { dot[0] = '.'; dot[1] = '\0'; }
        return dot;
    }
    while (len > 1 && (path[len - 1] == '/' || path[len - 1] == '\\')) {
#ifdef _WIN32
        if (len == 3 && path[1] == ':') break;
#endif
        len--;
    }
    char *dir = (char *)malloc(len + 1);
    if (!dir) return NULL;
    memcpy(dir, path, len);
    dir[len] = '\0';
    return dir;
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


static int file_exists_win(const char *path) {
    wchar_t *w = utf8_to_wide(path);
    if (!w) return 0;
    DWORD attr = GetFileAttributesW(w);
    free(w);
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

int sm_service_has_backup(const char *path) {
    char *bak = make_bak_path(path);
    if (!bak) return 0;
    int ok = file_exists_win(bak);
    free(bak);
    return ok;
}

int64_t sm_service_mtime_ns(const char *path) {
    wchar_t *w = utf8_to_wide(path);
    if (!w) return 0;
    WIN32_FILE_ATTRIBUTE_DATA data;
    int ok = GetFileAttributesExW(w, GetFileExInfoStandard, &data);
    free(w);
    if (!ok) return 0;
    ULARGE_INTEGER ui;
    ui.LowPart = data.ftLastWriteTime.dwLowDateTime;
    ui.HighPart = data.ftLastWriteTime.dwHighDateTime;
    return (int64_t)ui.QuadPart;
}

static sm_err read_file_all(const char *path, uint8_t **out_buf, size_t *out_len) {
    *out_buf = NULL;
    *out_len = 0;
    wchar_t *w = utf8_to_wide(path);
    if (!w) return SM_ERR_NOMEM;
    FILE *fp = _wfopen(w, L"rb");
    free(w);
    if (!fp) return SM_ERR_IO;

    struct _stat64 st;
    if (_fstat64(_fileno(fp), &st) != 0 || st.st_size < 0 || (uint64_t)st.st_size > SM_MAX_FILE_SIZE) {
        fclose(fp);
        return SM_ERR_IO;
    }
    size_t sz = (size_t)st.st_size;
    uint8_t *buf = (uint8_t *)malloc(sz ? sz : 1);
    if (!buf) {
        fclose(fp);
        return SM_ERR_NOMEM;
    }
    size_t got = sz ? fread(buf, 1, sz, fp) : 0;
    int f_err = ferror(fp);
    fclose(fp);
    if (f_err || got != sz) {
        free(buf);
        return SM_ERR_IO;
    }
    *out_buf = buf;
    *out_len = sz;
    return SM_OK;
}

static sm_err write_temp_and_move(const char *dst, const uint8_t *data, size_t len, int replace) {
    char *dir = parent_dir_of(dst);
    if (!dir) return SM_ERR_NOMEM;
    wchar_t *wdir = utf8_to_wide(dir);
    free(dir);
    if (!wdir) return SM_ERR_NOMEM;

    wchar_t wtmp[MAX_PATH];
    if (GetTempFileNameW(wdir, L"smu", 0, wtmp) == 0) {
        free(wdir);
        return SM_ERR_IO;
    }
    free(wdir);

    FILE *fp = _wfopen(wtmp, L"wb");
    if (!fp) {
        DeleteFileW(wtmp);
        return SM_ERR_IO;
    }
    size_t written = len ? fwrite(data, 1, len, fp) : 0;
    int ok = (written == len) && (fflush(fp) == 0) && (_commit(_fileno(fp)) == 0);
    if (fclose(fp) != 0) ok = 0;
    if (!ok) {
        DeleteFileW(wtmp);
        return SM_ERR_IO;
    }

    wchar_t *wdst = utf8_to_wide(dst);
    if (!wdst) {
        DeleteFileW(wtmp);
        return SM_ERR_NOMEM;
    }
    DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
    BOOL moved = MoveFileExW(wtmp, wdst, flags);
    DWORD werr = moved ? 0 : GetLastError();
    free(wdst);
    if (!moved) {
        DeleteFileW(wtmp);
        if (!replace && (werr == ERROR_ALREADY_EXISTS || werr == ERROR_FILE_EXISTS)) {
            return SM_OK;
        }
        return SM_ERR_IO;
    }
    return SM_OK;
}

static sm_err write_backup_once(const char *path) {
    char *bak = make_bak_path(path);
    if (!bak) return SM_ERR_NOMEM;
    if (file_exists_win(bak)) {
        free(bak);
        return SM_OK;
    }
    uint8_t *orig = NULL;
    size_t orig_len = 0;
    sm_err err = read_file_all(path, &orig, &orig_len);
    if (err == SM_OK) {
        err = write_temp_and_move(bak, orig, orig_len, 0);
    }
    free(orig);
    free(bak);
    return err;
}

static sm_err write_atomic(const char *path, const uint8_t *data, size_t len, unsigned mode) {
    (void)mode;
    return write_temp_and_move(path, data, len, 1);
}

static unsigned file_mode_or_default(const char *path) {
    (void)path;
    return 0644u;
}

#else /* POSIX / Linux */

int sm_service_has_backup(const char *path) {
    char *bak = make_bak_path(path);
    if (!bak) return 0;
    struct stat st;
    int ok = (stat(bak, &st) == 0 && !S_ISDIR(st.st_mode));
    free(bak);
    return ok;
}

int64_t sm_service_mtime_ns(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    return (int64_t)st.st_mtim.tv_sec * 1000000000LL + (int64_t)st.st_mtim.tv_nsec;
}

static unsigned file_mode_or_default(const char *path) {
    struct stat st;
    if (stat(path, &st) == 0) {
        return (unsigned)(st.st_mode & 0777);
    }
    return 0644u;
}

static sm_err read_file_all_fd(int fd, uint8_t **out_buf, size_t *out_len, unsigned *out_mode) {
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size < 0 || (uint64_t)st.st_size > SM_MAX_FILE_SIZE) {
        return SM_ERR_IO;
    }
    size_t sz = (size_t)st.st_size;
    uint8_t *buf = (uint8_t *)malloc(sz ? sz : 1);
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
    *out_buf = buf;
    *out_len = sz;
    if (out_mode) *out_mode = (unsigned)(st.st_mode & 0777);
    return SM_OK;
}

static sm_err read_file_all(const char *path, uint8_t **out_buf, size_t *out_len) {
    *out_buf = NULL;
    *out_len = 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return SM_ERR_IO;
    sm_err err = read_file_all_fd(fd, out_buf, out_len, NULL);
    close(fd);
    return err;
}

static int write_all_fd(int fd, const uint8_t *data, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, data + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        off += (size_t)n;
    }
    return 0;
}

static void sync_parent_dir(const char *path) {
    char *dir = parent_dir_of(path);
    if (!dir) return;
    int dfd = open(dir, O_RDONLY);
    free(dir);
    if (dfd >= 0) {
        (void)fsync(dfd);
        close(dfd);
    }
}

static sm_err write_temp_file(const char *dst, const uint8_t *data, size_t len,
                              unsigned mode, char **out_tmp) {
    char *dir = parent_dir_of(dst);
    if (!dir) return SM_ERR_NOMEM;
    size_t dlen = strlen(dir);
    char *tmpl = (char *)malloc(dlen + 20);
    if (!tmpl) {
        free(dir);
        return SM_ERR_NOMEM;
    }
    snprintf(tmpl, dlen + 20, "%s/.unlock-XXXXXX", dir);
    free(dir);

    int fd = mkstemp(tmpl);
    if (fd < 0) {
        free(tmpl);
        return SM_ERR_IO;
    }
    if (write_all_fd(fd, data, len) != 0 ||
        fchmod(fd, (mode_t)mode) != 0 ||
        fsync(fd) != 0) {
        close(fd);
        unlink(tmpl);
        free(tmpl);
        return SM_ERR_IO;
    }
    if (close(fd) != 0) {
        unlink(tmpl);
        free(tmpl);
        return SM_ERR_IO;
    }
    *out_tmp = tmpl;
    return SM_OK;
}

static sm_err write_atomic(const char *path, const uint8_t *data, size_t len, unsigned mode) {
    char *tmp = NULL;
    sm_err err = write_temp_file(path, data, len, mode, &tmp);
    if (err != SM_OK) return err;
    if (rename(tmp, path) != 0) {
        unlink(tmp);
        free(tmp);
        return SM_ERR_IO;
    }
    free(tmp);
    sync_parent_dir(path);
    return SM_OK;
}

static sm_err write_backup_once(const char *path) {
    char *bak = make_bak_path(path);
    if (!bak) return SM_ERR_NOMEM;

    struct stat st;
    if (stat(bak, &st) == 0) {
        free(bak);
        return SM_OK;
    }

    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        free(bak);
        return SM_ERR_IO;
    }
    uint8_t *orig = NULL;
    size_t orig_len = 0;
    unsigned mode = 0644u;
    sm_err err = read_file_all_fd(fd, &orig, &orig_len, &mode);
    close(fd);
    if (err != SM_OK) {
        free(bak);
        return err;
    }

    char *tmp = NULL;
    err = write_temp_file(bak, orig, orig_len, mode, &tmp);
    if (err == SM_OK) {
        if (link(tmp, bak) == 0) {
            unlink(tmp);
            sync_parent_dir(bak);
        } else if (errno == EEXIST) {
            unlink(tmp);
            err = SM_OK;
        } else if (errno == EPERM || errno == ENOTSUP || errno == ENOSYS || errno == EXDEV) {
            /* Filesystem does not support hardlinks: create exclusively without overwriting. */
            unlink(tmp);
            int bfd = open(bak, O_WRONLY | O_CREAT | O_EXCL, (mode_t)mode);
            if (bfd >= 0) {
                if (write_all_fd(bfd, orig, orig_len) != 0 ||
                    fchmod(bfd, (mode_t)mode) != 0 ||
                    fsync(bfd) != 0) {
                    close(bfd);
                    unlink(bak);
                    err = SM_ERR_IO;
                } else if (close(bfd) != 0) {
                    unlink(bak);
                    err = SM_ERR_IO;
                }
            } else if (errno == EEXIST) {
                err = SM_OK;
            } else {
                err = SM_ERR_IO;
            }
        } else {
            unlink(tmp);
            err = SM_ERR_IO;
        }
        free(tmp);
    }
    free(orig);
    free(bak);
    return err;
}

#endif

sm_err sm_service_inspect(const char *path, sm_result *out) {
    if (!path || !out) return SM_ERR_IO;
    memset(out, 0, sizeof(*out));
    out->total = SM_OUTFIT_COUNT;

    uint8_t *buf = NULL;
    size_t len = 0;
    sm_err err = read_file_all(path, &buf, &len);
    if (err != SM_OK) return err;

    size_t before = 0, missing = 0;
    err = sm_unlock_inspect_buf(buf, len, &before, &missing);
    free(buf);
    if (err != SM_OK) return err;

    err = sm_unlock_extract_steam_id(path, out->steam_id, sizeof(out->steam_id));
    if (err != SM_OK) return err;

    out->before = before;
    out->added = missing;
    out->after = (missing == 0) ? before : SM_OUTFIT_COUNT;
    out->has_backup = sm_service_has_backup(path);
    return SM_OK;
}

sm_err sm_service_unlock(const char *path, sm_result *out) {
    sm_result r;
    sm_err err = sm_service_inspect(path, &r);
    if (err != SM_OK) {
        if (out) *out = r;
        return err;
    }
    if (r.added == 0) {
        r.after = r.before;
        if (out) *out = r;
        return SM_OK;
    }

    uint8_t full[SM_UNLOCK_FULL_SIZE];
    err = sm_unlock_generate_full(r.steam_id, full);
    if (err != SM_OK) return err;

    err = write_backup_once(path);
    if (err != SM_OK) return err;

    unsigned mode = file_mode_or_default(path);
    err = write_atomic(path, full, sizeof(full), mode);
    if (err != SM_OK) return err;

    r.has_backup = 1;
    if (out) *out = r;
    return SM_OK;
}

sm_err sm_service_restore(const char *path, sm_result *out) {
    if (!path) return SM_ERR_IO;
    char *bak = make_bak_path(path);
    if (!bak) return SM_ERR_NOMEM;

    unsigned mode = file_mode_or_default(bak);
    uint8_t *data = NULL;
    size_t len = 0;
    sm_err err = read_file_all(bak, &data, &len);
    free(bak);
    if (err != SM_OK) return err;

    err = write_atomic(path, data, len, mode);
    free(data);
    if (err != SM_OK) return err;

    if (out) {
        return sm_service_inspect(path, out);
    }
    return SM_OK;
}
