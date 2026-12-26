#include "outfits.h"
#include "service.h"
#include "steam.h"
#include "unlock.h"

#include <assert.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

static void make_temp_dir(char out[256]) {
    strcpy(out, "/tmp/smu-test-XXXXXX");
    assert(mkdtemp(out) != NULL);
}

static void write_bytes(const char *path, const uint8_t *data, size_t len) {
    FILE *fp = fopen(path, "wb");
    assert(fp != NULL);
    if (len > 0) assert(fwrite(data, 1, len, fp) == len);
    assert(fclose(fp) == 0);
}

static uint8_t *read_bytes(const char *path, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    assert(fp != NULL);
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    assert(sz >= 0);
    fseek(fp, 0, SEEK_SET);
    uint8_t *b = (uint8_t *)malloc(sz ? (size_t)sz : 1);
    assert(b != NULL);
    if (sz > 0) assert(fread(b, 1, (size_t)sz, fp) == (size_t)sz);
    fclose(fp);
    *out_len = (size_t)sz;
    return b;
}

static void test_outfits(void) {
    const uint8_t *sorted = sm_outfits_sorted_bytes();
    for (size_t i = 0; i < SM_OUTFIT_COUNT; i++) {
        if (i > 0) {
            assert(memcmp(sorted + (i - 1) * SM_UUID_SIZE,
                          sorted + i * SM_UUID_SIZE,
                          SM_UUID_SIZE) < 0);
        }
        assert(sm_outfits_find(sorted + i * SM_UUID_SIZE) == (int)i);
    }
    uint8_t zero[SM_UUID_SIZE] = {0};
    assert(sm_outfits_find(zero) == -1);
}

static void test_crc_vector(void) {
    const uint8_t vec[] = "123456789";
    uint32_t crc = sm_crc32_update(0, vec, 9);
    assert(crc == 0xCBF43926u);
    /* Streaming split check */
    uint32_t c2 = sm_crc32_update(0, vec, 4);
    c2 = sm_crc32_update(c2, vec + 4, 5);
    assert(c2 == 0xCBF43926u);
}

static void test_codec_and_errors(void) {
    uint8_t full[SM_UNLOCK_FULL_SIZE];
    assert(sm_unlock_generate_full("76561198000000000", full) == SM_OK);
    assert(full[3] == 1 && full[11] == 252);
    assert(sm_unlock_verify_crc(full, sizeof(full), "76561198000000000") == SM_OK);
    assert(sm_unlock_verify_crc(full, sizeof(full), "76561198000000001") == SM_ERR_CRC_MISMATCH);

    uint8_t tampered[SM_UNLOCK_FULL_SIZE];
    memcpy(tampered, full, sizeof(full));
    tampered[sizeof(tampered) - 1] ^= 0xFF;
    assert(sm_unlock_verify_crc(tampered, sizeof(tampered), "76561198000000000") == SM_ERR_CRC_MISMATCH);

    size_t before = 0, missing = 0;
    assert(sm_unlock_inspect_buf(full, sizeof(full), &before, &missing) == SM_OK);
    assert(before == 252 && missing == 0);

    uint8_t tiny[3] = {0, 1, 2};
    assert(sm_unlock_inspect_buf(tiny, sizeof(tiny), NULL, NULL) == SM_ERR_TOO_SMALL);
    uint8_t bad_magic[12] = {0};
    assert(sm_unlock_inspect_buf(bad_magic, sizeof(bad_magic), NULL, NULL) == SM_ERR_BAD_MAGIC);
    uint8_t huge[12] = {0, 0, 0, 1, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF};
    assert(sm_unlock_inspect_buf(huge, sizeof(huge), NULL, NULL) == SM_ERR_TRUNCATED);
    assert(sm_unlock_verify_crc(huge, sizeof(huge), "76561198000000000") == SM_ERR_TRUNCATED);

    /* Strict SteamID parser */
    uint64_t id = 0;
    assert(sm_parse_steam_id64(" 76561198000000000\n", &id) == SM_OK && id == 76561198000000000ULL);
    assert(sm_parse_steam_id64("-1", &id) == SM_ERR_BAD_STEAM_ID);
    assert(sm_parse_steam_id64("+1", &id) == SM_ERR_BAD_STEAM_ID);
    assert(sm_parse_steam_id64("", &id) == SM_ERR_BAD_STEAM_ID);
    assert(sm_parse_steam_id64("abc", &id) == SM_ERR_BAD_STEAM_ID);
    assert(sm_parse_steam_id64("99999999999999999999999", &id) == SM_ERR_BAD_STEAM_ID);

    /* Extract SteamID from path */
    char sid[32];
    assert(sm_unlock_extract_steam_id("/a/User_111/b/User_222/unlock", sid, sizeof(sid)) == SM_OK);
    assert(strcmp(sid, "222") == 0);
    assert(sm_unlock_extract_steam_id("/a/User_123abc/unlock", sid, sizeof(sid)) == SM_ERR_NO_STEAM_ID);
    assert(sm_unlock_extract_steam_id("/tmp/nothing", sid, sizeof(sid)) == SM_ERR_NO_STEAM_ID);

    /* Optional golden parity check if present */
    if (access("testdata/unlock.golden", R_OK) == 0) {
        size_t gl = 0;
        uint8_t *gb = read_bytes("testdata/unlock.golden", &gl);
        assert(gl == sizeof(full) && memcmp(gb, full, sizeof(full)) == 0);
        free(gb);
        puts("  [golden parity verified]");
    }
}

