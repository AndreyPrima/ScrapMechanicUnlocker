#include "catalog.h"
#include "fs_util.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

#define SM_MAX_JSON_SIZE              (4u * 1024u * 1024u)
#define SM_MAX_TCO_COMPRESSED         (64u * 1024u * 1024u)
#define SM_MAX_TCO_UNCOMPRESSED       (128u * 1024u * 1024u)
#define SM_MAX_ATLAS_PIXELS           (128u * 1024u * 1024u)
#define SM_MAX_BUNDLE_COMPRESSED      (64u * 1024u * 1024u)
#define SM_MAX_BUNDLE_UNCOMPRESSED    (128u * 1024u * 1024u)

static bool starts_with_ci(const char *s, const char *prefix) {
    while (*prefix) {
        if (!*s || tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) return false;
        s++;
        prefix++;
    }
    return true;
}

static bool ends_with_ci(const char *s, const char *suffix) {
    size_t ls = strlen(s), lf = strlen(suffix);
    if (ls < lf) return false;
    s += ls - lf;
    return starts_with_ci(s, suffix);
}

static char *find_largest_file(const char *dir, const char *prefix, const char *suffix) {
    char *best = nullptr;
    uint64_t best_size = 0;

#ifdef _WIN32
    wchar_t *wdir = sm_utf8_to_wide(dir);
    if (!wdir) return nullptr;
    size_t wlen = wcslen(wdir);
    wchar_t *pattern = (wchar_t *)malloc((wlen + 3) * sizeof(wchar_t));
    if (!pattern) {
        free(wdir);
        return nullptr;
    }
    memcpy(pattern, wdir, wlen * sizeof(wchar_t));
    pattern[wlen] = L'\\';
    pattern[wlen + 1] = L'*';
    pattern[wlen + 2] = L'\0';
    free(wdir);

    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    free(pattern);
    if (h == INVALID_HANDLE_VALUE) return nullptr;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        char *name = sm_wide_to_utf8(fd.cFileName);
        if (!name) continue;
        bool match = starts_with_ci(name, prefix) && ends_with_ci(name, suffix);
        if (!match) {
            free(name);
            continue;
        }
        char *path = sm_join_path(dir, name);
        free(name);
        if (!path) continue;
        uint64_t size = ((uint64_t)fd.nFileSizeHigh << 32) | (uint64_t)fd.nFileSizeLow;
        if (!best || size > best_size) {
            free(best);
            best = path;
            best_size = size;
        } else {
            free(path);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    DIR *dp = opendir(dir);
    if (!dp) return nullptr;
    struct dirent *ent;
    while ((ent = readdir(dp)) != nullptr) {
        if (!starts_with_ci(ent->d_name, prefix) || !ends_with_ci(ent->d_name, suffix)) {
            continue;
        }
        char *path = sm_join_path(dir, ent->d_name);
        if (!path) continue;
        struct stat st;
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
            uint64_t size = (uint64_t)st.st_size;
            if (!best || size > best_size) {
                free(best);
                best = path;
                best_size = size;
                continue;
            }
        }
        free(path);
    }
    closedir(dp);
#endif
    return best;
}

static uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

/* Decodes a raw LZ4 block into a destination sized to the exact output length. */
static bool lz4_decompress_exact(const uint8_t *src, size_t src_len,
                                 uint8_t *dst, size_t dst_len) {
    if (!src || !dst) return false;
    size_t si = 0, di = 0;
    while (si < src_len) {
        uint8_t token = src[si++];
        size_t lit = (size_t)(token >> 4);
        if (lit == 15) {
            uint8_t add;
            do {
                if (si >= src_len) return false;
                add = src[si++];
                if (lit > dst_len - di || (size_t)add > dst_len - di - lit) return false;
                lit += add;
            } while (add == 255);
        }
        if (lit > src_len - si || lit > dst_len - di) return false;
        if (lit) memcpy(dst + di, src + si, lit);
        si += lit;
        di += lit;
        if (si == src_len) break;

        if (src_len - si < 2) return false;
        uint16_t offset = (uint16_t)((uint16_t)src[si] | ((uint16_t)src[si + 1] << 8));
        si += 2;
        if (offset == 0 || (size_t)offset > di) return false;

        size_t match = (size_t)(token & 15);
        if (match == 15) {
            uint8_t add;
            do {
                if (si >= src_len) return false;
                add = src[si++];
                if (match > dst_len - di || (size_t)add > dst_len - di - match) return false;
                match += add;
            } while (add == 255);
        }
        match += 4;
        if (match > dst_len - di) return false;
        if ((size_t)offset >= match) {
            memcpy(dst + di, dst + di - offset, match);
        } else {
            for (size_t i = 0; i < match; i++) {
                dst[di + i] = dst[di - offset + i];
            }
        }
        di += match;
    }
    return di == dst_len;
}

