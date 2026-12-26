#ifndef SM_OUTFITS_H
#define SM_OUTFITS_H

#include "smerr.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SM_UUID_SIZE 16u

typedef enum : uint8_t {
    SM_OUTFITS_SOURCE_LIVE = 0,
    SM_OUTFITS_SOURCE_FALLBACK = 1
} sm_outfits_source;

typedef enum : uint8_t {
    SM_OUTFIT_CATEGORY_FACE = 0,
    SM_OUTFIT_CATEGORY_HAIR,
    SM_OUTFIT_CATEGORY_FACIAL_HAIR,
    SM_OUTFIT_CATEGORY_TORSO,
    SM_OUTFIT_CATEGORY_GLOVES,
    SM_OUTFIT_CATEGORY_SHOES,
    SM_OUTFIT_CATEGORY_LEGS,
    SM_OUTFIT_CATEGORY_HAT,
    SM_OUTFIT_CATEGORY_BACKPACK,
    SM_OUTFIT_CATEGORY_OTHER,
    SM_OUTFIT_CATEGORY_COUNT
} sm_outfit_category;

typedef struct {
    char *key;           /* Lua table key, e.g. outfit_torso_mechanic_jacket */
    char *title;         /* built-in snapshot title; live titles are read by catalog */
} sm_outfit_meta;

typedef struct {
    uint8_t *bytes;      /* count sorted raw 16-byte UUIDs */
    sm_outfit_meta *meta;/* count optional entries aligned with bytes */
    size_t count;
    char *source_path;   /* live source file, nullptr for fallback */
    sm_outfits_source source;
} sm_outfit_set;

void sm_outfits_init(sm_outfit_set *set);
void sm_outfits_free(sm_outfit_set *set);

/* Loads the built-in compatibility snapshot. */
sm_err sm_outfits_load_builtin(sm_outfit_set *set);

/* Parses the CUSTOMIZATIONS table from Lua text or a survival_items.lua file. */
sm_err sm_outfits_parse_lua(const char *text, size_t len, sm_outfit_set *set);
sm_err sm_outfits_load_lua_file(const char *path, sm_outfit_set *set);

/* Loads survival_items.lua from an explicit Scrap Mechanic folder. */
sm_err sm_outfits_load_from_game_dir(const char *game_dir, sm_outfit_set *set);

/* Tries the preferred folder, then auto-discovers Steam installations. */
sm_err sm_outfits_load_auto(sm_outfit_set *set, const char *preferred_game_dir);

[[nodiscard]] size_t sm_outfits_count(const sm_outfit_set *set);
[[nodiscard]] const uint8_t *sm_outfits_sorted_bytes(const sm_outfit_set *set);

/* Finds a sorted raw UUID. Returns true and optionally its index when present. */
[[nodiscard]] bool sm_outfits_find(const sm_outfit_set *set,
                                   const uint8_t uuid[SM_UUID_SIZE],
                                   size_t *out_index);

/* Metadata aligned with the sorted UUID table (nullptr when unavailable). */
[[nodiscard]] const char *sm_outfits_key_at(const sm_outfit_set *set, size_t index);
[[nodiscard]] const char *sm_outfits_title_at(const sm_outfit_set *set, size_t index);

/* Categorizes a customization from its Lua key prefix. */
[[nodiscard]] sm_outfit_category sm_outfit_category_from_key(const char *key);

/* Strips the leading "outfit_<category>_" (or "outfit_") prefix from a Lua key. */
[[nodiscard]] const char *sm_outfit_strip_key_prefix(const char *key);

/* Human-readable category label, e.g. "Hats" or "Jackets & Tops". */
[[nodiscard]] const char *sm_outfit_category_label(sm_outfit_category category);

/* Strict 36-character UUID parser (8-4-4-4-12, ASCII hex). */
[[nodiscard]] bool sm_uuid_parse(const char *text, uint8_t out[SM_UUID_SIZE]);

#endif /* SM_OUTFITS_H */
