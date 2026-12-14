package cli

import (
	"bytes"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"smunlocker/internal/unlock"
)

func seedFile(t *testing.T, ids []string) string {
	t.Helper()
	dir := t.TempDir()
	userDir := filepath.Join(dir, "User_76561198000000000")
	if err := os.MkdirAll(userDir, 0o755); err != nil {
		t.Fatal(err)
	}
	data, err := unlock.GenerateUnlockFileWithIDs("76561198000000000", ids)
	if err != nil {
		t.Fatal(err)
	}
	fp := filepath.Join(userDir, "unlock")
	if err := os.WriteFile(fp, data, 0o644); err != nil {
		t.Fatal(err)
	}
	return fp
}

func run(t *testing.T, args ...string) (int, string, string) {
	t.Helper()
	var out, errBuf bytes.Buffer
	code := Run(args, &out, &errBuf)
	return code, out.String(), errBuf.String()
}

func withFiles(t *testing.T, files []string) {
	t.Helper()
	old := findFiles
	findFiles = func() []string { return files }
	t.Cleanup(func() { findFiles = old })
}

func TestInspect(t *testing.T) {
	fp := seedFile(t, unlock.SortedOutfitIDs[:3])
	code, out, errOut := run(t, "-inspect", "-path", fp)
	if code != 0 {
		t.Fatalf("exit %d: %s", code, errOut)
	}
	want := "User 76561198000000000: 3/252 — 249 to add.\n"
	if out != want {
		t.Fatalf("out = %q, want %q", out, want)
	}
}

func TestUnlockAndRestore(t *testing.T) {
	fp := seedFile(t, unlock.SortedOutfitIDs[:3])
	orig, err := os.ReadFile(fp)
	if err != nil {
		t.Fatal(err)
	}

	code, out, errOut := run(t, "-unlock", fp) // positional path
	if code != 0 {
		t.Fatalf("unlock exit %d: %s", code, errOut)
	}
	if !strings.Contains(out, "Added 249 outfits.") ||
		!strings.Contains(out, "Already unlocked (252/252).") {
		t.Fatalf("unexpected unlock output: %q", out)
	}
	if _, err := os.Stat(fp + ".bak"); err != nil {
		t.Fatalf("missing .bak after unlock: %v", err)
	}

	// Second unlock is a no-op that reports the state.
	code, out, errOut = run(t, "-unlock", "-path", fp)
	if code != 0 {
		t.Fatalf("second unlock exit %d: %s", code, errOut)
	}
	if strings.Contains(out, "Added") {
		t.Fatalf("second unlock should not add: %q", out)
	}

	code, out, errOut = run(t, "-restore", "-path", fp)
	if code != 0 {
		t.Fatalf("restore exit %d: %s", code, errOut)
	}
	if !strings.Contains(out, "Restored from unlock.bak.") ||
		!strings.Contains(out, "3/252 — 249 to add.") {
		t.Fatalf("unexpected restore output: %q", out)
	}
	back, err := os.ReadFile(fp)
	if err != nil {
		t.Fatal(err)
	}
	if string(back) != string(orig) {
		t.Fatal("file not restored to original bytes")
	}
}

func TestRestoreWithoutBakFails(t *testing.T) {
	fp := seedFile(t, unlock.SortedOutfitIDs)
	code, _, errOut := run(t, "-restore", "-path", fp)
	if code != 1 {
		t.Fatalf("exit %d, want 1", code)
	}
	if !strings.Contains(errOut, ".bak") {
		t.Fatalf("stderr should mention backup: %q", errOut)
	}
}

func TestList(t *testing.T) {
	withFiles(t, []string{"/a/unlock", "/b/unlock"})
	code, out, errOut := run(t, "-list")
	if code != 0 {
		t.Fatalf("exit %d: %s", code, errOut)
	}
	if out != "/a/unlock\n/b/unlock\n" {
		t.Fatalf("out = %q", out)
	}
}

func TestVersion(t *testing.T) {
	old := Version
	Version = "v9.9.9-test"
	t.Cleanup(func() { Version = old })
	code, out, _ := run(t, "-version")
	if code != 0 || out != "sm-unlocker v9.9.9-test\n" {
		t.Fatalf("code=%d out=%q", code, out)
	}
}

func TestAutoDiscoverSingle(t *testing.T) {
	fp := seedFile(t, unlock.SortedOutfitIDs[:1])
	withFiles(t, []string{fp})
	code, out, errOut := run(t, "-inspect")
	if code != 0 {
		t.Fatalf("exit %d: %s", code, errOut)
	}
	if !strings.Contains(out, "1/252 — 251 to add.") {
		t.Fatalf("out = %q", out)
	}
}

func TestNoFileFound(t *testing.T) {
	withFiles(t, nil)
	code, _, errOut := run(t, "-inspect")
	if code != 1 {
		t.Fatalf("exit %d, want 1", code)
	}
	if !strings.Contains(errOut, "-path") {
		t.Fatalf("stderr should suggest -path: %q", errOut)
	}
}

func TestBadPath(t *testing.T) {
	code, _, errOut := run(t, "-inspect", "-path", filepath.Join(t.TempDir(), "unlock"))
	if code != 1 {
		t.Fatalf("exit %d, want 1", code)
	}
	if !strings.Contains(errOut, "error:") {
		t.Fatalf("stderr = %q", errOut)
	}
}

func TestUsageErrors(t *testing.T) {
	if code, _, _ := run(t); code != 2 {
		t.Fatalf("bare call exit %d, want 2", code)
	}
	if code, _, _ := run(t, "-unlock", "-restore"); code != 2 {
		t.Fatalf("two actions exit %d, want 2", code)
	}
	if code, _, _ := run(t, "-nonsense"); code != 2 {
		t.Fatalf("unknown flag exit %d, want 2", code)
	}
	code, _, errOut := run(t, "-h")
	if code != 0 {
		t.Fatalf("-h exit %d, want 0", code)
	}
	if !strings.Contains(errOut, "Usage:") {
		t.Fatalf("-h should print usage: %q", errOut)
	}
}

func TestPathAndPositionalConflict(t *testing.T) {
	code, _, errOut := run(t, "-inspect", "-path", "/x", "/y")
	if code != 2 || !strings.Contains(errOut, "not both") {
		t.Fatalf("code=%d stderr=%q", code, errOut)
	}
}
