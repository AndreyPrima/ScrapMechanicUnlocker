// Package cli implements the headless command-line interface: inspect,
// unlock, restore, list, and version without opening the GUI.
package cli

import (
	"errors"
	"flag"
	"fmt"
	"io"

	"smunlocker/internal/service"
	"smunlocker/internal/steam"
)

// Version is stamped into release binaries via
// -ldflags "-X smunlocker/internal/cli.Version=v1.2.3".
var Version = "dev"

// findFiles is the auto-discovery hook; tests replace it.
var findFiles = steam.FindUnlockFiles

// Exit codes: 0 success, 1 operation failed, 2 bad usage.
const (
	exitOK    = 0
	exitFail  = 1
	exitUsage = 2
)

// Run executes one CLI invocation and returns the process exit code.
// With no arguments the GUI would be started instead — main.go decides that;
// Run itself always expects a flag and prints usage for a bare call.
func Run(args []string, stdout, stderr io.Writer) int {
	fs := flag.NewFlagSet("sm-unlocker", flag.ContinueOnError)
	fs.SetOutput(stderr)
	pathFlag := fs.String("path", "", "path to the unlock file (default: auto-discovered)")
	doUnlock := fs.Bool("unlock", false, "add every missing outfit")
	doRestore := fs.Bool("restore", false, "restore the original file from unlock.bak")
	doInspect := fs.Bool("inspect", false, "show unlock status")
	doList := fs.Bool("list", false, "list discovered unlock files")
	doVersion := fs.Bool("version", false, "print version and exit")
	fs.Usage = func() {
		fmt.Fprint(stderr, `Usage:
  sm-unlocker                      open the GUI
  sm-unlocker -inspect [path]      show unlock status
  sm-unlocker -unlock [path]       add every missing outfit
  sm-unlocker -restore [path]      restore unlock.bak
  sm-unlocker -list                list discovered unlock files
  sm-unlocker -version             print version

`)
		fs.PrintDefaults()
	}

	if err := fs.Parse(args); err != nil {
		if errors.Is(err, flag.ErrHelp) {
			return exitOK
		}
		return exitUsage
	}
	if fs.NArg() > 1 {
		fmt.Fprintf(stderr, "error: unexpected argument %q\n", fs.Arg(1))
		return exitUsage
	}

	actions := 0
	for _, on := range []bool{*doUnlock, *doRestore, *doInspect, *doList, *doVersion} {
		if on {
			actions++
		}
	}
	if actions > 1 {
		fmt.Fprintln(stderr, "error: pick at most one of -unlock, -restore, -inspect, -list, -version")
		return exitUsage
	}
	if actions == 0 {
		fs.Usage()
		return exitUsage
	}

	if *doVersion {
		fmt.Fprintf(stdout, "sm-unlocker %s\n", Version)
		return exitOK
	}
	if *doList {
		for _, p := range findFiles() {
			fmt.Fprintln(stdout, p)
		}
		return exitOK
	}

	if *pathFlag != "" && fs.NArg() > 0 {
		fmt.Fprintln(stderr, "error: pass the path either as -path or as an argument, not both")
		return exitUsage
	}
	path, err := resolvePath(*pathFlag, fs.Args())
	if err != nil {
		fmt.Fprintln(stderr, "error: "+err.Error())
		return exitFail
	}

	switch {
	case *doInspect:
		r, err := service.Inspect(path)
		if err != nil {
			fmt.Fprintln(stderr, "error: "+err.Error())
			return exitFail
		}
		fmt.Fprintln(stdout, service.StatusLine(r))
	case *doUnlock:
		r, err := service.Unlock(path)
		if err != nil {
			fmt.Fprintln(stderr, "error: "+err.Error())
			return exitFail
		}
		if r.Added == 0 {
			fmt.Fprintln(stdout, service.StatusLine(r))
			break
		}
		fmt.Fprintf(stdout, "Added %d outfits.\n", r.Added)
		done := r
		done.Before, done.Added = done.Total, 0
		fmt.Fprintln(stdout, service.StatusLine(done))
	case *doRestore:
		r, err := service.Restore(path)
		if err != nil {
			fmt.Fprintln(stderr, "error: "+err.Error())
			return exitFail
		}
		fmt.Fprintln(stdout, "Restored from unlock.bak.")
		fmt.Fprintln(stdout, service.StatusLine(r))
	}
	return exitOK
}

// resolvePath picks the target file: explicit -path wins, then a positional
// argument, then auto-discovery (single hit or most recent of many).
func resolvePath(explicit string, positional []string) (string, error) {
	if explicit != "" {
		return explicit, nil
	}
	if len(positional) > 0 {
		return positional[0], nil
	}
	hits := findFiles()
	switch len(hits) {
	case 0:
		return "", errors.New("no unlock file found; use -path /path/to/User_<id>/unlock")
	case 1:
		return hits[0], nil
	default:
		return steam.MostRecent(hits), nil
	}
}
