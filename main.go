package main

import (
	_ "embed"
	"os"

	"fyne.io/fyne/v2"
	"fyne.io/fyne/v2/app"

	"smunlocker/internal/cli"
	"smunlocker/theme"
	"smunlocker/ui"
)

//go:embed assets/icon.png
var iconData []byte

func main() {
	// Any argument means headless CLI mode; no arguments opens the GUI.
	if len(os.Args) > 1 {
		os.Exit(cli.Run(os.Args[1:], os.Stdout, os.Stderr))
	}
	a := app.NewWithID("smunlocker")
	a.SetIcon(fyne.NewStaticResource("icon.png", iconData))
	a.Settings().SetTheme(theme.Black{})
	w := ui.NewWindow(a)
	w.ShowAndRun()
}
