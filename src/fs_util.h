#ifndef SM_FS_UTIL_H
#define SM_FS_UTIL_H

#include "smerr.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#include <windows.h>
#endif

[[nodiscard]] char *sm_xstrdup(const char *s);
void sm_copy_text(char *dst, size_t cap, const char *src);
void sm_trim_inplace(char *s);

/* Joins a and b with the platform separator. On Windows, '/' inside b is
 * normalized to '\\' so joined paths never mix separators. */
[[nodiscard]] char *sm_join_path(const char *a, const char *b);

/* Returns the parent directory of path (caller frees). */
[[nodiscard]] char *sm_parent_dir_of(const char *path);

/* Recursively creates directories (best-effort). */
void sm_mkdir_p(const char *path);

[[nodiscard]] bool sm_fs_is_dir(const char *path);
[[nodiscard]] bool sm_fs_is_reg_file(const char *path);
[[nodiscard]] int64_t sm_fs_mtime_ns(const char *path);

/* Index of the most recently modified path (0 when count <= 1). */
[[nodiscard]] size_t sm_fs_pick_newest(const char *const *paths, size_t count);

[[nodiscard]] FILE *sm_fs_open_utf8(const char *path, const char *mode);

/* Reads up to max_size bytes from path into a heap buffer.
 * Uses fstat/_fstat64 instead of fseek/ftell. When nul_terminate is true,
 * allocates *out_len + 1 bytes and NUL-terminates the buffer.
 * Returns not_found_err when the path does not exist (ENOENT/ENOTDIR). */
[[nodiscard]] sm_err sm_fs_read_file(const char *path, size_t max_size,
                                     bool nul_terminate, sm_err not_found_err,
                                     uint8_t **out_data, size_t *out_len,
                                     unsigned *out_mode);

#ifdef _WIN32
[[nodiscard]] wchar_t *sm_utf8_to_wide(const char *s);
[[nodiscard]] char *sm_wide_to_utf8(const wchar_t *w);
void sm_utf8_to_wide_buf(const char *src, wchar_t *dst, int cap);
void sm_wide_to_utf8_buf(const wchar_t *src, char *dst, int cap);
[[nodiscard]] char *sm_fs_getenv_utf8(const char *name);

/* Case-insensitive path comparison normalizing '/' vs '\\', duplicate separators,
 * and trailing separators (except drive/UNC roots). */
[[nodiscard]] bool sm_paths_equal_win(const char *a, const char *b);

/* Creates a unique temporary file in dir without MAX_PATH truncation.
 * Returns an open HANDLE on success and allocates the full path into *out_path. */
[[nodiscard]] HANDLE sm_fs_create_temp_win(const char *dir, wchar_t **out_path);
#else
[[nodiscard]] sm_err sm_fs_read_fd_all(int fd, size_t max_size,
                                       bool nul_terminate,
                                       uint8_t **out_data, size_t *out_len,
                                       unsigned *out_mode);
#endif

#endif /* SM_FS_UTIL_H */
