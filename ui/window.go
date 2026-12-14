// Package ui provides the minimal one-action unlock window.
package ui

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strings"

	"fyne.io/fyne/v2"
	"fyne.io/fyne/v2/container"
	"fyne.io/fyne/v2/widget"
	nativedlg "github.com/sqweek/dialog"

	"smunlocker/internal/service"
	"smunlocker/internal/steam"
	"smunlocker/internal/unlock"
)

// findFiles is the auto-discovery hook; tests replace it.
var findFiles = steam.FindUnlockFiles

// NewWindow builds the unlock window: an account picker (shown when several
// unlock files exist), the file row, the Unlock + Restore row, and a single
// inline status line. Unlock files can also be dropped onto the window.
// No popups except the file picker.
func NewWindow(a fyne.App) fyne.Window {
	w := a.NewWindow("SM Unlocker")
	w.Resize(fyne.NewSize(400, 220))
	w.SetFixedSize(false)

	status := widget.NewLabel("Select your unlock file.")
	status.Wrapping = fyne.TextWrapWord

	entry := widget.NewEntry()
	entry.SetPlaceHolder("No file selected")
	entry.Enable()

	unlockBtn := widget.NewButton(fmt.Sprintf("Unlock all (%d)", len(unlock.SortedOutfitIDs)), nil)
	unlockBtn.Disable()

	restoreBtn := widget.NewButton("Restore .bak", nil)
	restoreBtn.Disable()

	prefs := a.Preferences()
	lastDir := prefs.String("lastDir")

	var pending string
	var files []string            // valid unlock files, in discovery order
	labels := map[string]string{} // file path -> short picker label
	var refresh func(string)

	pathForLabel := func(label string) string {
		for _, f := range files {
			if labels[f] == label {
				return f
			}
		}
		return ""
	}

	// register adds a valid unlock file to the picker list (idempotent).
	register := func(path string) {
		for _, f := range files {
			if f == path {
				return
			}
		}
		files = append(files, path)
	}

	// picker switches between known unlock files; hidden until there are >1.
	// Labels are the User_<id> folder so long paths stay readable.
	picker := widget.NewSelect(nil, func(label string) {
		if label == "" {
			return
		}
		if p := pathForLabel(label); p != "" && p != pending {
			refresh(p)
		}
	})
	picker.Hide()

	syncPicker := func() {
		used := map[string]bool{}
		for _, f := range files {
			lbl := f
			if id := unlock.ExtractSteamIDFromPath(f); id != "" {
				if cand := "User_" + id; !used[cand] {
					lbl = cand
				}
			}
			used[lbl] = true
			labels[f] = lbl
		}
		opts := make([]string, len(files))
		for i, f := range files {
			opts[i] = labels[f]
		}
		picker.SetOptions(opts)
		if len(opts) > 1 {
			picker.Show()
		} else {
			picker.Hide()
		}
	}

	updateRestore := func() {
		if pending == "" {
			restoreBtn.Disable()
			return
		}
		if _, err := os.Stat(pending + ".bak"); err == nil {
			restoreBtn.Enable()
		} else {
			restoreBtn.Disable()
		}
	}

	refresh = func(path string) {
		path = strings.TrimSpace(path)
		if path == "" {
			pending = ""
			unlockBtn.Disable()
			restoreBtn.Disable()
			return
		}
		r, err := service.Inspect(path)
		if err != nil {
			pending = ""
			unlockBtn.Disable()
			restoreBtn.Disable()
			status.SetText("Error: " + err.Error())
			return
		}
		pending = path
		register(path)
		syncPicker()
		if lbl := labels[path]; lbl != "" && picker.Selected != lbl {
			// SetSelected re-enters the picker callback; the pending guard
			// above stops it from refreshing twice.
			picker.SetSelected(lbl)
		}
		entry.SetText(path)
		updateRestore()
		if r.Added == 0 {
			unlockBtn.Disable()
		} else {
			unlockBtn.Enable()
		}
		status.SetText(service.StatusLine(r))
	}

	entry.OnSubmitted = func(text string) {
		refresh(text)
	}

	browse := widget.NewButton("Browse…", func() {
		start := lastDir
		if start == "" {
			start = steam.DefaultDir()
		}
		// Native system file dialog (GTK FileChooser on Linux,
		// GetOpenFileName on Windows). No extension filter: the game
		// file is literally named "unlock", a filter would hide it.
		path, err := nativedlg.File().
			Title("Select your unlock file").
			SetStartDir(start).
			Load()
		if err != nil {
			if errors.Is(err, nativedlg.ErrCancelled) {
				return // user cancelled, keep current state
			}
			status.SetText("Error: " + err.Error())
			return
		}
		lastDir = dirOf(path)
		prefs.SetString("lastDir", lastDir)
		refresh(path)
	})

	unlockBtn.OnTapped = func() {
		if pending == "" {
			return
		}
		unlockBtn.Disable()
		status.SetText("Working…")
		if _, err := service.Unlock(pending); err != nil {
			status.SetText("Error: " + err.Error())
			if r, err2 := service.Inspect(pending); err2 == nil && r.Added > 0 {
				unlockBtn.Enable()
			}
			updateRestore()
			return
		}
		refresh(pending)
	}

	restoreBtn.OnTapped = func() {
		if pending == "" {
			return
		}
		if _, err := service.Restore(pending); err != nil {
			status.SetText("Error: " + err.Error())
			updateRestore()
			return
		}
		refresh(pending)
		status.SetText("Restored from unlock.bak. " + status.Text)
	}

	// Drop an unlock file onto the window instead of browsing for it.
	w.SetOnDropped(func(_ fyne.Position, uris []fyne.URI) {
		if len(uris) == 0 {
			return
		}
		p := uris[0].Path()
		if p == "" {
			status.SetText("Error: cannot make sense of the dropped item.")
			return
		}
		if st, err := os.Stat(p); err == nil && st.IsDir() {
			status.SetText("Error: that is a folder — drop the unlock file itself.")
			return
		}
		refresh(p)
	})

	// Auto-preselect: register every readable hit so the picker can switch
	// between them, then show the most recent one.
	if hits := findFiles(); len(hits) > 0 {
		var valid []string
		for _, h := range hits {
			if _, err := service.Inspect(h); err == nil {
				valid = append(valid, h)
			}
		}
		if len(valid) > 0 {
			for _, h := range valid {
				register(h)
			}
			refresh(steam.MostRecent(valid))
			if len(valid) > 1 {
				status.SetText(status.Text + fmt.Sprintf(
					" Found %d unlock files — showing most recent, use the list or Browse to change.",
					len(valid)))
			}
		} else {
			// None readable: surface why in the status line.
			refresh(steam.MostRecent(hits))
		}
	}

	w.SetContent(container.NewVBox(
		picker,
		container.NewBorder(nil, nil, nil, browse, entry),
		container.NewGridWithColumns(2, unlockBtn, restoreBtn),
		status,
	))
	return w
}

func dirOf(path string) string {
	if d := filepath.Dir(path); d != "" {
		return d
	}
	return steam.DefaultDir()
}