static char *game_root_from_source_path(const char *path) {
    if (!path || path[0] == '\0') return nullptr;
    size_t cut = strlen(path);
    while (cut > 0 && (path[cut - 1] == '/' || path[cut - 1] == '\\')) cut--;
    for (int depth = 0; depth < 4; depth++) {
        while (cut > 0 && path[cut - 1] != '/' && path[cut - 1] != '\\') cut--;
        if (cut == 0) return nullptr;
        cut--;
        while (cut > 0 && (path[cut - 1] == '/' || path[cut - 1] == '\\')) cut--;
    }
    if (cut == 0) return nullptr;
    char *root = (char *)malloc(cut + 1);
    if (!root) return nullptr;
    memcpy(root, path, cut);
    root[cut] = '\0';
    return root;
}

static bool find_subsequence(const uint8_t *hay, size_t hay_len, size_t start,
                             const char *needle, size_t *out_pos) {
    size_t n = strlen(needle);
    if (n == 0 || hay_len < n || start > hay_len - n) return false;
    for (size_t i = start; i + n <= hay_len; i++) {
        if (hay[i] == (uint8_t)needle[0] && memcmp(hay + i, needle, n) == 0) {
            if (out_pos) *out_pos = i;
            return true;
        }
    }
    return false;
}

/* ---- Minimal JSON reader for CustomizationDescriptions.json ---- */

typedef struct {
    const char *cur;
    const char *end;
} json_stream;

static void json_skip_ws(json_stream *js) {
    while (js->cur < js->end) {
        unsigned char c = (unsigned char)*js->cur;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            js->cur++;
            continue;
        }
        if (c == '/' && js->cur + 1 < js->end && js->cur[1] == '/') {
            js->cur += 2;
            while (js->cur < js->end && *js->cur != '\n') js->cur++;
            continue;
        }
        if (c == '/' && js->cur + 1 < js->end && js->cur[1] == '*') {
            js->cur += 2;
            while (js->cur + 1 < js->end && !(js->cur[0] == '*' && js->cur[1] == '/')) {
                js->cur++;
            }
            if (js->cur + 1 < js->end) js->cur += 2;
            continue;
        }
        break;
    }
}

static void string_append(char *out, size_t cap, size_t *used, char c) {
    if (*used + 1 < cap) out[(*used)++] = c;
}

