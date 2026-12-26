#ifndef SM_SERVICE_H
#define SM_SERVICE_H

#include "unlock.h"

#include <stddef.h>
#include <stdint.h>

typedef struct {
    char steam_id[32];
    size_t before;
    size_t after;
    size_t added;
    size_t total;
    int has_backup;
} sm_result;

/* Reads path and reports current/missing counts without writing. */
sm_err sm_service_inspect(const char *path, sm_result *out);

/* Rewrites path atomically with all 252 outfits, creating path.bak once. */
sm_err sm_service_unlock(const char *path, sm_result *out);

/* Restores path atomically from path.bak. */
sm_err sm_service_restore(const char *path, sm_result *out);

/* Returns 1 if path.bak exists as a regular file, 0 otherwise. */
int sm_service_has_backup(const char *path);

/* Returns file mtime for comparison (Unix ns on POSIX, FILETIME 100ns ticks on Windows; 0 on error). */
int64_t sm_service_mtime_ns(const char *path);

#endif /* SM_SERVICE_H */
