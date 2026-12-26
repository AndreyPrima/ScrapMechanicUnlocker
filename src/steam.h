#ifndef SM_STEAM_H
#define SM_STEAM_H

#include <stddef.h>

#define SM_STEAM_APP_ID "387990"

typedef struct {
    char **items;
    size_t count;
    size_t cap;
} sm_path_list;

void sm_path_list_free(sm_path_list *list);

/* Returns candidate .../Scrap Mechanic/User directories (existing first, deduplicated). */
sm_path_list sm_steam_user_dirs(void);

/* Scans dirs for existing User_<id>/unlock regular files (sorted & deduplicated). */
sm_path_list sm_steam_find_unlock_files_in(const char *const *dirs, size_t n_dirs);

/* Convenience wrapper scanning sm_steam_user_dirs(). */
sm_path_list sm_steam_find_unlock_files(void);

/* Best starting directory for the file picker. Caller frees returned string. */
char *sm_steam_default_dir(void);

#endif /* SM_STEAM_H */
