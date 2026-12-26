#include "outfits.h"
#include "fs_util.h"
#include "outfits_internal.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *uuid;
    const char *key;
    const char *title;
} builtin_outfit_info;

static const builtin_outfit_info BUILTIN_OUTFITS[] = {
#include "outfits_builtin.inc"
};

constexpr size_t SM_BUILTIN_OUTFIT_COUNT = sizeof(BUILTIN_OUTFITS) / sizeof(BUILTIN_OUTFITS[0]);

static const struct {
    const char *prefix;
    size_t len;
    sm_outfit_category category;
} OUTFIT_PREFIXES[] = {
    { "outfit_face_",       12, SM_OUTFIT_CATEGORY_FACE },
    { "outfit_hair_",       12, SM_OUTFIT_CATEGORY_HAIR },
    { "outfit_facialhair_", 18, SM_OUTFIT_CATEGORY_FACIAL_HAIR },
    { "outfit_torso_",      13, SM_OUTFIT_CATEGORY_TORSO },
    { "outfit_gloves_",     14, SM_OUTFIT_CATEGORY_GLOVES },
    { "outfit_shoes_",      13, SM_OUTFIT_CATEGORY_SHOES },
    { "outfit_legs_",       12, SM_OUTFIT_CATEGORY_LEGS },
    { "outfit_hat_",        11, SM_OUTFIT_CATEGORY_HAT },
    { "outfit_backpack_",   16, SM_OUTFIT_CATEGORY_BACKPACK },
};

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool sm_uuid_parse(const char *text, uint8_t out[SM_UUID_SIZE]) {
    if (!text || !out) return false;
    if (strlen(text) != 36) return false;
    size_t bi = 0;
    for (size_t i = 0; i < 36; ) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (text[i] != '-') return false;
            i++;
            continue;
        }
        int hi = hex_val(text[i]);
        int lo = hex_val(text[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out[bi++] = (uint8_t)((hi << 4) | lo);
        i += 2;
    }
    return bi == SM_UUID_SIZE;
}


static void free_raw_entries(sm_outfit_raw *raw, size_t count) {
    if (!raw) return;
    for (size_t i = 0; i < count; i++) {
        free(raw[i].key);
        free(raw[i].title);
    }
    free(raw);
}

static int cmp_raw_uuid(const void *a, const void *b) {
    const sm_outfit_raw *ra = (const sm_outfit_raw *)a;
    const sm_outfit_raw *rb = (const sm_outfit_raw *)b;
    return memcmp(ra->uuid, rb->uuid, SM_UUID_SIZE);
}

void sm_outfits_init(sm_outfit_set *set) {
    if (!set) return;
    set->bytes = nullptr;
    set->meta = nullptr;
    set->count = 0;
    set->source_path = nullptr;
    set->source = SM_OUTFITS_SOURCE_FALLBACK;
}

void sm_outfits_free(sm_outfit_set *set) {
    if (!set) return;
    if (set->meta) {
        for (size_t i = 0; i < set->count; i++) {
            free(set->meta[i].key);
            free(set->meta[i].title);
        }
        free(set->meta);
    }
    free(set->bytes);
    free(set->source_path);
    sm_outfits_init(set);
}

sm_err sm_outfits_adopt(sm_outfit_set *set, sm_outfit_raw *raw, size_t count,
                        sm_outfits_source source, char *source_path) {
    if (!set) {
        free_raw_entries(raw, count);
        free(source_path);
        return SM_ERR_IO;
    }
    if (!raw || count == 0) {
        free_raw_entries(raw, count);
        free(source_path);
        return SM_ERR_NO_OUTFITS;
    }
    if (count > UINT32_MAX || count > SIZE_MAX / SM_UUID_SIZE) {
        free_raw_entries(raw, count);
        free(source_path);
        return SM_ERR_TOO_MANY;
    }

    qsort(raw, count, sizeof(*raw), cmp_raw_uuid);
    size_t uniq = 0;
    for (size_t i = 0; i < count; i++) {
        if (uniq > 0 && memcmp(raw[uniq - 1].uuid, raw[i].uuid, SM_UUID_SIZE) == 0) {
            free(raw[i].key);
            free(raw[i].title);
            continue;
        }
        if (uniq != i) raw[uniq] = raw[i];
        uniq++;
    }

    uint8_t *bytes = (uint8_t *)malloc(uniq * SM_UUID_SIZE);
    sm_outfit_meta *meta = (sm_outfit_meta *)calloc(uniq, sizeof(*meta));
    if (!bytes || !meta) {
        free(bytes);
        free(meta);
        free_raw_entries(raw, uniq);
        free(source_path);
        return SM_ERR_NOMEM;
    }

    for (size_t i = 0; i < uniq; i++) {
        memcpy(bytes + i * SM_UUID_SIZE, raw[i].uuid, SM_UUID_SIZE);
        meta[i].key = raw[i].key;
        meta[i].title = raw[i].title;
    }
    free(raw);

    sm_outfits_free(set);
    set->bytes = bytes;
    set->meta = meta;
    set->count = uniq;
    set->source = source;
    set->source_path = source_path;
    return SM_OK;
}

