package steam

import (
	"os"
	"path/filepath"
	"sort"
	"testing"
	"time"
)

func TestFindUnlockFilesIn(t *testing.T) {
	dir := t.TempDir()
	mk := func(user, name string) {
		t.Helper()
		if err := os.MkdirAll(filepath.Join(dir, user), 0o755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(filepath.Join(dir, user, name), []byte("x"), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	mk("User_222", "unlock")
	mk("User_111", "unlock")
	mk("User_333", "other")  // no unlock file inside
	mk("NotAUser", "unlock") // wrong prefix, ignored

	got := findUnlockFilesIn([]string{filepath.Join(dir, "does-not-exist"), dir})
	want := []string{
		filepath.Join(dir, "User_111", "unlock"),
		filepath.Join(dir, "User_222", "unlock"),
	}
	if len(got) != len(want) {
		t.Fatalf("got %q, want %q", got, want)
	}
	for i := range want {
		if got[i] != want[i] {
			t.Fatalf("got %q, want %q", got, want)
		}
	}
	if !sort.StringsAreSorted(got) {
		t.Fatalf("not sorted: %q", got)
	}
}

func TestMostRecent(t *testing.T) {
	dir := t.TempDir()
	old := filepath.Join(dir, "old")
	newer := filepath.Join(dir, "newer")
	for _, p := range []string{old, newer} {
		if err := os.WriteFile(p, []byte("x"), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	stamp := func(name string, when time.Time) {
		if err := os.Chtimes(name, when, when); err != nil {
			t.Fatal(err)
		}
	}
	stamp(old, time.Date(2020, 1, 1, 0, 0, 0, 0, time.UTC))
	stamp(newer, time.Date(2024, 6, 1, 0, 0, 0, 0, time.UTC))

	if got := MostRecent([]string{old, newer}); got != newer {
		t.Fatalf("got %q, want %q", got, newer)
	}
	if got := MostRecent([]string{newer, old}); got != newer {
		t.Fatalf("order must not matter: got %q", got)
	}
	if got := MostRecent(nil); got != "" {
		t.Fatalf("empty input: got %q", got)
	}
	// Unreadable paths are skipped, not fatal.
	missing := filepath.Join(dir, "missing")
	if got := MostRecent([]string{missing, newer}); got != newer {
		t.Fatalf("missing path: got %q, want %q", got, newer)
	}
	// If nothing can be stat'ed, fall back to the first path.
	if got := MostRecent([]string{missing}); got != missing {
		t.Fatalf("all missing: got %q, want %q", got, missing)
	}
}