static void test_service_lifecycle(void) {
    char dir[256], udir[512], fp[540], bak[550];
    make_temp_dir(dir);
    snprintf(udir, sizeof(udir), "%s/User_76561198000000000", dir);
    assert(mkdir(udir, 0755) == 0);
    snprintf(fp, sizeof(fp), "%s/unlock", udir);
    snprintf(bak, sizeof(bak), "%s.bak", fp);

    uint8_t *seed = NULL;
    size_t seed_len = 0;
    assert(sm_unlock_generate("76561198000000000", sm_outfits_sorted_bytes(), 3,
                              &seed, &seed_len) == SM_OK);
    write_bytes(fp, seed, seed_len);
    assert(chmod(fp, 0600) == 0);

    sm_result r;
    assert(sm_service_inspect(fp, &r) == SM_OK);
    assert(r.before == 3 && r.total == 252 && r.added == 249);
    assert(strcmp(r.steam_id, "76561198000000000") == 0);

    assert(sm_service_unlock(fp, &r) == SM_OK);
    assert(r.before == 3 && r.after == 252 && r.added == 249 && r.has_backup == 1);

    /* Backup matches original + preserves 0600 mode */
    struct stat st1, st2;
    assert(stat(fp, &st1) == 0 && (st1.st_mode & 0777) == 0600);
    assert(stat(bak, &st2) == 0 && (st2.st_mode & 0777) == 0600);

    size_t bl = 0;
    uint8_t *bb = read_bytes(bak, &bl);
    assert(bl == seed_len && memcmp(bb, seed, seed_len) == 0);
    free(bb);

    /* No temp files left behind */
    DIR *dp = opendir(udir);
    assert(dp != NULL);
    struct dirent *ent;
    while ((ent = readdir(dp)) != NULL) {
        assert(strncmp(ent->d_name, ".unlock-", 8) != 0);
    }
    closedir(dp);

    /* Second unlock is no-op and preserves mtime */
    struct utimbuf ut = { .actime = 1577934245, .modtime = 1577934245 };
    assert(utime(fp, &ut) == 0);
    assert(sm_service_unlock(fp, &r) == SM_OK);
    assert(r.added == 0 && r.before == 252 && r.after == 252);
    struct stat st3;
    assert(stat(fp, &st3) == 0 && st3.st_mtime == 1577934245);

    /* Restore brings back original bytes */
    assert(sm_service_restore(fp, &r) == SM_OK);
    assert(r.before == 3 && r.added == 249);
    size_t rl = 0;
    uint8_t *rb = read_bytes(fp, &rl);
    assert(rl == seed_len && memcmp(rb, seed, seed_len) == 0);
    free(rb);

    free(seed);
    unlink(fp); unlink(bak); rmdir(udir); rmdir(dir);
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
    /* Symlinked dir must be deduplicated to 2 hits, sorted */
    assert(found.count == 2);
    assert(strstr(found.items[0], "User_111/unlock") != NULL);
    assert(strstr(found.items[1], "User_222/unlock") != NULL);
    sm_path_list_free(&found);

    unlink(f1); unlink(f2); unlink(f3); unlink(fbad);
    rmdir(u1); rmdir(u2); rmdir(u3); rmdir(bad);
    unlink(sym); rmdir(dir);
}

int main(void) {
    test_outfits();
    test_crc_vector();
    test_codec_and_errors();
    test_service_lifecycle();
    test_steam_find();
    puts("All tests passed.");
    return 0;
}
