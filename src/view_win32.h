#ifndef SM_VIEW_WIN32_H
#define SM_VIEW_WIN32_H

#include "outfits.h"

#ifdef _WIN32
#include <windows.h>

HWND sm_view_win32_open(HWND parent, const sm_outfit_set *outfits,
                        const char *game_dir, const char *unlock_path, int light);
void sm_view_win32_set_unlock(HWND viewer, const sm_outfit_set *outfits,
                              const char *unlock_path);
void sm_view_win32_set_theme(HWND viewer, int light);
#endif

#endif /* SM_VIEW_WIN32_H */
