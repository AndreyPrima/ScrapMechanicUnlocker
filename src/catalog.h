#ifndef SM_CATALOG_H
#define SM_CATALOG_H

#include "outfits.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SM_CATALOG_TITLE_CAP 128u

typedef struct {
    size_t outfit_index;
    uint8_t uuid[SM_UUID_SIZE];
    sm_outfit_category category;
    char title[SM_CATALOG_TITLE_CAP];
    char key[96];
    int32_t icon_x;
    int32_t icon_y;
    bool has_icon;
} sm_catalog_item;

typedef struct {
    sm_catalog_item *items;
    size_t count;

    /* Optional RGBA icon atlas decoded from the game's CustomizationIconMap cache. */
    uint8_t *atlas_rgba;
    uint32_t atlas_width;
    uint32_t atlas_height;
    uint32_t icon_size;
    bool has_icons;
    bool has_game_titles;

    char *game_dir;
    char detail[256];
} sm_outfit_catalog;

void sm_catalog_init(sm_outfit_catalog *cat);
void sm_catalog_free(sm_outfit_catalog *cat);

/* Builds a display catalog (title, category, optional icon placement) for the
 * loaded outfit set. Reads English titles and the icon atlas from installed
 * game files when available; otherwise keeps names and leaves icons unset. */
void sm_catalog_build(sm_outfit_catalog *cat, const sm_outfit_set *outfits,
                      const char *preferred_game_dir);

#endif /* SM_CATALOG_H */