sm_err sm_outfits_load_builtin(sm_outfit_set *set) {
    if (!set) return SM_ERR_IO;

    sm_outfit_raw *raw = (sm_outfit_raw *)calloc(SM_BUILTIN_OUTFIT_COUNT, sizeof(*raw));
    if (!raw) return SM_ERR_NOMEM;

    for (size_t i = 0; i < SM_BUILTIN_OUTFIT_COUNT; i++) {
        if (!sm_uuid_parse(BUILTIN_OUTFITS[i].uuid, raw[i].uuid)) {
            free_raw_entries(raw, SM_BUILTIN_OUTFIT_COUNT);
            return SM_ERR_BAD_UUID;
        }
        raw[i].key = sm_xstrdup(BUILTIN_OUTFITS[i].key);
        raw[i].title = sm_xstrdup(BUILTIN_OUTFITS[i].title);
        if ((!raw[i].key && BUILTIN_OUTFITS[i].key) ||
            (!raw[i].title && BUILTIN_OUTFITS[i].title)) {
            free_raw_entries(raw, SM_BUILTIN_OUTFIT_COUNT);
            return SM_ERR_NOMEM;
        }
    }
    return sm_outfits_adopt(set, raw, SM_BUILTIN_OUTFIT_COUNT,
                            SM_OUTFITS_SOURCE_FALLBACK, nullptr);
}

size_t sm_outfits_count(const sm_outfit_set *set) {
    return set ? set->count : 0;
}

const uint8_t *sm_outfits_sorted_bytes(const sm_outfit_set *set) {
    return set ? set->bytes : nullptr;
}

const char *sm_outfits_key_at(const sm_outfit_set *set, size_t index) {
    if (!set || !set->meta || index >= set->count) return nullptr;
    return set->meta[index].key;
}

const char *sm_outfits_title_at(const sm_outfit_set *set, size_t index) {
    if (!set || !set->meta || index >= set->count) return nullptr;
    return set->meta[index].title;
}

sm_outfit_category sm_outfit_category_from_key(const char *key) {
    if (!key) return SM_OUTFIT_CATEGORY_OTHER;
    for (size_t i = 0; i < sizeof(OUTFIT_PREFIXES) / sizeof(OUTFIT_PREFIXES[0]); i++) {
        if (strncmp(key, OUTFIT_PREFIXES[i].prefix, OUTFIT_PREFIXES[i].len) == 0) {
            return OUTFIT_PREFIXES[i].category;
        }
    }
    return SM_OUTFIT_CATEGORY_OTHER;
}

const char *sm_outfit_strip_key_prefix(const char *key) {
    if (!key) return "";
    for (size_t i = 0; i < sizeof(OUTFIT_PREFIXES) / sizeof(OUTFIT_PREFIXES[0]); i++) {
        if (strncmp(key, OUTFIT_PREFIXES[i].prefix, OUTFIT_PREFIXES[i].len) == 0) {
            return key + OUTFIT_PREFIXES[i].len;
        }
    }
    if (strncmp(key, "outfit_", 7) == 0) return key + 7;
    return key;
}

const char *sm_outfit_category_label(sm_outfit_category category) {
    switch (category) {
    case SM_OUTFIT_CATEGORY_FACE:        return "Faces";
    case SM_OUTFIT_CATEGORY_HAIR:        return "Hair";
    case SM_OUTFIT_CATEGORY_FACIAL_HAIR: return "Beards";
    case SM_OUTFIT_CATEGORY_TORSO:       return "Jackets & Tops";
    case SM_OUTFIT_CATEGORY_GLOVES:      return "Gloves";
    case SM_OUTFIT_CATEGORY_SHOES:       return "Shoes";
    case SM_OUTFIT_CATEGORY_LEGS:        return "Pants";
    case SM_OUTFIT_CATEGORY_HAT:         return "Hats";
    case SM_OUTFIT_CATEGORY_BACKPACK:    return "Backpacks";
    case SM_OUTFIT_CATEGORY_OTHER:
    case SM_OUTFIT_CATEGORY_COUNT:       return "Other";
    }
    return "Other";
}

bool sm_outfits_find(const sm_outfit_set *set,
                     const uint8_t uuid[SM_UUID_SIZE],
                     size_t *out_index) {
    if (!set || !uuid || !set->bytes || set->count == 0) return false;

    size_t lo = 0;
    size_t hi = set->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = memcmp(uuid, set->bytes + mid * SM_UUID_SIZE, SM_UUID_SIZE);
        if (c == 0) {
            if (out_index) *out_index = mid;
            return true;
        }
        if (c < 0) hi = mid;
        else lo = mid + 1;
    }
    return false;
}
