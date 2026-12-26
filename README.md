# SM Unlocker

A small, native C23 tool to unlock all Scrap Mechanic customization items on Linux (GTK 3) and Windows (Win32).

![SM Unlocker screenshot 1](assets/screenshot-1.png)

![SM Unlocker screenshot 2](assets/screenshot-2.png)

## Features

- **Dynamically loads the full customization list** from your installed game's `Survival/Scripts/game/survival_items.lua` (`CUSTOMIZATIONS` table), so new game updates are picked up without rebuilding the unlocker.
- **Steam library discovery** on Linux and Windows, including secondary libraries, Flatpak, Snap, and `STEAM_COMPAT_DATA_PATH`.
- **Clear fallback mode** with the built-in snapshot if game data cannot be found or parsed, plus a **Locate game…** folder picker to refresh the list manually.
- **Valid unlock files** with a sorted UUID table, deduplication, and IEEE 802.3 CRC32 for your SteamID64.
- **Auto-detection** of `User_<id>/unlock` across Windows and Linux (Proton, Snap, Flatpak, `STEAM_COMPAT_DATA_PATH`, and native paths). When multiple accounts are found, it opens the most recently modified file.
- **Safe writes & one-time backup**: verifies CRC32 on inspect (offering repair if mismatched), preserves unknown/legacy UUIDs when the existing CRC is valid, creates `unlock.bak` once (without overwriting an existing backup), and replaces `unlock` atomically via temp file + sync + rename, preserving file permissions on Linux.
- **One-click restore** from `unlock.bak`.
- **Remembers last directory and custom game folder** in `~/.config/smunlocker/` (or `$XDG_CONFIG_HOME/smunlocker/`) on Linux and `%APPDATA%\smunlocker\` on Windows.
- **Native UIs**: progress bar on Linux; system-aware Dark/Light theme toggle on Windows.

The current game version exposes 252 customization entries: 208 clothing/accessory pieces, 38 face/hair/beard options, and 6 `None` placeholders. The tool always uses the count present in the loaded game data.

## Download

Grab prebuilt binaries and checksums from the **Releases** page:

- `sm-unlocker-linux`
- `sm-unlocker-windows.exe`
- `sha256sums.txt`

On Linux:

```bash
sha256sum -c sha256sums.txt --ignore-missing
chmod +x sm-unlocker-linux
./sm-unlocker-linux
```

## Usage

1. **Close Scrap Mechanic** before making changes.
2. Launch SM Unlocker. It loads customization UUIDs from the installed game and attempts to find your `User_<id>/unlock` file automatically.
3. If game data was not found, the status line shows **Built-in fallback**. Click **Locate game…** and select your `Scrap Mechanic` installation folder (the one containing `Survival/`).
4. If needed, click **Browse…** (or paste a path and press `Enter`). The target file is literally named `unlock` with no extension.
5. Optional: click **View items…** to preview what will be unlocked, with outfit photos, titles, categories, and live unlock status.
6. Click **Unlock all (N)** to apply. A backup is saved as `unlock.bak` next to the file.
7. Click **Restore .bak** anytime to revert.

### Default save locations

- **Windows:** `%APPDATA%\Axolot Games\Scrap Mechanic\User\User_<SteamID64>\unlock`
- **Linux/Arch (Proton):** `<SteamLibrary>/steamapps/compatdata/387990/pfx/drive_c/users/steamuser/AppData/Roaming/Axolot Games/Scrap Mechanic/User/User_<SteamID64>\unlock`
- **Managed Steam roots:** `~/.local/share/Steam`, `~/.steam/steam`, `~/.steam/debian-installation`, `~/.steam/root`, Snap, Flatpak, and library paths from `steamapps/libraryfolders.vdf`.

## Build from source

Requires **GCC 13 or newer** with C23 support (the Makefile uses `-std=c23` on GCC 14+ and falls back to `-std=c2x` on GCC 13, e.g. packaged `gcc-mingw-w64` on Ubuntu), and the Windows cross-compiler (`mingw-w64-gcc`, including `windres`) for Windows builds.

### Arch Linux

```bash
sudo pacman -S --needed base-devel gtk3 pkgconf mingw-w64-gcc
make test
make asan
make linux
make windows
```

### Debian / Ubuntu

```bash
sudo apt-get update
sudo apt-get install -y build-essential pkg-config libgtk-3-dev gcc-mingw-w64
make test
make asan
make linux
make windows
```

Targets:

```bash
make test       # unit tests (includes golden-file parity and parser/library discovery)
make asan       # unit tests with ASan + UBSan
make linux      # builds ./sm-unlocker-linux
make windows    # cross-compiles ./sm-unlocker-windows.exe
make clean
```

Game discovery uses `SM_STEAM_ROOT` or `STEAM_COMPAT_DATA_PATH` for custom Steam locations when present.

## License

MIT — see [LICENSE](LICENSE).
