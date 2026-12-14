package service

import (
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
	"time"

	"smunlocker/internal/unlock"
)

func writeSeedFile(t *testing.T, dir, steamID string, ids []string) string {
	t.Helper()
	data, err := unlock.GenerateUnlockFileWithIDs(steamID, ids)
	if err != nil {
		t.Fatal(err)
	}
	userDir := filepath.Join(dir, "User_"+steamID)
	if err := os.MkdirAll(userDir, 0o755); err != nil {
		t.Fatal(err)
	}
	fp := filepath.Join(userDir, "unlock")
	if err := os.WriteFile(fp, data, 0o644); err != nil {
		t.Fatal(err)
	}
	return fp
}

func TestInspectCounts(t *testing.T) {
	dir := t.TempDir()
	fp := writeSeedFile(t, dir, "76561198000000000", unlock.SortedOutfitIDs[:3])
	r, err := Inspect(fp)
	if err != nil {
		t.Fatal(err)
	}
	if r.Before != 3 || r.Total != 252 || r.Added != 249 {
		t.Fatalf("bad inspect: %+v", r)
	}
	if r.SteamID != "76561198000000000" {
		t.Fatalf("bad steam id %q", r.SteamID)
	}
}

func TestUnlockCreatesBakAndIsAtomic(t *testing.T) {
	dir := t.TempDir()
	fp := writeSeedFile(t, dir, "76561198000000000", unlock.SortedOutfitIDs[:3])
	orig, err := os.ReadFile(fp)
	if err != nil {
		t.Fatal(err)
	}
	r, err := Unlock(fp)
	if err != nil {
		t.Fatal(err)
	}
	if r.Before != 3 || r.After != 252 || r.Added != 249 {
		t.Fatalf("bad result: %+v", r)
	}
	bak, err := os.ReadFile(fp + ".bak")
	if err != nil {
		t.Fatalf("missing .bak: %v", err)
	}
	if string(bak) != string(orig) {
		t.Fatal(".bak does not match original")
	}
	// No temp files left behind.
	entries, err := os.ReadDir(dir)
	if err != nil {
		t.Fatal(err)
	}
	for _, e := range entries {
		if len(e.Name()) > 8 && e.Name()[:8] == ".unlock-" {
			t.Fatalf("temp file left behind: %s", e.Name())
		}
	}
	// User dir itself must not contain temp files either.
	userEntries, err := os.ReadDir(filepath.Join(dir, "User_76561198000000000"))
	if err != nil {
		t.Fatal(err)
	}
	for _, e := range userEntries {
		if len(e.Name()) > 8 && e.Name()[:8] == ".unlock-" {
			t.Fatalf("temp file left behind: %s", e.Name())
		}
	}
}

func TestUnlockIdempotent(t *testing.T) {
	dir := t.TempDir()
	fp := writeSeedFile(t, dir, "76561198000000000", unlock.SortedOutfitIDs[:3])
	if _, err := Unlock(fp); err != nil {
		t.Fatal(err)
	}
	bak1, err := os.ReadFile(fp + ".bak")
	if err != nil {
		t.Fatal(err)
	}
	r, err := Unlock(fp)
	if err != nil {
		t.Fatal(err)
	}
	if r.Added != 0 || r.Before != 252 {
		t.Fatalf("second unlock should be no-op: %+v", r)
	}
	bak2, err := os.ReadFile(fp + ".bak")
	if err != nil {
		t.Fatal(err)
	}
	if string(bak1) != string(bak2) {
		t.Fatal(".bak was overwritten on second run")
	}
}

func TestInspectMissingSteamID(t *testing.T) {
	dir := t.TempDir()
	fp := filepath.Join(dir, "unlock")
	data, err := unlock.GenerateUnlockFile("76561198000000000")
	if err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(fp, data, 0o644); err != nil {
		t.Fatal(err)
	}
	if _, err := Inspect(fp); err == nil {
		t.Fatal("want error for path without User_<id>")
	}
}

func TestUnlockNoOpPreservesMtime(t *testing.T) {
	dir := t.TempDir()
	fp := writeSeedFile(t, dir, "76561198000000000", unlock.SortedOutfitIDs)
	stamp := time.Date(2020, 1, 2, 3, 4, 5, 0, time.UTC)
	if err := os.Chtimes(fp, stamp, stamp); err != nil {
		t.Fatal(err)
	}
	before, err := os.ReadFile(fp)
	if err != nil {
		t.Fatal(err)
	}
	r, err := Unlock(fp)
	if err != nil {
		t.Fatal(err)
	}
	if r.Added != 0 || r.After != r.Before {
		t.Fatalf("no-op should report After==Before: %+v", r)
	}
	after, err := os.ReadFile(fp)
	if err != nil {
		t.Fatal(err)
	}
	if string(after) != string(before) {
		t.Fatal("no-op unlock rewrote the file")
	}
	st, err := os.Stat(fp)
	if err != nil {
		t.Fatal(err)
	}
	if !st.ModTime().Equal(stamp) {
		t.Fatalf("mtime changed: %v != %v", st.ModTime(), stamp)
	}
	if _, err := os.Stat(fp + ".bak"); !os.IsNotExist(err) {
		t.Fatal("no-op unlock should not create .bak")
	}
}

