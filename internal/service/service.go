package service

import (
	"fmt"
	"os"
	"path/filepath"

	"smunlocker/internal/unlock"
)

// Result describes one inspect, unlock, or restore operation.
//
// Before/After/Added count only outfits this tool knows about; Extra counts
// file entries it does not know (e.g. outfits added by a newer game version).
// Extra entries are always preserved on unlock.
type Result struct {
	Path    string
	SteamID string
	Before  int
	After   int
	Added   int
	Extra   int
	Total   int
}

// StatusLine is the one-line summary shown by both the GUI and the CLI.
func StatusLine(r Result) string {
	var s string
	if r.Added == 0 {
		s = fmt.Sprintf("User %s: Already unlocked (%d/%d).", r.SteamID, r.Before, r.Total)
	} else {
		s = fmt.Sprintf("User %s: %d/%d — %d to add.", r.SteamID, r.Before, r.Total, r.Added)
	}
	if r.Extra > 0 {
		noun := "outfits"
		if r.Extra == 1 {
			noun = "outfit"
		}
		s += fmt.Sprintf(" (+%d extra %s)", r.Extra, noun)
	}
	return s
}

// Inspect reads path and reports current/missing counts without writing.
func Inspect(path string) (Result, error) {
	var r Result
	r.Path = path
	r.Total = len(unlock.SortedOutfitIDs)
	current, err := unlock.ReadUnlockFile(path)
	if err != nil {
		return r, err
	}
	steamID := unlock.ExtractSteamIDFromPath(path)
	if steamID == "" {
		return r, fmt.Errorf("could not determine Steam ID from path (expected .../User_<id>/...): %s", path)
	}
	r.SteamID = steamID
	have := make(map[string]struct{}, len(current))
	for _, c := range current {
		have[c] = struct{}{}
	}
	present := 0
	for _, id := range unlock.SortedOutfitIDs {
		if _, ok := have[id]; !ok {
			continue
		}
		present++
	}
	r.Before = present
	r.Extra = len(current) - present
	r.Added = r.Total - present
	r.After = r.Total
	return r, nil
}

// Unlock rewrites path with every known outfit merged into the existing set,
// keeping a .bak of the original (created once, never overwritten) and writing
// atomically via temp+rename. Entries the tool does not know are preserved,
// so outfits added by a newer game version survive an unlock run.
func Unlock(path string) (Result, error) {
	r, err := Inspect(path)
	if err != nil {
		return r, err
	}
	if r.Added == 0 {
		r.After = r.Before
		return r, nil
	}
	current, err := unlock.ReadUnlockFile(path)
	if err != nil {
		return r, err
	}
	merged := append(append(make([]string, 0, len(current)+len(unlock.SortedOutfitIDs)),
		current...), unlock.SortedOutfitIDs...)
	content, err := unlock.GenerateUnlockFileWithIDs(r.SteamID, merged)
	if err != nil {
		return r, err
	}
	perm := fileMode(path)
	if err := writeBackupOnce(path, perm); err != nil {
		return r, err
	}
	if err := writeAtomic(path, content, perm); err != nil {
		return r, err
	}
	return r, nil
}

// Restore rewrites path from its path+".bak" backup: byte-for-byte, keeping
// the file's permissions, written atomically. Returns the restored state.
func Restore(path string) (Result, error) {
	bak := path + ".bak"
	data, err := os.ReadFile(bak)
	if err != nil {
		if os.IsNotExist(err) {
			return Result{}, fmt.Errorf("no backup found at %s", bak)
		}
		return Result{}, err
	}
	if err := writeAtomic(path, data, fileMode(path)); err != nil {
		return Result{}, err
	}
	r, err := Inspect(path)
	if err != nil {
		return Result{Path: path}, fmt.Errorf("backup restored, but %s is not a usable unlock file: %w", path, err)
	}
	return r, nil
}

// fileMode returns the permission bits of path, falling back to 0644.
func fileMode(path string) os.FileMode {
	if st, err := os.Stat(path); err == nil {
		return st.Mode().Perm()
	}
	return 0o644
}

// writeBackupOnce copies path to path+".bak" unless the backup exists.
func writeBackupOnce(path string, perm os.FileMode) error {
	bak := path + ".bak"
	if _, err := os.Stat(bak); err == nil {
		return nil
	}
	data, err := os.ReadFile(path)
	if err != nil {
		return err
	}
	return os.WriteFile(bak, data, perm)
}

// writeAtomic writes via temp file in the same dir + rename + fsync.
func writeAtomic(path string, data []byte, perm os.FileMode) error {
	dir := filepath.Dir(path)
	tmp, err := os.CreateTemp(dir, ".unlock-*")
	if err != nil {
		return err
	}
	tmpName := tmp.Name()
	success := false
	defer func() {
		if !success {
			_ = os.Remove(tmpName)
		}
	}()
	if _, err := tmp.Write(data); err != nil {
		tmp.Close()
		return err
	}
	if err := tmp.Sync(); err != nil {
		tmp.Close()
		return err
	}
	if err := tmp.Close(); err != nil {
		return err
	}
	if err := os.Chmod(tmpName, perm); err != nil {
		return err
	}
	if err := os.Rename(tmpName, path); err != nil {
		// Windows refuses to rename over an existing file: remove + retry.
		if rmErr := os.Remove(path); rmErr != nil {
			return err
		}
		if err := os.Rename(tmpName, path); err != nil {
			return err
		}
	}
	success = true
	return nil
}
