#include "catalog.h"
#include "fs_util.h"
#include "outfits.h"
#include "prefs.h"
#include "service.h"
#include "steam.h"
#include "unlock.h"

#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

static void make_temp_dir(char out[256]) {
    strcpy(out, "/tmp/smu-test-XXXXXX");
    assert(mkdtemp(out) != nullptr);
}

static void write_bytes(const char *path, const uint8_t *data, size_t len) {
    FILE *fp = fopen(path, "wb");
    assert(fp != nullptr);
    if (len > 0) assert(fwrite(data, 1, len, fp) == len);
    assert(fclose(fp) == 0);
}

static void write_text(const char *path, const char *text) {
    write_bytes(path, (const uint8_t *)text, strlen(text));
}

static uint8_t *read_bytes(const char *path, size_t *out_len) {
    uint8_t *b = nullptr;
    assert(sm_fs_read_file(path, 64u * 1024u * 1024u, false,
                           SM_ERR_IO, &b, out_len, nullptr) == SM_OK);
    return b;
}


static void remove_tree(const char *path) {
    struct stat st;
    if (lstat(path, &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        DIR *dp = opendir(path);
        if (dp) {
            struct dirent *ent;
            while ((ent = readdir(dp)) != nullptr) {
                if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
                char child[1024];
                snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
                remove_tree(child);
            }
            closedir(dp);
        }
        rmdir(path);
    } else {
        unlink(path);
    }
}

static void write_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

/* Literal-only LZ4 block: valid input for the in-project decoder. */
static uint8_t *lz4_literals_encode(const uint8_t *src, size_t len, size_t *out_len) {
    size_t ext = 0;
    if (len >= 15) ext = (len - 15) / 255 + 1;
    size_t total = 1 + ext + len;
    uint8_t *out = (uint8_t *)malloc(total);
    assert(out != nullptr);
    size_t pos = 0;
    if (len < 15) {
        out[pos++] = (uint8_t)(len << 4);
    } else {
        out[pos++] = 0xF0;
        size_t extra = len - 15;
        while (extra >= 255) {
            out[pos++] = 255;
            extra -= 255;
        }
        out[pos++] = (uint8_t)extra;
    }
    if (len > 0) memcpy(out + pos, src, len);
    pos += len;
    assert(pos == total);
    *out_len = total;
    return out;
}

static void write_file_with_prefix(const char *path, const uint8_t *prefix, size_t prefix_len,
                                   const uint8_t *body, size_t body_len) {
    FILE *fp = fopen(path, "wb");
    assert(fp != nullptr);
    if (prefix_len) assert(fwrite(prefix, 1, prefix_len, fp) == prefix_len);
    if (body_len) assert(fwrite(body, 1, body_len, fp) == body_len);
    assert(fclose(fp) == 0);
}

static void load_builtin_or_die(sm_outfit_set *set) {
    sm_outfits_init(set);
    assert(sm_outfits_load_builtin(set) == SM_OK);
}

static void test_outfits(void) {
    sm_outfit_set set;
    load_builtin_or_die(&set);
    assert(set.source == SM_OUTFITS_SOURCE_FALLBACK);
    assert(set.source_path == nullptr);
    assert(sm_outfits_count(&set) == 252);

    const uint8_t *sorted = sm_outfits_sorted_bytes(&set);
    assert(sorted != nullptr);
    for (size_t i = 0; i < sm_outfits_count(&set); i++) {
        if (i > 0) {
            assert(memcmp(sorted + (i - 1) * SM_UUID_SIZE,
                          sorted + i * SM_UUID_SIZE,
                          SM_UUID_SIZE) < 0);
        }
        size_t idx = SIZE_MAX;
        assert(sm_outfits_find(&set, sorted + i * SM_UUID_SIZE, &idx));
        assert(idx == i);
    }

    size_t cat_counts[SM_OUTFIT_CATEGORY_COUNT] = {0};
    bool saw_none = false;
    for (size_t i = 0; i < sm_outfits_count(&set); i++) {
        const char *key = sm_outfits_key_at(&set, i);
        const char *title = sm_outfits_title_at(&set, i);
        assert(key != nullptr && key[0] != '\0');
        assert(title != nullptr && title[0] != '\0');
        sm_outfit_category cat = sm_outfit_category_from_key(key);
        assert(cat < SM_OUTFIT_CATEGORY_COUNT);
        cat_counts[cat]++;
        if (strcmp(key, "outfit_torso_none") == 0) {
            assert(strcmp(title, "None") == 0);
            saw_none = true;
        }
    }
    assert(saw_none);
    assert(cat_counts[SM_OUTFIT_CATEGORY_FACE] == 11);
    assert(cat_counts[SM_OUTFIT_CATEGORY_HAIR] == 14);
    assert(cat_counts[SM_OUTFIT_CATEGORY_FACIAL_HAIR] == 14);
    assert(cat_counts[SM_OUTFIT_CATEGORY_TORSO] == 77);
    assert(cat_counts[SM_OUTFIT_CATEGORY_GLOVES] == 28);
    assert(cat_counts[SM_OUTFIT_CATEGORY_SHOES] == 28);
    assert(cat_counts[SM_OUTFIT_CATEGORY_LEGS] == 28);
    assert(cat_counts[SM_OUTFIT_CATEGORY_HAT] == 25);
    assert(cat_counts[SM_OUTFIT_CATEGORY_BACKPACK] == 27);
    assert(cat_counts[SM_OUTFIT_CATEGORY_OTHER] == 0);
    assert(sm_outfit_category_from_key(nullptr) == SM_OUTFIT_CATEGORY_OTHER);
    assert(sm_outfit_category_from_key("unknown_key") == SM_OUTFIT_CATEGORY_OTHER);
    assert(strcmp(sm_outfit_strip_key_prefix("outfit_torso_mechanic_jacket"), "mechanic_jacket") == 0);
    assert(strcmp(sm_outfit_strip_key_prefix("outfit_custom_item"), "custom_item") == 0);
    assert(strcmp(sm_outfit_category_label(SM_OUTFIT_CATEGORY_TORSO), "Jackets & Tops") == 0);
    assert(strcmp(sm_outfit_category_label(SM_OUTFIT_CATEGORY_BACKPACK), "Backpacks") == 0);

    uint8_t zero[SM_UUID_SIZE] = {0};
    assert(!sm_outfits_find(&set, zero, nullptr));
    assert(!sm_uuid_parse("not-a-uuid", zero));
    assert(!sm_uuid_parse("acc63e3d29cf4f4ba515d126d03746fa", zero));
    assert(sm_uuid_parse("acc63e3d-29cf-4f4b-a515-d126d03746fa", zero));
    sm_outfits_free(&set);
}

static void test_lua_parser(void) {
    const char *lua =
        "-- decoy comment: CUSTOMIZATIONS = { sm.uuid.new(\"00000000-0000-0000-0000-000000000000\") }\n"
        "local decoy = \"CUSTOMIZATIONS = { sm.uuid.new('00000000-0000-0000-0000-000000000000') }\"\n"
        "--[=[ sm.uuid.new(\"aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa\") ]=]\n"
        "CUSTOMIZATIONS = {\n"
        "  outfit_a = sm.uuid.new(\"11111111-1111-4111-8111-111111111111\"), -- { comment }\n"
        "  outfit_b = sm.uuid.new('22222222-2222-4222-8222-222222222222'),\r\n"
        "  outfit_dup = sm.uuid.new(\"11111111-1111-4111-8111-111111111111\"),\n"
        "}\n"
        "local after = 1\n";
    sm_outfit_set set;
    sm_outfits_init(&set);
    assert(sm_outfits_parse_lua(lua, strlen(lua), &set) == SM_OK);
    assert(set.source == SM_OUTFITS_SOURCE_LIVE);
    assert(sm_outfits_count(&set) == 2);

    uint8_t a[SM_UUID_SIZE], b[SM_UUID_SIZE];
    assert(sm_uuid_parse("11111111-1111-4111-8111-111111111111", a));
    assert(sm_uuid_parse("22222222-2222-4222-8222-222222222222", b));
    size_t idx_a = SIZE_MAX, idx_b = SIZE_MAX;
    assert(sm_outfits_find(&set, a, &idx_a));
    assert(sm_outfits_find(&set, b, &idx_b));
    assert(sm_outfits_key_at(&set, idx_b) != nullptr &&
           strcmp(sm_outfits_key_at(&set, idx_b), "outfit_b") == 0);
    assert(sm_outfits_title_at(&set, idx_b) == nullptr);
    const char *key_a = sm_outfits_key_at(&set, idx_a);
    assert(key_a != nullptr &&
           (strcmp(key_a, "outfit_a") == 0 || strcmp(key_a, "outfit_dup") == 0));
    sm_outfits_free(&set);

    /* Nested table entry and leading call should still capture the real outer key. */
    const char *nested_lua =
        "CUSTOMIZATIONS = {\n"
        "  helper(ignored), outfit_hat_real = { uuid = sm.uuid.new(\"33333333-3333-4333-8333-333333333333\") }\n"
        "}\n";
    sm_outfits_init(&set);
    assert(sm_outfits_parse_lua(nested_lua, strlen(nested_lua), &set) == SM_OK);
    assert(sm_outfits_count(&set) == 1);
    assert(strcmp(sm_outfits_key_at(&set, 0), "outfit_hat_real") == 0);
    sm_outfits_free(&set);

    /* Unterminated string inside table must fail cleanly. */
    const char *unterm = "CUSTOMIZATIONS = { x = sm.uuid.new(\"11111111-1111-4111-8111-111111111111";
    sm_outfits_init(&set);
    assert(sm_outfits_parse_lua(unterm, strlen(unterm), &set) == SM_ERR_GAME_PARSE);
    sm_outfits_free(&set);

    const char *bad_uuid =
        "CUSTOMIZATIONS = { x = sm.uuid.new(\"11111111-1111-4111-8111-11111111111z\") }\n";
    sm_outfits_init(&set);
    assert(sm_outfits_parse_lua(bad_uuid, strlen(bad_uuid), &set) == SM_ERR_GAME_PARSE);
    sm_outfits_free(&set);

    const char *empty = "CUSTOMIZATIONS = {}\n";
    sm_outfits_init(&set);
    assert(sm_outfits_parse_lua(empty, strlen(empty), &set) == SM_ERR_NO_OUTFITS);
    sm_outfits_free(&set);

    const char *missing = "OTHER = {}\n";
    sm_outfits_init(&set);
    assert(sm_outfits_parse_lua(missing, strlen(missing), &set) == SM_ERR_GAME_PARSE);
    sm_outfits_free(&set);
}

static void test_crc_vector(void) {
    const uint8_t vec[] = "123456789";
    uint32_t crc = sm_crc32_update(0, vec, 9);
    assert(crc == 0xCBF43926u);
    uint32_t c2 = sm_crc32_update(0, vec, 4);
    c2 = sm_crc32_update(c2, vec + 4, 5);
    assert(c2 == 0xCBF43926u);
}

static void test_codec_and_errors(void) {
    sm_outfit_set set;
    load_builtin_or_die(&set);

    uint8_t *full = nullptr;
    size_t full_len = 0;
    assert(sm_unlock_generate_all("76561198000000000", &set, &full, &full_len) == SM_OK);
    assert(full_len == SM_UNLOCK_HEADER_SIZE + 252u * SM_UUID_SIZE);
    assert(full[3] == 1 && full[11] == 252);
    assert(sm_unlock_verify_crc(full, full_len, "76561198000000000") == SM_OK);
    assert(sm_unlock_verify_crc(full, full_len, "76561198000000001") == SM_ERR_CRC_MISMATCH);

    bool present[252];
    size_t present_count = 0;
    assert(sm_unlock_presence_buf(&set, full, full_len, present, &present_count) == SM_OK);
    assert(present_count == 252);
    for (size_t i = 0; i < 252; i++) assert(present[i]);

    uint8_t *tampered = (uint8_t *)malloc(full_len);
    assert(tampered != nullptr);
    memcpy(tampered, full, full_len);
    tampered[full_len - 1] ^= 0xFF;
    assert(sm_unlock_verify_crc(tampered, full_len, "76561198000000000") == SM_ERR_CRC_MISMATCH);
    free(tampered);

    size_t before = 0, missing = 0;
    assert(sm_unlock_inspect_buf(&set, full, full_len, &before, &missing) == SM_OK);
    assert(before == 252 && missing == 0);

    uint8_t tiny[3] = {0, 1, 2};
    assert(sm_unlock_inspect_buf(&set, tiny, sizeof(tiny), nullptr, nullptr) == SM_ERR_TOO_SMALL);
    uint8_t bad_magic[12] = {0};
    assert(sm_unlock_inspect_buf(&set, bad_magic, sizeof(bad_magic), nullptr, nullptr) == SM_ERR_BAD_MAGIC);
    uint8_t huge[12] = {0, 0, 0, 1, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF};
    assert(sm_unlock_inspect_buf(&set, huge, sizeof(huge), nullptr, nullptr) == SM_ERR_TRUNCATED);
    assert(sm_unlock_verify_crc(huge, sizeof(huge), "76561198000000000") == SM_ERR_TRUNCATED);

    uint64_t id = 0;
    assert(sm_parse_steam_id64(" 76561198000000000\n", &id) == SM_OK && id == 76561198000000000ULL);
    assert(sm_parse_steam_id64("-1", &id) == SM_ERR_BAD_STEAM_ID);
    assert(sm_parse_steam_id64("+1", &id) == SM_ERR_BAD_STEAM_ID);
    assert(sm_parse_steam_id64("", &id) == SM_ERR_BAD_STEAM_ID);
    assert(sm_parse_steam_id64("abc", &id) == SM_ERR_BAD_STEAM_ID);
    assert(sm_parse_steam_id64("99999999999999999999999", &id) == SM_ERR_BAD_STEAM_ID);

    char sid[32];
    assert(sm_unlock_extract_steam_id("/a/User_111/b/User_222/unlock", sid, sizeof(sid)) == SM_OK);
    assert(strcmp(sid, "222") == 0);
    assert(sm_unlock_extract_steam_id("/a/User_123abc/unlock", sid, sizeof(sid)) == SM_ERR_NO_STEAM_ID);
    assert(sm_unlock_extract_steam_id("/tmp/nothing", sid, sizeof(sid)) == SM_ERR_NO_STEAM_ID);

    if (access("testdata/unlock.golden", R_OK) == 0) {
        size_t gl = 0;
        uint8_t *gb = read_bytes("testdata/unlock.golden", &gl);
        assert(gl == full_len && memcmp(gb, full, full_len) == 0);
        free(gb);
        puts("  [golden parity verified]");
    }

    free(full);
    sm_outfits_free(&set);
}

static void test_service_lifecycle(void) {
    sm_outfit_set set;
    load_builtin_or_die(&set);

    char dir[256], udir[512], fp[540], bak[550];
    make_temp_dir(dir);
    snprintf(udir, sizeof(udir), "%s/User_76561198000000000", dir);
    assert(mkdir(udir, 0755) == 0);
    snprintf(fp, sizeof(fp), "%s/unlock", udir);
    snprintf(bak, sizeof(bak), "%s.bak", fp);

    uint8_t *seed = nullptr;
    size_t seed_len = 0;
    assert(sm_unlock_generate("76561198000000000", sm_outfits_sorted_bytes(&set), 3,
                              &seed, &seed_len) == SM_OK);
    write_bytes(fp, seed, seed_len);
    assert(chmod(fp, 0600) == 0);

    sm_result r;
    assert(sm_service_inspect(fp, &set, &r) == SM_OK);
    assert(r.before == 3 && r.total == 252 && r.added == 249 && r.crc_valid);
    assert(strcmp(r.steam_id, "76561198000000000") == 0);

    bool *flags = nullptr;
    size_t flag_count = 0;
    assert(sm_service_presence(fp, &set, &flags, &flag_count) == SM_OK);
    assert(flag_count == 252);
    for (size_t i = 0; i < 252; i++) assert(flags[i] == (i < 3));
    free(flags);

    assert(sm_service_unlock(fp, &set, &r) == SM_OK);
    assert(r.before == 3 && r.after == 252 && r.added == 249 && r.has_backup && r.crc_valid);

    flags = nullptr;
    flag_count = 0;
    assert(sm_service_presence(fp, &set, &flags, &flag_count) == SM_OK);
    assert(flag_count == 252);
    for (size_t i = 0; i < 252; i++) assert(flags[i]);
    free(flags);

    struct stat st1, st2;
    assert(stat(fp, &st1) == 0 && (st1.st_mode & 0777) == 0600);
    assert(stat(bak, &st2) == 0 && (st2.st_mode & 0777) == 0600);

    size_t bl = 0;
    uint8_t *bb = read_bytes(bak, &bl);
    assert(bl == seed_len && memcmp(bb, seed, seed_len) == 0);
    free(bb);

    DIR *dp = opendir(udir);
    assert(dp != nullptr);
    struct dirent *ent;
    while ((ent = readdir(dp)) != nullptr) {
        assert(strncmp(ent->d_name, ".unlock-", 8) != 0);
    }
    closedir(dp);

    struct utimbuf ut = { .actime = 1577934245, .modtime = 1577934245 };
    assert(utime(fp, &ut) == 0);
    assert(sm_service_unlock(fp, &set, &r) == SM_OK);
    assert(r.added == 0 && r.before == 252 && r.after == 252 && r.crc_valid);
    struct stat st3;
    assert(stat(fp, &st3) == 0 && st3.st_mtime == 1577934245);

    assert(sm_service_restore(fp, &set, &r) == SM_OK);
    assert(r.before == 3 && r.added == 249 && r.crc_valid);
    size_t rl = 0;
    uint8_t *rb = read_bytes(fp, &rl);
    assert(rl == seed_len && memcmp(rb, seed, seed_len) == 0);
    free(rb);

    free(seed);
    unlink(fp); unlink(bak); rmdir(udir); rmdir(dir);
    sm_outfits_free(&set);
}

static void test_crc_repair_and_unknown_uuids(void) {
    sm_outfit_set set;
    load_builtin_or_die(&set);

    char dir[256], udir[512], fp[540];
    make_temp_dir(dir);
    snprintf(udir, sizeof(udir), "%s/User_76561198000000002", dir);
    assert(mkdir(udir, 0755) == 0);
    snprintf(fp, sizeof(fp), "%s/unlock", udir);

    /* Case 1: Fully unlocked file copied from another SteamID -> bad CRC must be detected & repaired. */
    uint8_t *wrong_sid = nullptr;
    size_t wrong_len = 0;
    assert(sm_unlock_generate_all("76561198000000001", &set, &wrong_sid, &wrong_len) == SM_OK);
    write_bytes(fp, wrong_sid, wrong_len);
    free(wrong_sid);

    sm_result r;
    assert(sm_service_inspect(fp, &set, &r) == SM_OK);
    assert(r.added == 0 && !r.crc_valid);
    assert(sm_service_unlock(fp, &set, &r) == SM_OK);
    assert(r.crc_valid && r.after == 252 && r.has_backup);

    size_t repaired_len = 0;
    uint8_t *repaired = read_bytes(fp, &repaired_len);
    assert(sm_unlock_verify_crc(repaired, repaired_len, "76561198000000002") == SM_OK);
    free(repaired);

    /* Case 2: Valid CRC file with an unknown/legacy UUID must preserve it on unlock. */
    uint8_t unknown[SM_UUID_SIZE] = {
        0xFE, 0xED, 0xFA, 0xCE, 0xDE, 0xAD, 0xBE, 0xEF,
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08
    };
    uint8_t seed_uuids[2 * SM_UUID_SIZE];
    memcpy(seed_uuids, sm_outfits_sorted_bytes(&set), SM_UUID_SIZE);
    memcpy(seed_uuids + SM_UUID_SIZE, unknown, SM_UUID_SIZE);

    uint8_t *with_unknown = nullptr;
    size_t with_unknown_len = 0;
    assert(sm_unlock_generate("76561198000000002", seed_uuids, 2,
                              &with_unknown, &with_unknown_len) == SM_OK);
    write_bytes(fp, with_unknown, with_unknown_len);
    free(with_unknown);

    assert(sm_service_inspect(fp, &set, &r) == SM_OK);
    assert(r.crc_valid && r.before == 2 && r.added == 251);
    assert(sm_service_unlock(fp, &set, &r) == SM_OK);
    assert(r.crc_valid && r.after == 253 && r.added == 251);

    size_t merged_len = 0;
    uint8_t *merged = read_bytes(fp, &merged_len);
    assert(merged_len == SM_UNLOCK_HEADER_SIZE + 253u * SM_UUID_SIZE);
    assert(sm_unlock_verify_crc(merged, merged_len, "76561198000000002") == SM_OK);
    bool found_unknown = false;
    for (size_t i = 0; i < 253; i++) {
        if (memcmp(merged + SM_UNLOCK_HEADER_SIZE + i * SM_UUID_SIZE, unknown, SM_UUID_SIZE) == 0) {
            found_unknown = true;
            break;
        }
    }
    assert(found_unknown);
    free(merged);

    /* Case 3: Directory at unlock.bak must fail cleanly instead of reporting SM_OK. */
    char bak_dir[560];
    snprintf(bak_dir, sizeof(bak_dir), "%s.bak", fp);
    unlink(bak_dir);
    assert(mkdir(bak_dir, 0755) == 0);
    assert(!sm_service_has_backup(fp));
    uint8_t *seed1 = nullptr;
    size_t seed1_len = 0;
    assert(sm_unlock_generate("76561198000000002", sm_outfits_sorted_bytes(&set), 1,
                              &seed1, &seed1_len) == SM_OK);
    write_bytes(fp, seed1, seed1_len);
    free(seed1);
    assert(sm_service_unlock(fp, &set, &r) == SM_ERR_IO);

    remove_tree(dir);
    sm_outfits_free(&set);
}

static void test_dynamic_small_set(void) {
    const char *lua =
        "CUSTOMIZATIONS = {\n"
        " a = sm.uuid.new(\"11111111-1111-4111-8111-111111111111\"),\n"
        " b = sm.uuid.new(\"22222222-2222-4222-8222-222222222222\"),\n"
        " c = sm.uuid.new(\"33333333-3333-4333-8333-333333333333\"),\n"
        "}\n";
    sm_outfit_set set;
    sm_outfits_init(&set);
    assert(sm_outfits_parse_lua(lua, strlen(lua), &set) == SM_OK);
    assert(sm_outfits_count(&set) == 3);

    char dir[256], udir[512], fp[540];
    make_temp_dir(dir);
    snprintf(udir, sizeof(udir), "%s/User_76561198000000000", dir);
    assert(mkdir(udir, 0755) == 0);
    snprintf(fp, sizeof(fp), "%s/unlock", udir);

    uint8_t *seed = nullptr;
    size_t seed_len = 0;
    assert(sm_unlock_generate("76561198000000000", sm_outfits_sorted_bytes(&set), 1,
                              &seed, &seed_len) == SM_OK);
    write_bytes(fp, seed, seed_len);

    sm_result r;
    assert(sm_service_inspect(fp, &set, &r) == SM_OK);
    assert(r.before == 1 && r.total == 3 && r.added == 2);
    assert(sm_service_unlock(fp, &set, &r) == SM_OK);
    assert(r.after == 3 && r.added == 2);
    assert(sm_service_inspect(fp, &set, &r) == SM_OK);
    assert(r.added == 0 && r.total == 3);

    size_t len = 0;
    uint8_t *data = read_bytes(fp, &len);
    assert(len == SM_UNLOCK_HEADER_SIZE + 3u * SM_UUID_SIZE);
    assert(sm_unlock_verify_crc(data, len, "76561198000000000") == SM_OK);
    free(data);
    free(seed);
    unlink(fp);
    char bak[550];
    snprintf(bak, sizeof(bak), "%s.bak", fp);
    unlink(bak);
    rmdir(udir);
    rmdir(dir);
    sm_outfits_free(&set);
}

static void test_steam_find(void) {
    char dir[256], sym[300], u1[320], u2[320], u3[320], bad[320], f1[340], f2[340], f3[340], fbad[340];
    make_temp_dir(dir);
    snprintf(sym, sizeof(sym), "%s-sym", dir);
    assert(symlink(dir, sym) == 0);

    snprintf(u1, sizeof(u1), "%s/User_222", dir);
    snprintf(u2, sizeof(u2), "%s/User_111", dir);
    snprintf(u3, sizeof(u3), "%s/User_333", dir);
    snprintf(bad, sizeof(bad), "%s/NotAUser", dir);
    assert(mkdir(u1, 0755) == 0 && mkdir(u2, 0755) == 0 && mkdir(u3, 0755) == 0 && mkdir(bad, 0755) == 0);

    snprintf(f1, sizeof(f1), "%s/unlock", u1);
    snprintf(f2, sizeof(f2), "%s/unlock", u2);
    snprintf(f3, sizeof(f3), "%s/other", u3);
    snprintf(fbad, sizeof(fbad), "%s/unlock", bad);
    const uint8_t x = 'x';
    write_bytes(f1, &x, 1); write_bytes(f2, &x, 1); write_bytes(f3, &x, 1); write_bytes(fbad, &x, 1);

    const char *dirs[3] = { "/nonexistent-smu-dir", sym, dir };
    sm_path_list found = sm_steam_find_unlock_files_in(dirs, 3);
    assert(found.count == 2);
    assert(strstr(found.items[0], "User_111/unlock") != nullptr);
    assert(strstr(found.items[1], "User_222/unlock") != nullptr);
    sm_path_list_free(&found);

    unlink(f1); unlink(f2); unlink(f3); unlink(fbad);
    rmdir(u1); rmdir(u2); rmdir(u3); rmdir(bad);
    unlink(sym); rmdir(dir);
}

static void test_steam_library_discovery(void) {
    char root[256], lib2[300], vdf_dir[320], vdf[360];
    make_temp_dir(root);
    snprintf(lib2, sizeof(lib2), "%s-secondary", root);
    assert(mkdir(lib2, 0755) == 0);

    snprintf(vdf_dir, sizeof(vdf_dir), "%s/steamapps", root);
    sm_mkdir_p(vdf_dir);
    snprintf(vdf, sizeof(vdf), "%s/libraryfolders.vdf", vdf_dir);

    char vdf_text[2048];
    snprintf(vdf_text, sizeof(vdf_text),
             "\"libraryfolders\"\n"
             "{\n"
             "  \"0\"\n"
             "  {\n"
             "    \"path\" \"%s\"\n"
             "    \"apps\" { \"387990\" \"1\" }\n"
             "  }\n"
             "  \"1\"\n"
             "  {\n"
             "    \"path\" \"%s\"\n"
             "  }\n"
             "}\n", root, lib2);
    write_text(vdf, vdf_text);

    sm_path_list paths = {0};
    assert(sm_steam_read_library_folders(vdf, &paths) == SM_OK);
    assert(paths.count == 2);
    assert(strcmp(paths.items[0], root) == 0);
    assert(strcmp(paths.items[1], lib2) == 0);

    /* Ensure /steamapps-old doesn't falsely match as a Steam library root. */
    assert(setenv("STEAM_COMPAT_DATA_PATH", "/tmp/steamapps-old/compatdata/387990", 1) == 0);
    sm_path_list roots = sm_steam_roots();
    for (size_t i = 0; i < roots.count; i++) {
        assert(strcmp(roots.items[i], "/tmp") != 0);
    }
    sm_path_list_free(&roots);
    unsetenv("STEAM_COMPAT_DATA_PATH");

    char game_dir[600];
    snprintf(game_dir, sizeof(game_dir),
             "%s/steamapps/common/Scrap Mechanic", lib2);
    char lua_dir[720], lua_path[800];
    snprintf(lua_dir, sizeof(lua_dir), "%s/Survival/Scripts/game", game_dir);
    sm_mkdir_p(lua_dir);
    snprintf(lua_path, sizeof(lua_path), "%s/survival_items.lua", lua_dir);
    write_text(lua_path,
               "CUSTOMIZATIONS = {\n"
               " one = sm.uuid.new(\"12345678-1234-4234-8234-123456789abc\")\n"
               "}\n");

    const char *libraries[2] = { root, lib2 };
    sm_path_list games = sm_steam_find_game_files_in(libraries, 2);
    assert(games.count == 1);
    assert(strcmp(games.items[0], lua_path) == 0);
    sm_path_list_free(&games);

    sm_outfit_set set;
    sm_outfits_init(&set);
    assert(sm_outfits_load_from_game_dir(game_dir, &set) == SM_OK);
    assert(set.source == SM_OUTFITS_SOURCE_LIVE);
    assert(set.source_path != nullptr && strcmp(set.source_path, lua_path) == 0);
    assert(sm_outfits_count(&set) == 1);
    sm_outfits_free(&set);

    sm_path_list_free(&paths);
    unlink(lua_path);
    rmdir(lua_dir);
    char scripts_dir[720], survival_dir[720], common_dir[720], steamapps2[720];
    snprintf(scripts_dir, sizeof(scripts_dir), "%s/Survival/Scripts", game_dir);
    snprintf(survival_dir, sizeof(survival_dir), "%s/Survival", game_dir);
    snprintf(common_dir, sizeof(common_dir), "%s/steamapps/common", lib2);
    snprintf(steamapps2, sizeof(steamapps2), "%s/steamapps", lib2);
    rmdir(scripts_dir); rmdir(survival_dir); rmdir(game_dir); rmdir(common_dir); rmdir(steamapps2);
    unlink(vdf); rmdir(vdf_dir);
    rmdir(lib2); rmdir(root);
}


static void test_catalog_synthetic_game(void) {
    static const char *const UUID_JACKET = "11111111-1111-4111-8111-111111111111";
    static const char *const UUID_HAT    = "22222222-2222-4222-8222-222222222222";
    static const char *const UUID_BOOTS  = "33333333-3333-4333-8333-333333333333";

    char tmp[256];
    make_temp_dir(tmp);
    char game_dir[512], lua_dir[768], lua_path[1024];
    char cbo_dir[768], cbo_path[1024];
    char tco_dir[768], tco_path[1024];
    char json_dir[768], json_path[1024];
    snprintf(game_dir, sizeof(game_dir), "%s/game", tmp);
    snprintf(lua_dir, sizeof(lua_dir), "%s/Survival/Scripts/game", game_dir);
    snprintf(lua_path, sizeof(lua_path), "%s/survival_items.lua", lua_dir);
    snprintf(cbo_dir, sizeof(cbo_dir), "%s/Cache/Bundle", game_dir);
    snprintf(cbo_path, sizeof(cbo_path), "%s/customization_data.cbo", cbo_dir);
    snprintf(tco_dir, sizeof(tco_dir), "%s/Cache/Textures", game_dir);
    snprintf(tco_path, sizeof(tco_path), "%s/CustomizationIconMap_TEST.tco", tco_dir);
    snprintf(json_dir, sizeof(json_dir), "%s/Data/Gui/Language/English", game_dir);
    snprintf(json_path, sizeof(json_path), "%s/CustomizationDescriptions.json", json_dir);
    sm_mkdir_p(lua_dir);
    sm_mkdir_p(cbo_dir);
    sm_mkdir_p(tco_dir);
    sm_mkdir_p(json_dir);

    char lua[512];
    snprintf(lua, sizeof(lua),
             "CUSTOMIZATIONS = {\n"
             "  outfit_torso_synthetic_jacket = sm.uuid.new(\"%s\"),\n"
             "  outfit_hat_synthetic_hat = sm.uuid.new(\"%s\"),\n"
             "  outfit_shoes_synthetic_boots = sm.uuid.new(\"%s\"),\n"
             "}\n", UUID_JACKET, UUID_HAT, UUID_BOOTS);
    write_text(lua_path, lua);

    char json[1024];
    snprintf(json, sizeof(json),
             "{\n"
             "  \"%s\": { \"ignored\": [1, 2, 3], \"flag\": true/*c*/, \"title\": \"Synthetic Jacket \\uD83D\\uDE00\" },\n"
             "  \"%s\": { \"title\": \"Synthetic Hat\" },\n"
             "  \"%s\": { \"title\": \"Synthetic Boots\" }\n"
             "}\n", UUID_JACKET, UUID_HAT, UUID_BOOTS);
    write_text(json_path, json);

    char xml[1024];
    snprintf(xml, sizeof(xml),
             "<Resource type=\"ResourceImageSet\" name=\"CustomizationIconMap\">"
             "<Group size=\"96 96\">"
             "<Index name=\"%s_male\"><Frame point=\"0 0\"/></Index>"
             "<Index name=\"%s_female\"><Frame point=\"96 0\"/></Index>"
             "</Group></Resource>", UUID_JACKET, UUID_HAT);

    uint8_t payload[2048];
    const char *prefix = "PREFIX-DATA";
    size_t prefix_len = strlen(prefix);
    memcpy(payload, prefix, prefix_len);
    size_t xml_len = strlen(xml);
    memcpy(payload + prefix_len, xml, xml_len + 1);
    size_t payload_len = prefix_len + xml_len + 1;

    size_t cbo_comp_len = 0;
    uint8_t *cbo_comp = lz4_literals_encode(payload, payload_len, &cbo_comp_len);
    uint8_t cbo_header[20];
    write_u32_le(cbo_header + 0, 1);
    write_u32_le(cbo_header + 4, 4);
    write_u32_le(cbo_header + 8, (uint32_t)cbo_comp_len);
    write_u32_le(cbo_header + 12, (uint32_t)payload_len);
    write_u32_le(cbo_header + 16, 1);
    write_file_with_prefix(cbo_path, cbo_header, sizeof(cbo_header), cbo_comp, cbo_comp_len);
    free(cbo_comp);

    /* Encode a 192x96 RGBA atlas using real LZ4 matches (overlapping + non-overlapping)
     * plus trailing bytes to exercise realloc shrinking. */
    uint32_t atlas_w = 192, atlas_h = 96;
    size_t pixels = (size_t)atlas_w * atlas_h * 4u;
    size_t row_bytes = (size_t)atlas_w * 4u; /* 768 bytes */
    size_t rem_bytes = pixels - row_bytes;   /* 95 * 768 bytes */
    size_t tail_bytes = 16;
    uint8_t lz4_buf[2048];
    size_t lp = 0;
    /* 4 red bytes + overlapping match 380 (token 0x4F, extra 361 = 255 + 106) */
    lz4_buf[lp++] = 0x4F;
    lz4_buf[lp++] = 255; lz4_buf[lp++] = 0; lz4_buf[lp++] = 0; lz4_buf[lp++] = 255;
    lz4_buf[lp++] = 4; lz4_buf[lp++] = 0;
    lz4_buf[lp++] = 255; lz4_buf[lp++] = 106;
    /* 4 green bytes + overlapping match 380 */
    lz4_buf[lp++] = 0x4F;
    lz4_buf[lp++] = 0; lz4_buf[lp++] = 255; lz4_buf[lp++] = 0; lz4_buf[lp++] = 255;
    lz4_buf[lp++] = 4; lz4_buf[lp++] = 0;
    lz4_buf[lp++] = 255; lz4_buf[lp++] = 106;
    /* 95 non-overlapping row copies (offset=768, match=768 => 768-4-15 = 749 = 255+255+239) */
    for (int r = 0; r < 95; r++) {
        lz4_buf[lp++] = 0x0F;
        lz4_buf[lp++] = (uint8_t)(row_bytes & 0xFFu);
        lz4_buf[lp++] = (uint8_t)((row_bytes >> 8) & 0xFFu);
        lz4_buf[lp++] = 255; lz4_buf[lp++] = 255; lz4_buf[lp++] = 239;
    }
    /* Trailing 16 literal bytes (triggers uncompressed != pixels shrink path) */
    lz4_buf[lp++] = 0xF0;
    lz4_buf[lp++] = (uint8_t)(tail_bytes - 15);
    memset(lz4_buf + lp, 0xAA, tail_bytes);
    lp += tail_bytes;

    uint8_t tco_header[48] = {0};
    write_u32_le(tco_header + 0, 4);
    write_u32_le(tco_header + 12, 24);
    write_u32_le(tco_header + 16, (uint32_t)lp);
    write_u32_le(tco_header + 20, (uint32_t)(row_bytes + rem_bytes + tail_bytes));
    write_u32_le(tco_header + 24, 2);
    write_u32_le(tco_header + 28, atlas_w);
    write_u32_le(tco_header + 32, atlas_h);
    write_file_with_prefix(tco_path, tco_header, sizeof(tco_header), lz4_buf, lp);

    sm_outfit_set set;
    sm_outfits_init(&set);
    assert(sm_outfits_load_from_game_dir(game_dir, &set) == SM_OK);
    assert(set.source == SM_OUTFITS_SOURCE_LIVE);
    assert(sm_outfits_count(&set) == 3);

    sm_outfit_catalog cat;
    sm_catalog_init(&cat);
    sm_catalog_build(&cat, &set, nullptr);
    assert(cat.count == 3);
    assert(cat.has_icons);
    assert(cat.has_game_titles);
    assert(cat.atlas_width == 192 && cat.atlas_height == 96);
    assert(cat.icon_size == 96);
    assert(cat.atlas_rgba != nullptr);
    assert(cat.atlas_rgba[0] == 255 && cat.atlas_rgba[1] == 0 &&
           cat.atlas_rgba[2] == 0 && cat.atlas_rgba[3] == 255);
    size_t last_row_green = (95u * 192u + 96u) * 4u;
    assert(cat.atlas_rgba[last_row_green + 0] == 0 && cat.atlas_rgba[last_row_green + 1] == 255 &&
           cat.atlas_rgba[last_row_green + 2] == 0 && cat.atlas_rgba[last_row_green + 3] == 255);
    assert(strstr(cat.detail, "Photos and names") != nullptr);

    const sm_catalog_item *jacket = nullptr;
    const sm_catalog_item *hat = nullptr;
    const sm_catalog_item *boots = nullptr;
    for (size_t i = 0; i < cat.count; i++) {
        if (strcmp(cat.items[i].title, "Synthetic Jacket \xF0\x9F\x98\x80") == 0) jacket = &cat.items[i];
        if (strcmp(cat.items[i].title, "Synthetic Hat") == 0) hat = &cat.items[i];
        if (strcmp(cat.items[i].title, "Synthetic Boots") == 0) boots = &cat.items[i];
    }
    assert(jacket && hat && boots);
    assert(jacket->category == SM_OUTFIT_CATEGORY_TORSO);
    assert(strcmp(jacket->key, "outfit_torso_synthetic_jacket") == 0);
    assert(jacket->has_icon && jacket->icon_x == 0 && jacket->icon_y == 0);
    assert(hat->category == SM_OUTFIT_CATEGORY_HAT);
    assert(hat->has_icon && hat->icon_x == 96 && hat->icon_y == 0);
    assert(boots->category == SM_OUTFIT_CATEGORY_SHOES);
    assert(!boots->has_icon && boots->icon_x == -1 && boots->icon_y == -1);

    sm_catalog_free(&cat);
    sm_outfits_free(&set);
    remove_tree(tmp);
}

static void test_catalog_fallback(void) {
    sm_outfit_set set;
    load_builtin_or_die(&set);

    sm_outfit_catalog cat;
    sm_catalog_init(&cat);
    sm_catalog_build(&cat, &set, nullptr);
    assert(cat.count == 252);
    assert(!cat.has_icons);
    assert(!cat.has_game_titles);
    assert(cat.atlas_rgba == nullptr);
    assert(strstr(cat.detail, "Built-in fallback") != nullptr);
    const sm_catalog_item *jacket = nullptr;
    for (size_t i = 0; i < cat.count; i++) {
        assert(cat.items[i].title[0] != '\0');
        assert(cat.items[i].key[0] != '\0');
        assert(!cat.items[i].has_icon);
        if (strcmp(cat.items[i].title, "Mechanic Jacket") == 0) jacket = &cat.items[i];
    }
    assert(jacket != nullptr && jacket->category == SM_OUTFIT_CATEGORY_TORSO);
    sm_catalog_free(&cat);

    char tmp[256];
    make_temp_dir(tmp);
    char json_dir[512], json_path[768];
    snprintf(json_dir, sizeof(json_dir), "%s/Data/Gui/Language/English", tmp);
    snprintf(json_path, sizeof(json_path), "%s/CustomizationDescriptions.json", json_dir);
    sm_mkdir_p(json_dir);
    write_text(json_path,
               "{ \"e50b3ceb-aa46-4f3e-8343-f28b6cbe34d0\": "
               "{ \"title\": \"Mechanic Jacket Live\" } }\n");

    sm_catalog_init(&cat);
    sm_catalog_build(&cat, &set, tmp);
    assert(cat.count == 252);
    assert(cat.has_game_titles);
    assert(!cat.has_icons);
    assert(cat.atlas_rgba == nullptr);
    assert(strstr(cat.detail, "photos are unavailable") != nullptr);
    bool saw_live_title = false;
    for (size_t i = 0; i < cat.count; i++) {
        if (strcmp(cat.items[i].title, "Mechanic Jacket Live") == 0) {
            assert(cat.items[i].category == SM_OUTFIT_CATEGORY_TORSO);
            saw_live_title = true;
        }
    }
    assert(saw_live_title);
    sm_catalog_free(&cat);
    remove_tree(tmp);
    sm_outfits_free(&set);
}

static void test_prefs_roundtrip(void) {
    char tmp[256];
    make_temp_dir(tmp);
    const char *old_xdg = getenv("XDG_CONFIG_HOME");
    char *saved_xdg = old_xdg ? sm_xstrdup(old_xdg) : nullptr;
    assert(setenv("XDG_CONFIG_HOME", tmp, 1) == 0);

    char buf[256];
    assert(!sm_prefs_load_last_dir(buf, sizeof(buf)));
    assert(!sm_prefs_load_game_dir(buf, sizeof(buf)));

    sm_prefs_save_last_dir("/tmp/example/User_123");
    sm_prefs_save_game_dir("/opt/Scrap Mechanic");
    assert(sm_prefs_load_last_dir(buf, sizeof(buf)));
    assert(strcmp(buf, "/tmp/example/User_123") == 0);
    assert(sm_prefs_load_game_dir(buf, sizeof(buf)));
    assert(strcmp(buf, "/opt/Scrap Mechanic") == 0);

    if (saved_xdg) {
        setenv("XDG_CONFIG_HOME", saved_xdg, 1);
        free(saved_xdg);
    } else {
        unsetenv("XDG_CONFIG_HOME");
    }
    remove_tree(tmp);
}

static void test_fs_util(void) {
    char *p = sm_parent_dir_of("/a/b/unlock");
    assert(strcmp(p, "/a/b") == 0);
    free(p);
    p = sm_parent_dir_of("/unlock");
    assert(strcmp(p, "/") == 0);
    free(p);
    p = sm_parent_dir_of("unlock");
    assert(strcmp(p, ".") == 0);
    free(p);

    char *j = sm_join_path("/a/b/", "/c/d");
    assert(strcmp(j, "/a/b/c/d") == 0);
    free(j);
    j = sm_join_path("/a/b", "c/d");
    assert(strcmp(j, "/a/b/c/d") == 0);
    free(j);

    char trim_buf[] = "  \t hello world \r\n ";
    sm_trim_inplace(trim_buf);
    assert(strcmp(trim_buf, "hello world") == 0);
}

int main(void) {
    test_fs_util();
    test_outfits();
    test_lua_parser();
    test_crc_vector();
    test_codec_and_errors();
    test_service_lifecycle();
    test_crc_repair_and_unknown_uuids();
    test_dynamic_small_set();
    test_steam_find();
    test_steam_library_discovery();
    test_catalog_synthetic_game();
    test_catalog_fallback();
    test_prefs_roundtrip();
    puts("All tests passed.");
    return 0;
}