static void string_append_utf8(char *out, size_t cap, size_t *used, uint32_t cp) {
    if (cap == 0) return;
    char tmp[4];
    size_t n = 0;
    if (cp <= 0x7Fu) {
        tmp[n++] = (char)cp;
    } else if (cp <= 0x7FFu) {
        tmp[n++] = (char)(0xC0u | (cp >> 6));
        tmp[n++] = (char)(0x80u | (cp & 0x3Fu));
    } else if (cp >= 0xD800u && cp <= 0xDFFFu) {
        /* Lone surrogate -> U+FFFD */
        tmp[0] = (char)0xEF; tmp[1] = (char)0xBF; tmp[2] = (char)0xBD;
        n = 3;
    } else if (cp <= 0xFFFFu) {
        tmp[n++] = (char)(0xE0u | (cp >> 12));
        tmp[n++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        tmp[n++] = (char)(0x80u | (cp & 0x3Fu));
    } else if (cp <= 0x10FFFFu) {
        tmp[n++] = (char)(0xF0u | (cp >> 18));
        tmp[n++] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
        tmp[n++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        tmp[n++] = (char)(0x80u | (cp & 0x3Fu));
    } else {
        tmp[0] = (char)0xEF; tmp[1] = (char)0xBF; tmp[2] = (char)0xBD;
        n = 3;
    }
    if (*used + n < cap) {
        memcpy(out + *used, tmp, n);
        *used += n;
    }
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool json_parse_hex4(json_stream *js, uint32_t *out) {
    if (js->end - js->cur < 4) return false;
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        int h = hex_digit(js->cur[i]);
        if (h < 0) return false;
        v = (v << 4) | (uint32_t)h;
    }
    js->cur += 4;
    *out = v;
    return true;
}

static bool json_parse_string(json_stream *js, char *out, size_t cap) {
    json_skip_ws(js);
    if (js->cur >= js->end || *js->cur != '"') return false;
    js->cur++;
    size_t used = 0;
    if (cap > 0) out[0] = '\0';
    while (js->cur < js->end) {
        unsigned char c = (unsigned char)*js->cur++;
        if (c == '"') {
            if (cap > 0) out[used < cap ? used : cap - 1] = '\0';
            return true;
        }
        if (c == '\\') {
            if (js->cur >= js->end) return false;
            char esc = *js->cur++;
            switch (esc) {
            case '"':  string_append(out, cap, &used, '"'); break;
            case '\\': string_append(out, cap, &used, '\\'); break;
            case '/':  string_append(out, cap, &used, '/'); break;
            case 'b':  string_append(out, cap, &used, '\b'); break;
            case 'f':  string_append(out, cap, &used, '\f'); break;
            case 'n':  string_append(out, cap, &used, '\n'); break;
            case 'r':  string_append(out, cap, &used, '\r'); break;
            case 't':  string_append(out, cap, &used, '\t'); break;
            case 'u': {
                uint32_t cp = 0;
                if (!json_parse_hex4(js, &cp)) return false;
                if (cp >= 0xD800 && cp <= 0xDBFF && js->end - js->cur >= 6 &&
                    js->cur[0] == '\\' && js->cur[1] == 'u') {
                    const char *save = js->cur;
                    js->cur += 2;
                    uint32_t low = 0;
                    if (json_parse_hex4(js, &low) && low >= 0xDC00 && low <= 0xDFFF) {
                        cp = 0x10000u + ((cp - 0xD800u) << 10) + (low - 0xDC00u);
                    } else {
                        js->cur = save;
                    }
                }
                string_append_utf8(out, cap, &used, cp);
                break;
            }
            default:
                string_append(out, cap, &used, esc);
                break;
            }
            continue;
        }
        if (c < 0x20) return false;
        string_append(out, cap, &used, (char)c);
    }
    return false;
}

static bool json_skip_value(json_stream *js, int depth) {
    if (depth > 16) return false;
    json_skip_ws(js);
    if (js->cur >= js->end) return false;

    char c = *js->cur;
    if (c == '"') {
        char scratch[8];
        return json_parse_string(js, scratch, sizeof(scratch));
    }
    if (c == '{') {
        js->cur++;
        json_skip_ws(js);
        if (js->cur < js->end && *js->cur == '}') {
            js->cur++;
            return true;
        }
        while (js->cur < js->end) {
            char key[4];
            if (!json_parse_string(js, key, sizeof(key))) return false;
            json_skip_ws(js);
            if (js->cur >= js->end || *js->cur != ':') return false;
            js->cur++;
            if (!json_skip_value(js, depth + 1)) return false;
            json_skip_ws(js);
            if (js->cur >= js->end) return false;
            if (*js->cur == ',') {
                js->cur++;
                continue;
            }
            if (*js->cur == '}') {
                js->cur++;
                return true;
            }
            return false;
        }
        return false;
    }
    if (c == '[') {
        js->cur++;
        json_skip_ws(js);
        if (js->cur < js->end && *js->cur == ']') {
            js->cur++;
            return true;
        }
        while (js->cur < js->end) {
            if (!json_skip_value(js, depth + 1)) return false;
            json_skip_ws(js);
            if (js->cur >= js->end) return false;
            if (*js->cur == ',') {
                js->cur++;
                continue;
            }
            if (*js->cur == ']') {
                js->cur++;
                return true;
            }
            return false;
        }
        return false;
    }

    const char *start = js->cur;
    while (js->cur < js->end) {
        unsigned char ch = (unsigned char)*js->cur;
        if (ch == ',' || ch == '}' || ch == ']' || ch == ' ' || ch == '\t' ||
            ch == '\r' || ch == '\n' || ch == '/') {
            break;
        }
        js->cur++;
    }
    return js->cur > start;
}

/* ---- Icon cache loaders ---- */

static uint8_t *load_icon_atlas(const char *game_dir, uint32_t *out_w, uint32_t *out_h) {
    char *tex_dir = sm_join_path(game_dir, "Cache/Textures");
    if (!tex_dir) return nullptr;
    char *path = find_largest_file(tex_dir, "CustomizationIconMap", ".tco");
    free(tex_dir);
    if (!path) return nullptr;

    uint8_t *file = nullptr;
    size_t len = 0;
    sm_err rerr = sm_fs_read_file(path, SM_MAX_TCO_COMPRESSED + 4096u, false,
                                  SM_ERR_IO, &file, &len, nullptr);
    free(path);
    if (rerr != SM_OK) return nullptr;

    if (len < 48 || read_le32(file) != 4u) {
        free(file);
        return nullptr;
    }
    uint32_t extra_header = read_le32(file + 12);
    size_t header_size = 24u + (size_t)extra_header;
    if (extra_header > 4096u || header_size < 48u || header_size > len) {
        free(file);
        return nullptr;
    }

    uint32_t compressed = read_le32(file + 16);
    uint32_t uncompressed = read_le32(file + 20);
    uint32_t width = read_le32(file + 28);
    uint32_t height = read_le32(file + 32);
    if (width == 0 || height == 0 || width > 16384u || height > 16384u ||
        compressed != len - header_size ||
        compressed > SM_MAX_TCO_COMPRESSED ||
        uncompressed < 4u || uncompressed > SM_MAX_TCO_UNCOMPRESSED) {
        free(file);
        return nullptr;
    }

    uint64_t pixels64 = (uint64_t)width * (uint64_t)height * 4u;
    if (pixels64 > SM_MAX_ATLAS_PIXELS || uncompressed < pixels64) {
        free(file);
        return nullptr;
    }
    size_t pixels = (size_t)pixels64;
    uint8_t *decoded = (uint8_t *)malloc(uncompressed);
    if (!decoded) {
        free(file);
        return nullptr;
    }
    bool ok = lz4_decompress_exact(file + header_size, compressed, decoded, uncompressed);
    free(file);
    if (!ok) {
        free(decoded);
        return nullptr;
    }

    uint8_t *atlas = decoded;
    if (uncompressed != pixels) {
        uint8_t *shrunk = (uint8_t *)realloc(decoded, pixels);
        if (shrunk) atlas = shrunk;
    }
    *out_w = width;
    *out_h = height;
    return atlas;
}

static char *load_icon_xml(const char *game_dir) {
    char *path = sm_join_path(game_dir, "Cache/Bundle/customization_data.cbo");
    if (!path) return nullptr;

    uint8_t *file = nullptr;
    size_t len = 0;
    sm_err rerr = sm_fs_read_file(path, SM_MAX_BUNDLE_COMPRESSED + 64u, false,
                                  SM_ERR_IO, &file, &len, nullptr);
    free(path);
    if (rerr != SM_OK) return nullptr;

    if (len < 20 || read_le32(file) != 1u || read_le32(file + 4) != 4u) {
        free(file);
        return nullptr;
    }
    uint32_t compressed = read_le32(file + 8);
    uint32_t uncompressed = read_le32(file + 12);
    if (compressed != len - 20 || compressed > SM_MAX_BUNDLE_COMPRESSED ||
        uncompressed == 0 || uncompressed > SM_MAX_BUNDLE_UNCOMPRESSED) {
        free(file);
        return nullptr;
    }

    uint8_t *decoded = (uint8_t *)malloc(uncompressed);
    if (!decoded) {
        free(file);
        return nullptr;
    }
    bool ok = lz4_decompress_exact(file + 20, compressed, decoded, uncompressed);
    free(file);
    if (!ok) {
        free(decoded);
        return nullptr;
    }

    static const char marker[] =
        "<Resource type=\"ResourceImageSet\" name=\"CustomizationIconMap\">";
    size_t pos = 0;
    if (!find_subsequence(decoded, uncompressed, 0, marker, &pos)) {
        free(decoded);
        return nullptr;
    }
    size_t xml_len = 0;
    while (pos + xml_len < uncompressed && decoded[pos + xml_len] != '\0') xml_len++;
    if (xml_len == 0 || xml_len > 16u * 1024u * 1024u) {
        free(decoded);
        return nullptr;
    }
    char *xml = (char *)malloc(xml_len + 1);
    if (!xml) {
        free(decoded);
        return nullptr;
    }
    memcpy(xml, decoded + pos, xml_len);
    xml[xml_len] = '\0';
    free(decoded);
    return xml;
}

static bool parse_icon_xml(const char *xml, const sm_outfit_set *outfits,
                           sm_outfit_catalog *cat) {
    if (!xml || !cat->atlas_rgba) return false;

    uint32_t icon_size = 96;
    const char *group = strstr(xml, "<Group");
    if (group) {
        const char *group_end = strchr(group, '>');
        const char *size_attr = strstr(group, "size=\"");
        if (size_attr && (!group_end || size_attr < group_end)) {
            unsigned w = 0, h = 0;
            if (sscanf(size_attr + 6, "%u %u", &w, &h) == 2 && w > 0 && w == h && w <= 512) {
                icon_size = w;
            }
        }
    }
    cat->icon_size = icon_size;

    uint8_t *rank = (uint8_t *)calloc(cat->count, sizeof(uint8_t));
    if (!rank) return false;

    size_t mapped = 0;
    const char *pos = xml;
    while ((pos = strstr(pos, "<Index name=\"")) != nullptr) {
        const char *name_start = pos + strlen("<Index name=\"");
        const char *name_end = strchr(name_start, '"');
        if (!name_end) break;
        size_t name_len = (size_t)(name_end - name_start);
        pos = name_end + 1;

        const char *frame = strstr(pos, "<Frame point=\"");
        const char *next_index = strstr(pos, "<Index name=\"");
        if (!frame || (next_index && frame > next_index)) continue;

        unsigned x = 0, y = 0;
        if (sscanf(frame + strlen("<Frame point=\""), "%u %u", &x, &y) != 2) continue;

        if (name_len >= 128) continue;
        char name[128];
        memcpy(name, name_start, name_len);
        name[name_len] = '\0';

        int icon_rank = 0;
        size_t uuid_len = 0;
        if (name_len >= 5 && strcmp(name + name_len - 5, "_male") == 0) {
            icon_rank = 2;
            uuid_len = name_len - 5;
        } else if (name_len >= 7 && strcmp(name + name_len - 7, "_female") == 0) {
            icon_rank = 1;
            uuid_len = name_len - 7;
        }
        if (icon_rank == 0 || uuid_len != 36) continue;

        char uuid_text[37];
        memcpy(uuid_text, name, 36);
        uuid_text[36] = '\0';
        uint8_t uuid[SM_UUID_SIZE];
        if (!sm_uuid_parse(uuid_text, uuid)) continue;
        size_t ci = 0;
        if (!sm_outfits_find(outfits, uuid, &ci) || ci >= cat->count) continue;
        if (x > cat->atlas_width || y > cat->atlas_height ||
            icon_size > cat->atlas_width - x || icon_size > cat->atlas_height - y) {
            continue;
        }
        if (icon_rank <= rank[ci]) continue;

        rank[ci] = (uint8_t)icon_rank;
        cat->items[ci].icon_x = (int32_t)x;
        cat->items[ci].icon_y = (int32_t)y;
        cat->items[ci].has_icon = true;
        mapped++;
    }
    free(rank);
    return mapped > 0;
}

/* ---- Catalog build ---- */

static void title_from_key(const char *key, char *out, size_t cap) {
    if (!key || key[0] == '\0') {
        sm_copy_text(out, cap, "Customization");
        return;
    }
    const char *p = sm_outfit_strip_key_prefix(key);
    size_t used = 0;
    bool word_start = true;
    while (*p && used + 1 < cap) {
        unsigned char c = (unsigned char)*p++;
        if (c == '_') {
            out[used++] = ' ';
            word_start = true;
            continue;
        }
        if (word_start && isalpha(c)) {
            out[used++] = (char)toupper(c);
            word_start = false;
        } else {
            out[used++] = (char)c;
            word_start = false;
        }
    }
    out[used] = '\0';
}

static bool read_title_object(json_stream *js, char *title, size_t cap) {
    json_skip_ws(js);
    if (js->cur >= js->end || *js->cur != '{') return false;
    js->cur++;
    title[0] = '\0';
    json_skip_ws(js);
    if (js->cur < js->end && *js->cur == '}') {
        js->cur++;
        return true;
    }
    while (js->cur < js->end) {
        char prop[64];
        if (!json_parse_string(js, prop, sizeof(prop))) return false;
        json_skip_ws(js);
        if (js->cur >= js->end || *js->cur != ':') return false;
        js->cur++;
        json_skip_ws(js);
        if (strcmp(prop, "title") == 0 && js->cur < js->end && *js->cur == '"') {
            if (!json_parse_string(js, title, cap)) return false;
        } else {
            if (!json_skip_value(js, 1)) return false;
        }
        json_skip_ws(js);
        if (js->cur >= js->end) return false;
        if (*js->cur == ',') {
            js->cur++;
            continue;
        }
        if (*js->cur == '}') {
            js->cur++;
            return true;
        }
        return false;
    }
    return false;
}

static size_t apply_titles_from_json(const char *path, const sm_outfit_set *outfits,
                                     sm_outfit_catalog *cat) {
    uint8_t *buf = nullptr;
    size_t len = 0;
    if (sm_fs_read_file(path, SM_MAX_JSON_SIZE, false, SM_ERR_IO, &buf, &len, nullptr) != SM_OK) {
        return 0;
    }

    json_stream js = { .cur = (const char *)buf, .end = (const char *)buf + len };
    if ((size_t)(js.end - js.cur) >= 3 &&
        (unsigned char)js.cur[0] == 0xEF &&
        (unsigned char)js.cur[1] == 0xBB &&
        (unsigned char)js.cur[2] == 0xBF) {
        js.cur += 3;
    }
    json_skip_ws(&js);
    if (js.cur >= js.end || *js.cur != '{') {
        free(buf);
        return 0;
    }
    js.cur++;
    json_skip_ws(&js);
    size_t applied = 0;
    if (js.cur < js.end && *js.cur == '}') {
        free(buf);
        return 0;
    }

    while (js.cur < js.end) {
        char uuid_text[64];
        if (!json_parse_string(&js, uuid_text, sizeof(uuid_text))) break;
        json_skip_ws(&js);
        if (js.cur >= js.end || *js.cur != ':') break;
        js.cur++;
        json_skip_ws(&js);

        if (js.cur < js.end && *js.cur == '{') {
            char title[SM_CATALOG_TITLE_CAP];
            if (!read_title_object(&js, title, sizeof(title))) break;
            uint8_t uuid[SM_UUID_SIZE];
            size_t ci = 0;
            if (title[0] != '\0' && sm_uuid_parse(uuid_text, uuid) &&
                sm_outfits_find(outfits, uuid, &ci) && ci < cat->count) {
                sm_copy_text(cat->items[ci].title, sizeof(cat->items[ci].title), title);
                applied++;
            }
        } else {
            if (!json_skip_value(&js, 1)) break;
        }

        json_skip_ws(&js);
        if (js.cur >= js.end) break;
        if (*js.cur == ',') {
            js.cur++;
            continue;
        }
        if (*js.cur == '}') break;
        break;
    }
    free(buf);
    return applied;
}

static int ascii_casecmp(const char *a, const char *b) {
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static int cmp_catalog_item(const void *a, const void *b) {
    const sm_catalog_item *ia = (const sm_catalog_item *)a;
    const sm_catalog_item *ib = (const sm_catalog_item *)b;
    if (ia->category != ib->category) return (int)ia->category - (int)ib->category;
    int c = ascii_casecmp(ia->title, ib->title);
    if (c != 0) return c;
    return memcmp(ia->uuid, ib->uuid, SM_UUID_SIZE);
}

void sm_catalog_init(sm_outfit_catalog *cat) {
    if (!cat) return;
    memset(cat, 0, sizeof(*cat));
    cat->icon_size = 96;
}

void sm_catalog_free(sm_outfit_catalog *cat) {
    if (!cat) return;
    free(cat->items);
    free(cat->atlas_rgba);
    free(cat->game_dir);
    sm_catalog_init(cat);
}

void sm_catalog_build(sm_outfit_catalog *cat, const sm_outfit_set *outfits,
                      const char *preferred_game_dir) {
    if (!cat) return;
    sm_catalog_free(cat);
    if (!outfits) return;

    size_t count = sm_outfits_count(outfits);
    cat->count = count;
    if (count == 0) {
        sm_copy_text(cat->detail, sizeof(cat->detail), "No customization items loaded.");
        return;
    }
    cat->items = (sm_catalog_item *)calloc(count, sizeof(*cat->items));
    if (!cat->items) {
        sm_catalog_free(cat);
        sm_copy_text(cat->detail, sizeof(cat->detail), "Not enough memory to display items.");
        return;
    }

    for (size_t i = 0; i < count; i++) {
        sm_catalog_item *item = &cat->items[i];
        item->outfit_index = i;
        memcpy(item->uuid, sm_outfits_sorted_bytes(outfits) + i * SM_UUID_SIZE, SM_UUID_SIZE);
        const char *key = sm_outfits_key_at(outfits, i);
        const char *title = sm_outfits_title_at(outfits, i);
        item->category = sm_outfit_category_from_key(key);
        sm_copy_text(item->key, sizeof(item->key), key ? key : "");
        if (title && title[0] != '\0') sm_copy_text(item->title, sizeof(item->title), title);
        else title_from_key(key, item->title, sizeof(item->title));
        item->icon_x = -1;
        item->icon_y = -1;
        item->has_icon = false;
    }

    char *game_dir = nullptr;
    if (outfits->source == SM_OUTFITS_SOURCE_LIVE && outfits->source_path) {
        game_dir = game_root_from_source_path(outfits->source_path);
    }
    if (!game_dir && preferred_game_dir && preferred_game_dir[0] != '\0' &&
        sm_fs_is_dir(preferred_game_dir)) {
        game_dir = sm_xstrdup(preferred_game_dir);
    }
    cat->game_dir = game_dir;

    if (game_dir) {
        char *json_path = sm_join_path(
            game_dir, "Data/Gui/Language/English/CustomizationDescriptions.json");
        if (json_path) {
            cat->has_game_titles = apply_titles_from_json(json_path, outfits, cat) > 0;
            free(json_path);
        }

        uint32_t atlas_w = 0, atlas_h = 0;
        uint8_t *atlas = load_icon_atlas(game_dir, &atlas_w, &atlas_h);
        if (atlas) {
            cat->atlas_rgba = atlas;
            cat->atlas_width = atlas_w;
            cat->atlas_height = atlas_h;
            char *xml = load_icon_xml(game_dir);
            if (xml && parse_icon_xml(xml, outfits, cat)) {
                cat->has_icons = true;
            } else {
                free(cat->atlas_rgba);
                cat->atlas_rgba = nullptr;
                cat->atlas_width = 0;
                cat->atlas_height = 0;
            }
            free(xml);
        }
    }

    qsort(cat->items, cat->count, sizeof(*cat->items), cmp_catalog_item);

    if (cat->has_icons) {
        sm_copy_text(cat->detail, sizeof(cat->detail),
                     cat->has_game_titles
                         ? "Photos and names loaded from installed Scrap Mechanic data."
                         : "Photos loaded from the installed Scrap Mechanic cache.");
    } else if (cat->has_game_titles) {
        sm_copy_text(cat->detail, sizeof(cat->detail),
                     "Names loaded from installed game data; outfit photos are unavailable.");
    } else if (outfits->source == SM_OUTFITS_SOURCE_LIVE) {
        sm_copy_text(cat->detail, sizeof(cat->detail),
                     "Names loaded, but outfit photos could not be read from the game cache.");
    } else {
        sm_copy_text(cat->detail, sizeof(cat->detail),
                     "Built-in fallback: photos unavailable. Locate your game folder to load them.");
    }
}
