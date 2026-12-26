#ifndef SM_STEAM_H
#define SM_STEAM_H

#include "smerr.h"

#include <stdbool.h>
#include <stddef.h>

#define SM_STEAM_APP_ID "387990"

typedef struct {
    char **items;
    size_t count;
    size_t cap;
} sm_path_list;

void sm_path_list_free(sm_path_list *list);

/* Steam installation roots (not necessarily libraries themselves). */
sm_path_list sm_steam_roots(void);

/* Appends all "path" entries from a Steam libraryfolders.vdf file. */
sm_err sm_steam_read_library_folders(const char *vdf_path, sm_path_list *out);

/* Existing Steam library roots discovered from roots and libraryfolders.vdf. */
sm_path_list sm_steam_libraries(void);

/* survival_items.lua paths inside the supplied library roots. */
sm_path_list sm_steam_find_game_files_in(const char *const *libraries, size_t n_libraries);

/* Convenience wrapper over sm_steam_libraries(). */
sm_path_list sm_steam_find_game_files(void);

/* Candidate .../Scrap Mechanic/User directories (existing first, deduplicated). */
sm_path_list sm_steam_user_dirs(void);

/* Scans dirs for existing User_<id>/unlock regular files (sorted & deduplicated). */
sm_path_list sm_steam_find_unlock_files_in(const char *const *dirs, size_t n_dirs);

/* Convenience wrapper scanning sm_steam_user_dirs(). */
sm_path_list sm_steam_find_unlock_files(void);

/* Best starting directory for the file picker. Caller frees returned string. */
char *sm_steam_default_dir(void);

#endif /* SM_STEAM_H */
