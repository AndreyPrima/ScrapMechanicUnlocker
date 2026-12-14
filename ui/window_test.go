package ui

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"fyne.io/fyne/v2"
	"fyne.io/fyne/v2/test"
	"fyne.io/fyne/v2/widget"

	"smunlocker/internal/unlock"
)

// seed writes a valid unlock file under a User_<steamID> folder and pins its
// modification time so discovery order is deterministic.
func seed(t *testing.T, steamID string, ids []string, mtime time.Time) string {
	t.Helper()
	dir := t.TempDir()
	userDir := filepath.Join(dir, "User_"+steamID)
	if err := os.MkdirAll(userDir, 0o755); err != nil {
		t.Fatal(err)
	}
	data, err := unlock.GenerateUnlockFileWithIDs(steamID, ids)
	if err != nil {
		t.Fatal(err)
	}
	fp := filepath.Join(userDir, "unlock")
	if err := os.WriteFile(fp, data, 0o644); err != nil {
		t.Fatal(err)
	}
	if err := os.Chtimes(fp, mtime, mtime); err != nil {
		t.Fatal(err)
	}
	return fp
}

func withFiles(t *testing.T, files []string) {
	t.Helper()
	old := findFiles
	findFiles = func() []string { return files }
	t.Cleanup(func() { findFiles = old })
}

// parts digs the interesting widgets out of the window content.
func parts(t *testing.T, w fyne.Window) (picker *widget.Select, unlockBtn, restoreBtn *widget.Button, status *widget.Label) {
	t.Helper()
	root, ok := w.Content().(*fyne.Container)
	if !ok || len(root.Objects) != 4 {
		t.Fatalf("unexpected window content: %#v", w.Content())
	}
	picker, ok = root.Objects[0].(*widget.Select)
	if !ok {
		t.Fatalf("first row is not the picker: %#v", root.Objects[0])
	}
	grid, ok := root.Objects[2].(*fyne.Container)
	if !ok || len(grid.Objects) != 2 {
		t.Fatalf("unexpected button row: %#v", root.Objects[2])
	}
	unlockBtn, ok = grid.Objects[0].(*widget.Button)
	if !ok {
		t.Fatalf("missing unlock button: %#v", grid.Objects[0])
	}
	restoreBtn, ok = grid.Objects[1].(*widget.Button)
	if !ok {
		t.Fatalf("missing restore button: %#v", grid.Objects[1])
	}
	status, ok = root.Objects[3].(*widget.Label)
	if !ok {
		t.Fatalf("missing status line: %#v", root.Objects[3])
	}
	return picker, unlockBtn, restoreBtn, status
}

func TestWindowWithoutFiles(t *testing.T) {
	withFiles(t, nil)
	w := NewWindow(test.NewApp())
	picker, unlockBtn, restoreBtn, status := parts(t, w)

	if picker.Visible() {
		t.Fatal("picker must stay hidden with a single/no file")
	}
	if !unlockBtn.Disabled() {
		t.Fatal("unlock must start disabled")
	}
	if !restoreBtn.Disabled() {
		t.Fatal("restore must start disabled")
	}
	if status.Text != "Select your unlock file." {
		t.Fatalf("status = %q", status.Text)
	}
}

func TestWindowSingleFile(t *testing.T) {
	fp := seed(t, "76561198000000000", unlock.SortedOutfitIDs[:3],
		time.Date(2024, 1, 1, 0, 0, 0, 0, time.UTC))
	withFiles(t, []string{fp})
	w := NewWindow(test.NewApp())
	picker, unlockBtn, _, status := parts(t, w)

	if picker.Visible() {
		t.Fatal("picker must stay hidden with a single file")
	}
	if unlockBtn.Disabled() {
		t.Fatal("unlock must be enabled for a partially unlocked file")
	}
	if !strings.Contains(status.Text, "User 76561198000000000: 3/252 — 249 to add.") {
		t.Fatalf("status = %q", status.Text)
	}
	if status.Text == "" || strings.Contains(status.Text, "Found 2") {
		t.Fatalf("single file should not mention a list: %q", status.Text)
	}
}

func TestWindowMultipleFilesSwitchUnlockRestore(t *testing.T) {
	const idA, idB = "76561198000000000", "76561198000000001"
	fpA := seed(t, idA, unlock.SortedOutfitIDs[:3], time.Date(2020, 1, 1, 0, 0, 0, 0, time.UTC))
	fpB := seed(t, idB, unlock.SortedOutfitIDs, time.Date(2024, 1, 1, 0, 0, 0, 0, time.UTC))
	withFiles(t, []string{fpA, fpB})

	w := NewWindow(test.NewApp())
	picker, unlockBtn, restoreBtn, status := parts(t, w)

	// Newest file (B, fully unlocked) is preselected; the picker appears.
	if !picker.Visible() {
		t.Fatal("picker must be visible with two files")
	}
	if len(picker.Options) != 2 {
		t.Fatalf("options = %v", picker.Options)
	}
	if picker.Selected != "User_"+idB {
		t.Fatalf("selected = %q, want User_%s", picker.Selected, idB)
	}
	if !strings.Contains(status.Text, "Found 2 unlock files") {
		t.Fatalf("status = %q", status.Text)
	}
	if !strings.Contains(status.Text, "Already unlocked (252/252)") {
		t.Fatalf("status = %q", status.Text)
	}
	if !unlockBtn.Disabled() {
		t.Fatal("unlock must be disabled for the fully unlocked file")
	}

	// Switch accounts through the picker callback, as a tap in the list would.
	if picker.OnChanged == nil {
		t.Fatal("picker has no OnChanged")
	}
	picker.OnChanged("User_" + idA)
	if !strings.Contains(status.Text, "User "+idA+": 3/252 — 249 to add.") {
		t.Fatalf("after switch status = %q", status.Text)
	}
	if unlockBtn.Disabled() {
		t.Fatal("unlock must be enabled after switching to the partial file")
	}
	if len(picker.Options) != 2 {
		t.Fatalf("switching must not duplicate options: %v", picker.Options)
	}

	// Unlock file A end-to-end through the button.
	test.Tap(unlockBtn)
	if !strings.Contains(status.Text, "Already unlocked (252/252)") {
		t.Fatalf("after unlock status = %q", status.Text)
	}
	back, err := unlock.ReadUnlockFile(fpA)
	if err != nil || len(back) != 252 {
		t.Fatalf("file not unlocked: n=%d err=%v", len(back), err)
	}
	if _, err := os.Stat(fpA + ".bak"); err != nil {
		t.Fatalf("missing .bak: %v", err)
	}
	if restoreBtn.Disabled() {
		t.Fatal("restore must enable once .bak exists")
	}

	// Restore file A back to its original 3-outfit state.
	test.Tap(restoreBtn)
	if !strings.Contains(status.Text, "Restored from unlock.bak.") {
		t.Fatalf("after restore status = %q", status.Text)
	}
	if !strings.Contains(status.Text, "3/252 — 249 to add.") {
		t.Fatalf("after restore status = %q", status.Text)
	}
	back, err = unlock.ReadUnlockFile(fpA)
	if err != nil || len(back) != 3 {
		t.Fatalf("file not restored: n=%d err=%v", len(back), err)
	}
}