func TestUnlockPreservesPerms(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("POSIX permission bits are not meaningful on Windows")
	}
	dir := t.TempDir()
	fp := writeSeedFile(t, dir, "76561198000000000", unlock.SortedOutfitIDs[:3])
	if err := os.Chmod(fp, 0o600); err != nil {
		t.Fatal(err)
	}
	if _, err := Unlock(fp); err != nil {
		t.Fatal(err)
	}
	for _, p := range []string{fp, fp + ".bak"} {
		st, err := os.Stat(p)
		if err != nil {
			t.Fatal(err)
		}
		if st.Mode().Perm() != 0o600 {
			t.Fatalf("%s mode = %o, want 600", p, st.Mode().Perm())
		}
	}
}

// unknownOutfit is not in the tool's list of 252 — it simulates an outfit
// added by a newer game version.
const unknownOutfit = "ffffffff-ffff-4fff-8fff-ffffffffffff"

func TestUnlockPreservesUnknownOutfits(t *testing.T) {
	dir := t.TempDir()
	ids := append(append([]string{}, unlock.SortedOutfitIDs[:3]...), unknownOutfit)
	fp := writeSeedFile(t, dir, "76561198000000000", ids)
	orig, err := os.ReadFile(fp)
	if err != nil {
		t.Fatal(err)
	}

	r, err := Inspect(fp)
	if err != nil {
		t.Fatal(err)
	}
	if r.Before != 3 || r.Added != 249 || r.Extra != 1 {
		t.Fatalf("bad inspect with extra outfit: %+v", r)
	}

	r, err = Unlock(fp)
	if err != nil {
		t.Fatal(err)
	}
	if r.Added != 249 || r.Extra != 1 {
		t.Fatalf("bad unlock result: %+v", r)
	}

	back, err := unlock.ReadUnlockFile(fp)
	if err != nil {
		t.Fatal(err)
	}
	if len(back) != 253 {
		t.Fatalf("want 253 outfits (252 known + 1 extra), got %d", len(back))
	}
	found := false
	for _, id := range back {
		if id == unknownOutfit {
			found = true
		}
	}
	if !found {
		t.Fatal("unknown outfit was dropped by unlock")
	}
	bak, err := os.ReadFile(fp + ".bak")
	if err != nil {
		t.Fatal(err)
	}
	if string(bak) != string(orig) {
		t.Fatal(".bak does not match original")
	}

	// Fully unlocked file with extras is reported as already unlocked.
	r, err = Inspect(fp)
	if err != nil {
		t.Fatal(err)
	}
	if r.Added != 0 || r.Before != 252 || r.Extra != 1 {
		t.Fatalf("bad re-inspect: %+v", r)
	}
	if got := StatusLine(r); got != "User 76561198000000000: Already unlocked (252/252). (+1 extra outfit)" {
		t.Fatalf("bad status line: %q", got)
	}
}

func TestInspectCountsExtra(t *testing.T) {
	dir := t.TempDir()
	fp := writeSeedFile(t, dir, "76561198000000000", []string{unlock.SortedOutfitIDs[0], unknownOutfit})
	r, err := Inspect(fp)
	if err != nil {
		t.Fatal(err)
	}
	if r.Before != 1 || r.Added != 251 || r.Extra != 1 || r.Total != 252 {
		t.Fatalf("bad inspect: %+v", r)
	}
	if got := StatusLine(r); got != "User 76561198000000000: 1/252 — 251 to add. (+1 extra outfit)" {
		t.Fatalf("bad status line: %q", got)
	}
}

func TestStatusLineNoExtras(t *testing.T) {
	r := Result{SteamID: "1", Before: 3, After: 252, Added: 249, Total: 252}
	if got := StatusLine(r); got != "User 1: 3/252 — 249 to add." {
		t.Fatalf("bad status line: %q", got)
	}
	r = Result{SteamID: "1", Before: 252, After: 252, Total: 252}
	if got := StatusLine(r); got != "User 1: Already unlocked (252/252)." {
		t.Fatalf("bad status line: %q", got)
	}
}

func TestRestoreFromBak(t *testing.T) {
	dir := t.TempDir()
	fp := writeSeedFile(t, dir, "76561198000000000", unlock.SortedOutfitIDs[:3])
	orig, err := os.ReadFile(fp)
	if err != nil {
		t.Fatal(err)
	}
	if err := os.Chmod(fp, 0o600); err != nil {
		t.Fatal(err)
	}
	if _, err := Unlock(fp); err != nil {
		t.Fatal(err)
	}

	r, err := Restore(fp)
	if err != nil {
		t.Fatal(err)
	}
	if r.Before != 3 || r.Added != 249 || r.SteamID != "76561198000000000" {
		t.Fatalf("bad restore result: %+v", r)
	}
	back, err := os.ReadFile(fp)
	if err != nil {
		t.Fatal(err)
	}
	if string(back) != string(orig) {
		t.Fatal("restored content differs from original")
	}
	if runtime.GOOS != "windows" {
		st, err := os.Stat(fp)
		if err != nil {
			t.Fatal(err)
		}
		if st.Mode().Perm() != 0o600 {
			t.Fatalf("restored mode = %o, want 600", st.Mode().Perm())
		}
	}
	// The backup itself must survive a restore untouched.
	bak, err := os.ReadFile(fp + ".bak")
	if err != nil {
		t.Fatal(err)
	}
	if string(bak) != string(orig) {
		t.Fatal(".bak was modified by restore")
	}
}

func TestRestoreWithoutBak(t *testing.T) {
	dir := t.TempDir()
	fp := writeSeedFile(t, dir, "76561198000000000", unlock.SortedOutfitIDs[:3])
	_, err := Restore(fp)
	if err == nil {
		t.Fatal("want error when .bak is missing")
	}
	if !strings.Contains(err.Error(), ".bak") {
		t.Fatalf("error should mention the backup path: %v", err)
	}
}
