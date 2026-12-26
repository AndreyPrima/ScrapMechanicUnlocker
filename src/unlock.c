#include "unlock.h"

#include <stdlib.h>
#include <string.h>

static_assert(SM_UUID_SIZE == 16, "unlock format requires 16-byte UUIDs");

uint32_t sm_crc32_update(uint32_t crc, const uint8_t *buf, size_t len) {
    constexpr uint32_t poly = 0xEDB88320u;
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint32_t)buf[i];
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 1u) ? (poly ^ (crc >> 1)) : (crc >> 1);
        }
    }
    return ~crc;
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

static bool is_ascii_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static bool is_ascii_digit(unsigned char c) {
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

static bool is_sep(char c) {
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
            bool all_digits = true;
            for (size_t i = 0; i < dlen; i++) {
                if (!is_ascii_digit((unsigned char)digits[i])) {
                    all_digits = false;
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

static sm_err build_unlock_buf(uint64_t id, const uint8_t *sorted_uniq, size_t count,
                               uint8_t **out, size_t *out_len) {
    if (count > UINT32_MAX || count > (SIZE_MAX - SM_UNLOCK_HEADER_SIZE) / SM_UUID_SIZE) {
        return SM_ERR_NOMEM;
    }
    size_t total = SM_UNLOCK_HEADER_SIZE + count * SM_UUID_SIZE;
    uint8_t *buf = (uint8_t *)malloc(total);
    if (!buf) return SM_ERR_NOMEM;

    uint32_t crc = compute_crc(id, sorted_uniq, count);
    write_be32(buf + 0, SM_UNLOCK_MAGIC);
    write_be32(buf + 4, crc);
    write_be32(buf + 8, (uint32_t)count);
    if (count > 0) {
        memcpy(buf + SM_UNLOCK_HEADER_SIZE, sorted_uniq, count * SM_UUID_SIZE);
    }
    *out = buf;
    *out_len = total;
    return SM_OK;
}

sm_err sm_unlock_generate_all(const char *steam_id,
                              const sm_outfit_set *outfits,
                              uint8_t **out, size_t *out_len) {
    if (!out || !out_len) return SM_ERR_IO;
    *out = nullptr;
    *out_len = 0;
    if (!outfits || !outfits->bytes || outfits->count == 0) return SM_ERR_NO_OUTFITS;

    uint64_t id = 0;
    sm_err err = sm_parse_steam_id64(steam_id, &id);
    if (err != SM_OK) return err;

    /* outfits->bytes is already sorted and deduplicated by sm_outfits_adopt(). */
    return build_unlock_buf(id, outfits->bytes, outfits->count, out, out_len);
}

sm_err sm_unlock_merge_generate(const char *steam_id,
                                const sm_outfit_set *outfits,
                                const uint8_t *existing_data,
                                size_t existing_len,
                                uint8_t **out, size_t *out_len,
                                size_t *out_count) {
    if (!out || !out_len) return SM_ERR_IO;
    *out = nullptr;
    *out_len = 0;
    if (out_count) *out_count = 0;
    if (!outfits || !outfits->bytes || outfits->count == 0) return SM_ERR_NO_OUTFITS;

    uint32_t existing_count = 0;
    sm_err err = validate_header(existing_data, existing_len, &existing_count);
    if (err != SM_OK) return err;

    if (outfits->count > UINT32_MAX ||
        (size_t)existing_count > (size_t)UINT32_MAX - outfits->count) {
        return SM_ERR_NOMEM;
    }
    size_t combined_count = outfits->count + (size_t)existing_count;
    if (combined_count > (SIZE_MAX - SM_UNLOCK_HEADER_SIZE) / SM_UUID_SIZE) {
        return SM_ERR_NOMEM;
    }

    uint8_t *merged = (uint8_t *)malloc(combined_count * SM_UUID_SIZE);
    if (!merged) return SM_ERR_NOMEM;
    memcpy(merged, outfits->bytes, outfits->count * SM_UUID_SIZE);
    if (existing_count > 0) {
        memcpy(merged + outfits->count * SM_UUID_SIZE,
               existing_data + SM_UNLOCK_HEADER_SIZE,
               (size_t)existing_count * SM_UUID_SIZE);
    }

    err = sm_unlock_generate(steam_id, merged, combined_count, out, out_len);
    free(merged);
    if (err == SM_OK && out_count) {
        *out_count = (size_t)read_be32(*out + 8);
    }
    return err;
}

sm_err sm_unlock_generate(const char *steam_id, const uint8_t *uuids, size_t count,
                          uint8_t **out, size_t *out_len) {
    if (!out || !out_len) return SM_ERR_IO;
    *out = nullptr;
    *out_len = 0;

    uint64_t id = 0;
    sm_err err = sm_parse_steam_id64(steam_id, &id);
    if (err != SM_OK) return err;
    if (count > UINT32_MAX || count > (SIZE_MAX - SM_UNLOCK_HEADER_SIZE) / SM_UUID_SIZE) {
        return SM_ERR_NOMEM;
    }

    uint8_t *tmp = nullptr;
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

    err = build_unlock_buf(id, tmp, uniq, out, out_len);
    free(tmp);
    return err;
}

sm_err sm_unlock_inspect_buf(const sm_outfit_set *outfits,
                             const uint8_t *data, size_t len,
                             size_t *out_before, size_t *out_missing) {
    uint32_t count = 0;
    sm_err err = validate_header(data, len, &count);
    if (err != SM_OK) return err;

    size_t total = sm_outfits_count(outfits);
    if (!outfits || !outfits->bytes || total == 0) return SM_ERR_NO_OUTFITS;

    size_t words = (total + 63u) / 64u;
    uint64_t *seen = (uint64_t *)calloc(words, sizeof(uint64_t));
    if (!seen) return SM_ERR_NOMEM;

    size_t matched = 0;
    const uint8_t *payload = data + SM_UNLOCK_HEADER_SIZE;

    for (uint32_t i = 0; i < count; i++) {
        size_t idx = 0;
        if (sm_outfits_find(outfits, payload + (size_t)i * SM_UUID_SIZE, &idx)) {
            uint64_t mask = (uint64_t)1u << (idx & 63u);
            uint64_t *word = &seen[idx >> 6];
            if ((*word & mask) == 0) {
                *word |= mask;
                matched++;
            }
        }
    }
    free(seen);
    if (out_before) *out_before = (size_t)count;
    if (out_missing) *out_missing = total - matched;
    return SM_OK;
}

sm_err sm_unlock_presence_buf(const sm_outfit_set *outfits,
                              const uint8_t *data, size_t len,
                              bool *present, size_t *out_present_count) {
    if (!present) return SM_ERR_IO;
    uint32_t count = 0;
    sm_err err = validate_header(data, len, &count);
    if (err != SM_OK) return err;

    size_t total = sm_outfits_count(outfits);
    if (!outfits || !outfits->bytes || total == 0) return SM_ERR_NO_OUTFITS;

    for (size_t i = 0; i < total; i++) present[i] = false;
    size_t matched = 0;
    const uint8_t *payload = data + SM_UNLOCK_HEADER_SIZE;
    for (uint32_t i = 0; i < count; i++) {
        size_t idx = 0;
        if (sm_outfits_find(outfits, payload + (size_t)i * SM_UUID_SIZE, &idx)) {
            if (!present[idx]) {
                present[idx] = true;
                matched++;
            }
        }
    }
    if (out_present_count) *out_present_count = matched;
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
