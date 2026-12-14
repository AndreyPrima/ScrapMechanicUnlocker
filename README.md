# SM Unlocker

[![Release](https://img.shields.io/github/v/release/AndreyPrima/ScrapMechanicUnlocker?style=flat-square)](https://github.com/AndreyPrima/ScrapMechanicUnlocker/releases/latest) [![CI](https://github.com/AndreyPrima/ScrapMechanicUnlocker/actions/workflows/ci.yml/badge.svg)](https://github.com/AndreyPrima/ScrapMechanicUnlocker/actions)

Unlock all **252** Scrap Mechanic outfits in one click.

![SM Unlocker window](assets/screenshot.png)

## Download

Grab the latest release: **[Download SM Unlocker](https://github.com/AndreyPrima/ScrapMechanicUnlocker/releases/latest)**

- Linux: `sm-unlocker-linux`
- Windows: `sm-unlocker-windows.exe`

## Use

1. Open the app. It finds your `unlock` file on its own. If not, press **Browse**, paste the path, or drop the file onto the window.
2. Several `User_<id>` folders? Pick the account from the list at the top — the most recent one is preselected.
3. Press **Unlock all (252)**.
4. Done. Play.

Point the app at the file inside the `User_<id>` folder so it reads your Steam ID. Your original file stays safe as `unlock.bak`, and **Restore .bak** brings it back. Outfits your game version knows but this tool doesn't are left untouched.

## Command line

The same unlocker runs headless — handy for scripts:

```sh
sm-unlocker -list                     # find unlock files
sm-unlocker -inspect                  # status of the detected file
sm-unlocker -unlock                   # add every missing outfit
sm-unlocker -restore                  # put unlock.bak back
sm-unlocker -version                  # print version

# or point at a file explicitly
sm-unlocker -unlock -path "/path/to/User_<id>/unlock"
```

Exit codes: `0` success, `1` operation failed, `2` bad usage. Run `sm-unlocker -h` for all flags. With no arguments the GUI opens as usual.

## Origin

Rebuilt from the original closed-source `.exe` in Go + Fyne. Same unlock format, byte for byte.

## Developers

<details>
<summary>Run, build, test</summary>

```sh
go run .
go test ./... -count=1
```

Build for Linux:

```sh
go build -ldflags="-s -w" -o sm-unlocker-linux .
```

Cross-compile for Windows from Linux with `x86_64-w64-mingw32-gcc` installed:

```sh
CGO_ENABLED=1 CC=x86_64-w64-mingw32-gcc CXX=x86_64-w64-mingw32-g++ \
GOOS=windows GOARCH=amd64 \
go build -ldflags="-s -w -H=windowsgui" -o sm-unlocker-windows.exe .
```

Layout: `main.go`, `theme/`, `ui/`, `internal/cli/`, `internal/unlock/`, `internal/steam/`, `internal/service/`.

</details>

## Bugs

Open an issue with your OS and the status line text.
