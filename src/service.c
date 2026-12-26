#include "service.h"
#include "fs_util.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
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
    if (!bak) return nullptr;
    memcpy(bak, path, n);
    memcpy(bak + n, ".bak", 5);
    return bak;
}

bool sm_service_has_backup(const char *path) {
    if (!path) return false;
    char *bak = make_bak_path(path);
    if (!bak) return false;
    bool ok = sm_fs_is_reg_file(bak);
    free(bak);
    return ok;
}

int64_t sm_service_mtime_ns(const char *path) {
    return sm_fs_mtime_ns(path);
}

#ifdef _WIN32

static bool write_all_handle(HANDLE h, const uint8_t *data, size_t len) {
    size_t off = 0;
    while (off < len) {
        size_t remain = len - off;
        DWORD chunk = (remain > (size_t)0x40000000u) ? (DWORD)0x40000000u : (DWORD)remain;
        DWORD written = 0;
        if (!WriteFile(h, data + off, chunk, &written, nullptr) || written == 0) {
            return false;
        }
        off += (size_t)written;
    }
    return true;
}

static sm_err write_temp_and_move(const char *dst, const uint8_t *data, size_t len, bool replace) {
    char *dir = sm_parent_dir_of(dst);
    if (!dir) return SM_ERR_NOMEM;

    wchar_t *wtmp = nullptr;
    HANDLE h = sm_fs_create_temp_win(dir, &wtmp);
    free(dir);
    if (h == INVALID_HANDLE_VALUE) return SM_ERR_IO;

    bool ok = write_all_handle(h, data, len) && FlushFileBuffers(h);
    if (!CloseHandle(h)) ok = false;
    if (!ok) {
        DeleteFileW(wtmp);
        free(wtmp);
        return SM_ERR_IO;
    }

    wchar_t *wdst = sm_utf8_to_wide(dst);
    if (!wdst) {
        DeleteFileW(wtmp);
        free(wtmp);
        return SM_ERR_NOMEM;
    }
    DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
    BOOL moved = MoveFileExW(wtmp, wdst, flags);
    DWORD werr = moved ? 0 : GetLastError();
    free(wdst);
    if (!moved) {
        DeleteFileW(wtmp);
        free(wtmp);
        if (!replace && (werr == ERROR_ALREADY_EXISTS || werr == ERROR_FILE_EXISTS)) {
            return sm_fs_is_reg_file(dst) ? SM_OK : SM_ERR_IO;
        }
        return SM_ERR_IO;
    }
    free(wtmp);
    return SM_OK;
}

static sm_err write_backup_buf_once(const char *path, const uint8_t *orig,
                                    size_t orig_len, unsigned mode) {
    (void)mode;
    char *bak = make_bak_path(path);
    if (!bak) return SM_ERR_NOMEM;
    if (sm_fs_is_dir(bak)) {
        free(bak);
        return SM_ERR_IO;
    }
    if (sm_fs_is_reg_file(bak)) {
        free(bak);
        return SM_OK;
    }
    sm_err err = write_temp_and_move(bak, orig, orig_len, false);
    free(bak);
    return err;
}

static sm_err write_atomic(const char *path, const uint8_t *data, size_t len, unsigned mode) {
    (void)mode;
    return write_temp_and_move(path, data, len, true);
}

#else /* POSIX / Linux */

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
    char *dir = sm_parent_dir_of(path);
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
    char *dir = sm_parent_dir_of(dst);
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
    char *tmp = nullptr;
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

static sm_err write_backup_buf_once(const char *path, const uint8_t *orig,
                                    size_t orig_len, unsigned mode) {
    char *bak = make_bak_path(path);
    if (!bak) return SM_ERR_NOMEM;

    struct stat st;
    if (stat(bak, &st) == 0) {
        free(bak);
        return S_ISREG(st.st_mode) ? SM_OK : SM_ERR_IO;
    }

    char *tmp = nullptr;
    sm_err err = write_temp_file(bak, orig, orig_len, mode, &tmp);
    if (err == SM_OK) {
        if (link(tmp, bak) == 0) {
            unlink(tmp);
            sync_parent_dir(bak);
        } else if (errno == EEXIST) {
            unlink(tmp);
            err = sm_fs_is_reg_file(bak) ? SM_OK : SM_ERR_IO;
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
                } else {
                    sync_parent_dir(bak);
                }
            } else if (errno == EEXIST) {
                err = sm_fs_is_reg_file(bak) ? SM_OK : SM_ERR_IO;
            } else {
                err = SM_ERR_IO;
            }
        } else {
            unlink(tmp);
            err = SM_ERR_IO;
        }
        free(tmp);
    }
    free(bak);
    return err;
}

#endif

