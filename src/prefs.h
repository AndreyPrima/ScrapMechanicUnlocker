#ifndef SM_PREFS_H
#define SM_PREFS_H

#include <stddef.h>

/* Loads saved last directory into out (NUL-terminated). Returns 1 if loaded. */
int sm_prefs_load_last_dir(char *out, size_t cap);

/* Saves last directory (best-effort). */
void sm_prefs_save_last_dir(const char *dir);

#ifdef _WIN32
/* Returns 0 = dark, 1 = light, -1 = unset. */
int sm_prefs_load_theme(void);

/* Persists user theme choice on Windows (0 = dark, non-zero = light). */
void sm_prefs_save_theme(int light);
#endif

#endif /* SM_PREFS_H */
