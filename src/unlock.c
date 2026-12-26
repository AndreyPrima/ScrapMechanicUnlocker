#include "unlock.h"

#include <stdlib.h>
#include <string.h>

#if !defined(__STDC_NO_ATOMICS__)
#include <stdatomic.h>
#endif

static uint32_t crc_table[256];
#if !defined(__STDC_NO_ATOMICS__)
static atomic_int crc_state = 0;
#else
static int crc_state = 0;
#endif

static void crc32_init(void) {
#if !defined(__STDC_NO_ATOMICS__)
    if (atomic_load_explicit(&crc_state, memory_order_acquire) == 2) {
        return;
    }
    int expected = 0;
    if (atomic_compare_exchange_strong(&crc_state, &expected, 1)) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int j = 0; j < 8; j++) {
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            crc_table[i] = c;
        }
        atomic_store_explicit(&crc_state, 2, memory_order_release);
        return;
    }
    while (atomic_load_explicit(&crc_state, memory_order_acquire) != 2) {
    }
#else
    if (crc_state == 2) return;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int j = 0; j < 8; j++) {
            c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
        crc_table[i] = c;
    }
    crc_state = 2;
#endif
}

uint32_t sm_crc32_update(uint32_t crc, const uint8_t *buf, size_t len) {
    crc32_init();
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc = crc_table[(crc ^ buf[i]) & 0xFFu] ^ (crc >> 8);
    }
    return ~crc;
}

const char *sm_err_str(sm_err err) {
    switch (err) {
    case SM_OK:               return "ok";
    case SM_ERR_IO:           return "I/O error";
    case SM_ERR_TOO_SMALL:    return "file too small";
    case SM_ERR_BAD_MAGIC:    return "not an unlock file";
    case SM_ERR_TRUNCATED:    return "unlock file is truncated";
    case SM_ERR_CRC_MISMATCH: return "unlock file CRC mismatch";
    case SM_ERR_BAD_STEAM_ID: return "invalid Steam ID";
    case SM_ERR_NO_STEAM_ID:  return "could not determine Steam ID from path (expected .../User_<id>/...)";
    case SM_ERR_BAD_UUID:     return "invalid UUID";
    case SM_ERR_NOMEM:        return "out of memory";
    }
    return "unknown error";
}

static uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) |
           ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  |
           ((uint32_t)p[3]);
}

static void write_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)(v);
}

static void write_le64(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; i++) {
        p[i] = (uint8_t)(v >> (i * 8));
    }
}

static int is_ascii_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static int is_ascii_digit(unsigned char c) {
    return c >= '0' && c <= '9';
}

sm_err sm_parse_steam_id64(const char *s, uint64_t *out) {
    if (!s || !out) return SM_ERR_BAD_STEAM_ID;
    while (is_ascii_space((unsigned char)*s)) s++;
    const char *end = s + strlen(s);
    while (end > s && is_ascii_space((unsigned char)end[-1])) end--;
    if (s == end) return SM_ERR_BAD_STEAM_ID;

    uint64_t val = 0;
    for (const char *p = s; p < end; p++) {
        if (!is_ascii_digit((unsigned char)*p)) return SM_ERR_BAD_STEAM_ID;
        uint64_t d = (uint64_t)(*p - '0');
        if (val > (UINT64_MAX - d) / 10u) return SM_ERR_BAD_STEAM_ID;
        val = val * 10u + d;
    }
    *out = val;
    return SM_OK;
}

static int is_sep(char c) {
    return c == '/' || c == '\\';
}

sm_err sm_unlock_extract_steam_id(const char *path, char *out, size_t out_cap) {
    if (!path || !out || out_cap == 0) return SM_ERR_NO_STEAM_ID;
    out[0] = '\0';

    size_t end = strlen(path);
    while (end > 0) {
        while (end > 0 && is_sep(path[end - 1])) end--;
        if (end == 0) break;
        size_t start = end;
        while (start > 0 && !is_sep(path[start - 1])) start--;

        size_t seg_len = end - start;
        if (seg_len > 5 && memcmp(path + start, "User_", 5) == 0) {
            const char *digits = path + start + 5;
            size_t dlen = seg_len - 5;
            int all_digits = 1;
            for (size_t i = 0; i < dlen; i++) {
                if (!is_ascii_digit((unsigned char)digits[i])) {
                    all_digits = 0;
                    break;
                }
            }
            if (all_digits) {
                if (dlen + 1 > out_cap) return SM_ERR_NO_STEAM_ID;
                memcpy(out, digits, dlen);
                out[dlen] = '\0';
                return SM_OK;
            }
        }
        end = start;
    }
    return SM_ERR_NO_STEAM_ID;
}

static int cmp_uuid16(const void *a, const void *b) {
    return memcmp(a, b, SM_UUID_SIZE);
}

static uint32_t compute_crc(uint64_t steam_id, const uint8_t *uuids, size_t count) {
    uint8_t steam_le[8];
    write_le64(steam_le, steam_id);
    uint32_t crc = sm_crc32_update(0, steam_le, sizeof(steam_le));
    return sm_crc32_update(crc, uuids, count * SM_UUID_SIZE);
}