static sm_err inspect_buf_common(const char *path, const uint8_t *buf, size_t len,
                                 const sm_outfit_set *outfits, sm_result *out) {
    memset(out, 0, sizeof(*out));
    size_t total = sm_outfits_count(outfits);
    out->total = total;

    size_t before = 0, missing = 0;
    sm_err err = sm_unlock_inspect_buf(outfits, buf, len, &before, &missing);
    if (err != SM_OK) return err;

    err = sm_unlock_extract_steam_id(path, out->steam_id, sizeof(out->steam_id));
    if (err != SM_OK) return err;

    sm_err crc_err = sm_unlock_verify_crc(buf, len, out->steam_id);
    if (crc_err == SM_ERR_BAD_STEAM_ID) return crc_err;

    out->before = before;
    out->added = missing;
    out->after = (missing == 0) ? before : total;
    out->has_backup = sm_service_has_backup(path);
    out->crc_valid = (crc_err == SM_OK);
    return SM_OK;
}

sm_err sm_service_inspect(const char *path, const sm_outfit_set *outfits, sm_result *out) {
    if (!path || !out) return SM_ERR_IO;
    memset(out, 0, sizeof(*out));
    out->total = sm_outfits_count(outfits);

    uint8_t *buf = nullptr;
    size_t len = 0;
    sm_err err = sm_fs_read_file(path, SM_MAX_FILE_SIZE, false,
                                 SM_ERR_IO, &buf, &len, nullptr);
    if (err != SM_OK) return err;

    err = inspect_buf_common(path, buf, len, outfits, out);
    free(buf);
    return err;
}

sm_err sm_service_presence(const char *path, const sm_outfit_set *outfits,
                           bool **out_flags, size_t *out_count) {
    if (out_flags) *out_flags = nullptr;
    if (out_count) *out_count = 0;
    if (!path || !out_flags || !out_count) return SM_ERR_IO;

    size_t total = sm_outfits_count(outfits);
    if (!outfits || !outfits->bytes || total == 0) return SM_ERR_NO_OUTFITS;

    uint8_t *buf = nullptr;
    size_t len = 0;
    sm_err err = sm_fs_read_file(path, SM_MAX_FILE_SIZE, false,
                                 SM_ERR_IO, &buf, &len, nullptr);
    if (err != SM_OK) return err;

    bool *flags = (bool *)calloc(total, sizeof(*flags));
    if (!flags) {
        free(buf);
        return SM_ERR_NOMEM;
    }
    size_t present = 0;
    err = sm_unlock_presence_buf(outfits, buf, len, flags, &present);
    free(buf);
    if (err != SM_OK) {
        free(flags);
        return err;
    }
    *out_flags = flags;
    *out_count = total;
    return SM_OK;
}

sm_err sm_service_unlock(const char *path, const sm_outfit_set *outfits, sm_result *out) {
    sm_result r = {0};
    if (!path) {
        if (out) *out = r;
        return SM_ERR_IO;
    }

    uint8_t *orig = nullptr;
    size_t orig_len = 0;
    unsigned mode = 0644u;
    sm_err err = sm_fs_read_file(path, SM_MAX_FILE_SIZE, false,
                                 SM_ERR_IO, &orig, &orig_len, &mode);
    if (err != SM_OK) {
        if (out) *out = r;
        return err;
    }

    err = inspect_buf_common(path, orig, orig_len, outfits, &r);
    if (err != SM_OK) {
        free(orig);
        if (out) *out = r;
        return err;
    }
    if (r.added == 0 && r.crc_valid) {
        free(orig);
        r.after = r.before;
        if (out) *out = r;
        return SM_OK;
    }

    uint8_t *full = nullptr;
    size_t full_len = 0;
    size_t full_count = sm_outfits_count(outfits);
    if (r.crc_valid) {
        err = sm_unlock_merge_generate(r.steam_id, outfits, orig, orig_len,
                                       &full, &full_len, &full_count);
    } else {
        err = sm_unlock_generate_all(r.steam_id, outfits, &full, &full_len);
    }
    if (err == SM_OK) {
        err = write_backup_buf_once(path, orig, orig_len, mode);
    }
    free(orig);
    if (err == SM_OK) {
        err = write_atomic(path, full, full_len, mode);
    }
    free(full);
    if (err != SM_OK) {
        if (out) *out = r;
        return err;
    }

    r.after = full_count;
    r.has_backup = true;
    r.crc_valid = true;
    if (out) *out = r;
    return SM_OK;
}

sm_err sm_service_restore(const char *path, const sm_outfit_set *outfits, sm_result *out) {
    if (!path) return SM_ERR_IO;
    char *bak = make_bak_path(path);
    if (!bak) return SM_ERR_NOMEM;

    unsigned mode = 0644u;
    uint8_t *data = nullptr;
    size_t len = 0;
    sm_err err = sm_fs_read_file(bak, SM_MAX_FILE_SIZE, false,
                                 SM_ERR_IO, &data, &len, &mode);
    free(bak);
    if (err != SM_OK) return err;

    err = write_atomic(path, data, len, mode);
    free(data);
    if (err != SM_OK) return err;

    if (out) {
        return sm_service_inspect(path, outfits, out);
    }
    return SM_OK;
}
