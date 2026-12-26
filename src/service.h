#ifndef SM_SERVICE_H
#define SM_SERVICE_H

#include "outfits.h"
#include "unlock.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char steam_id[32];
    size_t before;      /* UUID count currently stored in the file */
    size_t after;       /* UUID count after unlock (may exceed total if unknown UUIDs are kept) */
    size_t added;       /* outfits missing from the loaded set (inspect) / added (unlock) */
    size_t total;       /* size of the loaded outfit set */
    bool has_backup;    /* true if path.bak exists as a regular file */
    bool crc_valid;     /* true if CRC32 matches steam_id (always true after unlock succeeds) */
} sm_result;

/* Reads path and reports current/missing counts and CRC status without writing. */
[[nodiscard]] sm_err sm_service_inspect(const char *path, const sm_outfit_set *outfits,
                                        sm_result *out);

/* Marks which sorted outfits are already present in path. Caller frees *out_flags. */
[[nodiscard]] sm_err sm_service_presence(const char *path, const sm_outfit_set *outfits,
                                         bool **out_flags, size_t *out_count);

/* Rewrites path atomically with every outfit in the loaded set, creating path.bak once.
 * Reads path once. When the existing file has a valid CRC, unknown/legacy UUIDs are
 * preserved; when the CRC is invalid, the file is rebuilt cleanly from outfits (even if
 * added == 0). Note: out->added retains how many loaded outfits were missing prior to
 * writing so callers can report what changed. */
[[nodiscard]] sm_err sm_service_unlock(const char *path, const sm_outfit_set *outfits,
                                       sm_result *out);

/* Restores path atomically from path.bak. */
[[nodiscard]] sm_err sm_service_restore(const char *path, const sm_outfit_set *outfits,
                                        sm_result *out);

/* Returns true if path.bak exists as a regular file. */
[[nodiscard]] bool sm_service_has_backup(const char *path);

/* Returns file mtime for comparison (Unix ns on POSIX, FILETIME 100ns ticks on Windows; 0 on error). */
[[nodiscard]] int64_t sm_service_mtime_ns(const char *path);

#endif /* SM_SERVICE_H */