sm_err sm_unlock_generate_full(const char *steam_id, uint8_t out[SM_UNLOCK_FULL_SIZE]) {
    uint64_t id = 0;
    sm_err err = sm_parse_steam_id64(steam_id, &id);
    if (err != SM_OK) return err;

    const uint8_t *sorted = sm_outfits_sorted_bytes();
    uint32_t crc = compute_crc(id, sorted, SM_OUTFIT_COUNT);

    write_be32(out + 0, SM_UNLOCK_MAGIC);
    write_be32(out + 4, crc);
    write_be32(out + 8, SM_OUTFIT_COUNT);
    memcpy(out + SM_UNLOCK_HEADER_SIZE, sorted, SM_OUTFIT_COUNT * SM_UUID_SIZE);
    return SM_OK;
}

sm_err sm_unlock_generate(const char *steam_id, const uint8_t *uuids, size_t count,
                          uint8_t **out, size_t *out_len) {
    if (!out || !out_len) return SM_ERR_IO;
    *out = NULL;
    *out_len = 0;

    uint64_t id = 0;
    sm_err err = sm_parse_steam_id64(steam_id, &id);
    if (err != SM_OK) return err;
    if (count > UINT32_MAX || count > (SIZE_MAX - SM_UNLOCK_HEADER_SIZE) / SM_UUID_SIZE) {
        return SM_ERR_NOMEM;
    }

    uint8_t *tmp = NULL;
    size_t uniq = 0;
    if (count > 0) {
        if (!uuids) return SM_ERR_BAD_UUID;
        tmp = (uint8_t *)malloc(count * SM_UUID_SIZE);
        if (!tmp) return SM_ERR_NOMEM;
        memcpy(tmp, uuids, count * SM_UUID_SIZE);
        qsort(tmp, count, SM_UUID_SIZE, cmp_uuid16);
        uniq = 1;
        for (size_t i = 1; i < count; i++) {
            if (memcmp(&tmp[i * SM_UUID_SIZE], &tmp[(uniq - 1) * SM_UUID_SIZE], SM_UUID_SIZE) != 0) {
                if (uniq != i) {
                    memcpy(&tmp[uniq * SM_UUID_SIZE], &tmp[i * SM_UUID_SIZE], SM_UUID_SIZE);
                }
                uniq++;
            }
        }
    }

    size_t total = SM_UNLOCK_HEADER_SIZE + uniq * SM_UUID_SIZE;
    uint8_t *buf = (uint8_t *)malloc(total);
    if (!buf) {
        free(tmp);
        return SM_ERR_NOMEM;
    }
    uint32_t crc = compute_crc(id, tmp, uniq);
    write_be32(buf + 0, SM_UNLOCK_MAGIC);
    write_be32(buf + 4, crc);
    write_be32(buf + 8, (uint32_t)uniq);
    if (uniq > 0) {
        memcpy(buf + SM_UNLOCK_HEADER_SIZE, tmp, uniq * SM_UUID_SIZE);
    }
    free(tmp);
    *out = buf;
    *out_len = total;
    return SM_OK;
}

static sm_err validate_header(const uint8_t *data, size_t len, uint32_t *out_count) {
    if (!data || len < SM_UNLOCK_HEADER_SIZE) return SM_ERR_TOO_SMALL;
    if (read_be32(data) != SM_UNLOCK_MAGIC) return SM_ERR_BAD_MAGIC;
    uint32_t count = read_be32(data + 8);
    if ((size_t)count > (len - SM_UNLOCK_HEADER_SIZE) / SM_UUID_SIZE) {
        return SM_ERR_TRUNCATED;
    }
    *out_count = count;
    return SM_OK;
}

sm_err sm_unlock_inspect_buf(const uint8_t *data, size_t len,
                             size_t *out_before, size_t *out_missing) {
    uint32_t count = 0;
    sm_err err = validate_header(data, len, &count);
    if (err != SM_OK) return err;

    /* 256-bit stack bitset covers all 252 known outfits without heap allocation. */
    uint64_t seen[4] = {0, 0, 0, 0};
    size_t matched = 0;
    const uint8_t *payload = data + SM_UNLOCK_HEADER_SIZE;

    for (uint32_t i = 0; i < count; i++) {
        int idx = sm_outfits_find(payload + (size_t)i * SM_UUID_SIZE);
        if (idx >= 0) {
            uint64_t mask = (uint64_t)1u << (idx & 63);
            uint64_t *word = &seen[idx >> 6];
            if ((*word & mask) == 0) {
                *word |= mask;
                matched++;
            }
        }
    }
    if (out_before) *out_before = (size_t)count;
    if (out_missing) *out_missing = SM_OUTFIT_COUNT - matched;
    return SM_OK;
}

sm_err sm_unlock_verify_crc(const uint8_t *data, size_t len, const char *steam_id) {
    uint32_t count = 0;
    sm_err err = validate_header(data, len, &count);
    if (err != SM_OK) return err;

    uint64_t id = 0;
    err = sm_parse_steam_id64(steam_id, &id);
    if (err != SM_OK) return err;

    uint32_t want = read_be32(data + 4);
    uint32_t got = compute_crc(id, data + SM_UNLOCK_HEADER_SIZE, (size_t)count);
    return (got == want) ? SM_OK : SM_ERR_CRC_MISMATCH;
}
